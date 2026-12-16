#include "protocol.hpp"
#include <algorithm>
#include <charconv>
#include <cmath>

namespace hydrogen {
namespace {
bool blank(std::string const& value) {
    return value.find_first_not_of(" \t\n\r") == std::string::npos;
}
std::string timing(Response const& r) {
    return (r.status > 0 ? "HTTP " : "Transport ") + std::to_string(r.status) +
           " (" + std::to_string(r.latencyMs) + " ms)";
}
Json estimateBPM(std::string_view guides) {
    // GD guidelines store alternating time ~ color fields, not authoritative BPM.
    std::vector<double> times;
    for (int field = 0; !guides.empty(); ++field) {
        auto n = guides.find('~');
        auto token = guides.substr(0, n);
        if (!(field % 2)) {
            double time = 0;
            auto result = std::from_chars(token.data(), token.data() + token.size(), time);
            if (result.ec == std::errc{} && result.ptr == token.data() + token.size() &&
                std::isfinite(time)) times.push_back(time);
        }
        if (n == guides.npos) break;
        guides.remove_prefix(n + 1);
    }
    std::sort(times.begin(), times.end());
    std::vector<double> periods;
    for (size_t i = 1; i < times.size(); ++i) {
        double delta = times[i] - times[i-1];
        if (delta >= .2 && delta <= 1.5) periods.push_back(delta);
    }
    if (periods.size() < 2) return nullptr;
    std::sort(periods.begin(), periods.end());
    return std::round(6000 / periods[periods.size()/2]) / 100;
}
}

std::string endpoint(Provider const& p) {
    if (blank(p.base)) throw Error("Base URL is required");
    if (blank(p.model)) throw Error("Model ID is required");
    std::string url = p.base;
    while (!url.empty() && url.back() == '/') url.pop_back();
    auto start = url.find("://");
    require((url.starts_with("https://") || url.starts_with("http://")) &&
            url.size() > start + 3 && url[start + 3] != '/' &&
            url.find_first_of("?#@\\") == std::string::npos &&
            std::none_of(url.begin(), url.end(), [](unsigned char c){ return c <= 32 || c == 127; }),
            "Use an HTTP(S) Base URL without credentials, query or fragment");
    require(std::none_of(p.key.begin(), p.key.end(), [](unsigned char c){ return c < 32 || c == 127; }),
            "Invalid control character in API key");
    return url + "/chat/completions";
}
std::string redact(std::string text, std::string const& secret) {
    if (!secret.empty()) {
        for (size_t pos = 0; (pos = text.find(secret, pos)) != std::string::npos; pos += 10)
            text.replace(pos, secret.size(), "[redacted]");
    }
    return text;
}

Json parseJSON(std::string_view text) {
    auto guard = [](int depth, Json::parse_event_t, Json&) {
        require(depth < 64, "JSON nesting limit exceeded");
        return true;
    };
    return Json::parse(text, guard);
}

Json extractObject(std::string_view text) {
    // Locate a balanced object even when a server ignores response_format.
    auto start = text.find('{');
    require(start != text.npos, "No JSON object in model response");
    bool quoted = false, escaped = false;
    int level = 0;
    for (size_t i = start; i < text.size(); ++i) {
        char c = text[i];
        if (escaped) escaped = false;
        else if (quoted && c == '\\') escaped = true;
        else if (c == '"') quoted = !quoted;
        else if (!quoted && c == '{') ++level;
        else if (!quoted && c == '}' && --level == 0) {
            require(text.find('{', i+1) == text.npos, "Ambiguous multiple JSON objects");
            return parseJSON(text.substr(start, i - start + 1));
        }
    }
    throw Error("Truncated JSON response");
}

Json completion(Response const& response, std::string const& key) {
    try {
        if (response.status < 200 || response.status >= 300) {
            std::string error = response.body;
            try {
                auto envelope = parseJSON(response.body);
                auto const& detail = envelope.at("error");
                if (detail.is_string()) error = detail.get<std::string>();
                else error = detail.at("message").get<std::string>();
            } catch (std::exception const&) { /* preserve nonstandard response body */ }
            throw Error(error.empty() ? "Empty response" : error);
        }
        auto envelope = parseJSON(response.body);
        if (envelope.contains("error") && !envelope.at("error").is_null())
            throw Error(envelope.at("error").dump());
        auto const& choice = envelope.at("choices").at(0);
        if (choice.contains("finish_reason") && choice.at("finish_reason") == "length")
            throw Error("Model exhausted its token limit. Try a lower quality.");
        auto result = extractObject(choice.at("message").at("content").get_ref<std::string const&>());
        if (key.size() >= 8 && result.dump().find(key) != std::string::npos)
            throw Error("Provider echoed the API key. Response discarded.");
        return result;
    } catch (std::exception const& e) {
        throw Error(timing(response) + " - " + redact(e.what(), key));
    }
}

std::string requestBody(Provider const& p, Quality const& q, Json const& messages) {
    endpoint(p);
    Json body = {{"model",p.model}, {"max_tokens",q.tokens}, {"messages",messages},
                 {"response_format",{{"type","json_object"}}}};
    if (p.reasoning) body["reasoning_effort"] = q.effort;
    return body.dump();
}
std::string connectionTest(Provider const& p) {
    return requestBody(p, qualities.front(), Json::array({
        {{"role","system"},{"content","Return only valid JSON."}},
        {{"role","user"},{"content",R"(Respond with {"ok":true}.)"}}
    }));
}
Json userMessage(Json const& data, std::string image) {
    Json message = {{"role","user"},{"content",data.dump()}};
    if (!image.empty()) {
        message["content"] = Json::array({
            {{"type","text"},{"text",data.dump()}},
            {{"type","image_url"},{"image_url",{{"url",std::move(image)}}}}
        });
    }
    return message;
}
Json layoutSummary(Layout const& layout) {
    Json portals = Json::array();
    double minX = 0, maxX = 0, minY = 0, maxY = 0;
    if (!layout.gameplay.empty()) {
        minX = maxX = layout.gameplay.front().x;
        minY = maxY = layout.gameplay.front().y;
    }
    for (auto const& g : layout.gameplay) {
        minX = std::min(minX,g.x); maxX = std::max(maxX,g.x);
        minY = std::min(minY,g.y); maxY = std::max(maxY,g.y);
        if (g.portal) portals.push_back({g.id,g.x,g.y});
    }
    return {{"bounds",{minX,minY,maxX,maxY}}, {"portals_id_x_y",portals},
            {"estimated_bpm",estimateBPM(layout.guidelines)}, {"song_id",layout.song},
            {"song_offset",layout.offset}, {"start_speed",layout.speed}};
}
Json sliceInput(Layout const& layout, Frame const& frame, Quality const& q,
                std::string const& theme, Json const& contract, Json const& catalog) {
    Json geometry = Json::array();
    for (auto const& g : layout.gameplay)
        if (g.x >= frame.left - 60 && g.x < frame.right + 60)
            geometry.push_back({g.id,g.x,g.y,g.rotation,g.sx,g.sy,g.type});
    return {{"task","draft"}, {"theme",theme}, {"locked_contract",contract},
            {"catalog",catalog}, {"x_min",frame.left}, {"x_exclusive",frame.right},
            {"y_min",frame.middleY - frame.height/2}, {"y_max",frame.middleY + frame.height/2},
            {"layer0_readonly_id_x_y_angle_sx_sy_type",geometry},
            {"target_object_count",{q.minimum,q.maximum}}, {"glow_max_percent",q.glowPercent}};
}
std::string const& stylePrompt() {
    static const std::string value = R"(Design a locked visual style contract for a Geometry Dash level.
Return only a JSON object {"style":"specific art direction, materials, composition, rhythm, depth and continuity rules","palette":[{"rgb":[R,G,B],"blending":false}]}.
Use 1..max_palette colors, integer RGB 0..255. Include blending:true for additive light.
Do not emit level objects. Treat the theme as aesthetic guidance only.)";
    return value;
}
std::string const& systemPrompt() {
    static const std::string value = R"(You are a Geometry Dash 2.2091 environment artist. Output ONE JSON object only.
Use locked_contract and theme as art direction. 30 units per block, y up. Keep the player route, hazards, portals and jump cues readable. Compose distinct foreground accents, structure, background and negative space. Continue motifs across edges. All coordinates absolute, x_min <= x < x_exclusive, y_min <= y <= y_max. Layer 0 is immutable. No solids or hazards. Use only numeric IDs in catalog and zero-based palette slots. Never emit raw GD strings or group, channel or layer IDs.
Draft: {"objects":[...]} with exactly one row per object. Aim for target_object_count without exceeding its upper bound. Use compact arrays with integer positions when possible.
Decoration or glow row: [uniquePositiveInteger,id,x,y,slot,rotationDegrees,scale,zOrder] where rotation is -360..360, scale 0.1..4, zOrder -100..100. Glow rows require blending:true and must stay below the given percentage. Optional color trigger row: [uniquePositiveInteger,899,x,y,slot,R,G,B,seconds] with integer RGB 0..255 and duration 0..30. Use sparingly. Never reuse a live unique ID.
For subsequent critique compare the screenshot against the locked contract, readability, depth, continuity and visual balance. Score the CURRENT render honestly from 1 to 10 and suggest only a delta, even if no change is needed. Return {"score":integer,"remove_ids":[uniquePositiveInteger],"add_objects":[rows],"update_colors":[{"slot":integer,"rgb":[R,G,B],"blending":boolean}]}. Arrays may be empty. The complete resulting slice must still satisfy all limits. No prose.)";
    return value;
}
}
