#include "deco_validator.hpp"
#include <catalog.hpp>
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>

namespace hydrogen {
namespace {
void fields(Json const& obj, std::initializer_list<char const*> keys) {
    require(obj.is_object() && obj.size() == keys.size(), "Missing or unexpected fields");
    for (auto key : keys)
        if (!obj.contains(key)) throw Error(std::string("Missing field: ") + key);
}
RGB rgb(Json const& row, size_t index) {
    RGB result{};
    for (auto& component : result)
        component = integer(row.at(index++), 0, 255, "RGB component");
    return result;
}
Color color(Json const& entry) {
    auto const& channels = entry.at("rgb");
    require(channels.is_array() && channels.size() == 3 && entry.at("blending").is_boolean(),
            "Expected rgb:[r,g,b] and boolean blending");
    return {rgb(channels,0), entry.at("blending").get<bool>()};
}
constexpr int maxUID = 2147483647;
}

double number(Json const& value, double low, double high, std::string_view label) {
    if (value.is_number()) {
        auto n = value.get<double>();
        if (std::isfinite(n) && n >= low && n <= high) return n;
    }
    throw Error("Invalid or out-of-range " + std::string(label));
}
int integer(Json const& value, int low, int high, std::string_view label) {
    if (!value.is_number_integer()) throw Error("Expected integer " + std::string(label));
    return static_cast<int>(number(value, low, high, label));
}
std::vector<Color> readPalette(Json const& palette, int limit) {
    require(palette.is_array() && !palette.empty() && int(palette.size()) <= limit, "Invalid palette size");
    std::vector<Color> result;
    for (auto const& entry : palette) {
        fields(entry, {"rgb","blending"});
        result.push_back(color(entry));
    }
    return result;
}
Json paletteJSON(std::vector<Color> const& palette) {
    auto output = Json::array();
    for (auto const& c : palette) output.push_back({{"rgb",c.rgb},{"blending",c.blending}});
    return output;
}
Json sceneJSON(Scene const& scene) {
    auto objects = Json::array();
    for (auto const& o : scene.objects) {
        if (o.id == colorTrigger)
            objects.push_back({o.uid,o.id,o.x,o.y,o.slot,o.rgb[0],o.rgb[1],o.rgb[2],o.seconds});
        else objects.push_back({o.uid,o.id,o.x,o.y,o.slot,o.rotation,o.scale,o.z});
    }
    return {{"objects",objects},{"palette",paletteJSON(scene.palette)}};
}

Validator::Validator(std::string_view catalog) : catalog_(parseJSON(catalog)) {
    // The mod resource is user-writable. Do not let a changed resource authorize
    // a gameplay object, even on a resumed checkpoint.
    require(catalog_ == parseJSON(approvedCatalog), "Object catalog mismatch. Reinstall HydrogenDeco.");
    for (auto const& [id, name] : catalog_.at("decoration").items()) decorations_.insert(std::stoi(id));
    for (auto const& [id, name] : catalog_.at("glow").items()) glow_.insert(std::stoi(id));
    require(catalog_.at("color_trigger").contains(std::to_string(colorTrigger)), "Missing color trigger ID");
}
std::vector<Color> Validator::contract(Json const& reply, int maxColors) const {
    fields(reply, {"style","palette"});
    auto const& style = reply.at("style").get_ref<std::string const&>();
    require(!style.empty() && style.size() <= 8192, "Invalid style contract");
    return readPalette(reply.at("palette"),maxColors);
}

std::vector<Object> Validator::rows(Json const& objects, Quality const& q) const {
    require(objects.is_array() && int(objects.size()) <= q.maximum, "Expected bounded array of object rows");
    std::vector<Object> result;
    result.reserve(objects.size());
    for (auto const& row : objects) {
        require(row.is_array() && (row.size()==8 || row.size()==9), "Invalid object row length");
        Object o;
        o.uid = integer(row[0],1,maxUID,"object UID");
        o.id = integer(row[1],1,9999,"object ID");
        o.x = number(row[2],-1e7,1e7,"X");
        o.y = number(row[3],-1e7,1e7,"Y");
        o.slot = integer(row[4],0,7,"palette slot");
        if (o.id == colorTrigger) {
            require(row.size()==9, "Invalid color trigger");
            o.rgb = rgb(row,5);
            o.seconds = number(row[8],0,30,"duration");
        } else {
            require(row.size()==8, "Invalid decoration");
            o.rotation = number(row[5],-360,360,"rotation");
            o.scale = number(row[6],.1,4,"scale");
            o.z = integer(row[7],-100,100,"Z order");
        }
        result.push_back(o);
    }
    return result;
}
Scene Validator::draft(Json const& reply, std::vector<Color> const& colors, Frame const& f, Quality const& q) const {
    fields(reply,{"objects"});
    Scene result{colors,rows(reply.at("objects"),q)};
    validate(result,f,q);
    return result;
}
Scene Validator::patch(Scene const& current, Json const& reply, Frame const& f, Quality const& q) const {
    fields(reply, {"score","remove_ids","add_objects","update_colors"});
    integer(reply.at("score"),1,10,"score");
    Scene candidate = current;
    auto const& removals = reply.at("remove_ids");
    require(removals.is_array() && removals.size() <= current.objects.size(), "Invalid removal list");
    std::unordered_set<int> ids;
    for (auto const& value : removals)
        require(ids.insert(integer(value,1,maxUID,"remove ID")).second, "Duplicate remove ID");
    std::erase_if(candidate.objects, [&](Object const& o){ return ids.erase(o.uid) > 0; });
    require(ids.empty(), "Cannot remove unknown or foreign objects");
    auto additions = rows(reply.at("add_objects"),q);
    candidate.objects.insert(candidate.objects.end(), additions.begin(), additions.end());
    auto const& updates = reply.at("update_colors");
    require(updates.is_array() && updates.size() <= current.palette.size(), "Invalid palette delta");
    for (auto const& entry : updates) {
        fields(entry, {"slot","rgb","blending"});
        auto slot = integer(entry.at("slot"),0,int(current.palette.size())-1,"palette slot");
        require(ids.insert(slot).second, "Duplicate palette delta");
        candidate.palette.at(slot) = color(entry);
    }
    validate(candidate,f,q);
    return candidate;
}

void Validator::validate(Scene const& scene, Frame const& f, Quality const& q) const {
    require(!scene.palette.empty() && scene.palette.size() <= 8, "Invalid palette");
    require(!scene.objects.empty() && int(scene.objects.size()) <= q.maximum, "Empty or oversized slice");
    std::unordered_set<int> ids;
    int glow = 0, visual = 0;
    for (auto const& o : scene.objects) {
        require(ids.insert(o.uid).second, "Duplicate object UID");
        require(o.x >= f.left && o.x < f.right && std::abs(o.y-f.middleY) <= f.height/2,
                "Object outside slice bounds");
        require(o.slot >= 0 && size_t(o.slot) < scene.palette.size(), "Unknown palette slot");
        if (o.id == colorTrigger) continue;
        ++visual;
        // A global deny policy is stronger than corridor intersection tests:
        // no solid, slope, hazard, portal, orb, or movement trigger is admissible.
        if (glow_.contains(o.id)) {
            ++glow;
            require(scene.palette[o.slot].blending, "Glow requires blending on its channel");
        } else if (!decorations_.contains(o.id)) {
            throw Error("Unsafe or unknown object ID " + std::to_string(o.id));
        }
    }
    require(visual > 0, "Slice has no visual objects");
    require(glow * 100 <= q.glowPercent * visual, "Slice exceeds glow budget");
}

std::string Validator::encode(Scene const& scene, Lease const& lease, Frame const& f, Quality const& q) const {
    validate(scene,f,q);
    require(lease.group >= 1 && lease.group <= 9999 && scene.palette.size() == lease.channels.size(),
            "Invalid slice allocation");
    std::unordered_set<int> channels;
    for (int id : lease.channels)
        require(id > 0 && id <= 999 && channels.insert(id).second, "Invalid color allocation");

    // Construct save strings only from typed values. Never splice provider text.
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::fixed << std::setprecision(4);
    for (auto const& o : scene.objects) {
        auto channel = lease.channels.at(o.slot);
        out << "1," << o.id << ",2," << o.x << ",3," << o.y
            << ",20," << aiLayer << ",57," << lease.group;
        if (o.id == colorTrigger) {
            out << ",23," << channel << ",7," << o.rgb[0] << ",8," << o.rgb[1]
                << ",9," << o.rgb[2] << ",10," << o.seconds << ",17,"
                << scene.palette[o.slot].blending << ",35,1,36,1";
        } else {
            out << ",21," << channel << ",22," << channel << ",6," << o.rotation
                << ",32," << o.scale << ",24,-1,25," << o.z << ",96,1";
        }
        out << ';';
    }
    return out.str();
}
}
