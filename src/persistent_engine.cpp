#include "persistent_engine.hpp"
#include "deco_validator.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <unordered_set>

namespace hydrogen {
namespace {
constexpr int maxSlices = 999;
constexpr int maxPalette = 8;
constexpr double limit = 1e7;

struct Slice {
    Frame frame;
    Lease lease;
    Scene current, best;
    int pass = 0, score = 0, bestScore = 0;
    std::vector<Revision> history;
    std::string stamp;
    bool pending = false;
};
struct Run {
    Options options;
    State state = State::Working;
    std::string fingerprint;
    Json contract;
    std::vector<Slice> slices;
    size_t cursor = 0;
    // Only the active thread is needed on disk. Screenshots are transient.
    Json replies = Json::array();

    Status status(std::string message) const {
        if (slices.empty()) return {state,{0,0,0,0,std::move(message)},options};
        auto index = std::min(cursor,slices.size()-1);
        auto const& slice = slices[index];
        return {state,{int(index+1),int(slices.size()),slice.pass,slice.score,std::move(message)},options};
    }
};

void checkOptions(Options const& o) {
    require(o.quality >= 0 && o.quality < int(qualities.size()), "Invalid quality mode");
    require(o.passes >= 2 && o.passes <= 8 && o.target >= 7 && o.target <= 10, "Invalid pass or score setting");
    require(o.scope >= Scope::Current && o.scope <= Scope::Full, "Invalid scope");
    if (o.scope == Scope::Custom)
        require(o.from >= -limit && o.to <= limit && o.from < o.to, "Custom range needs increasing X coordinates");
    require(o.theme.size() <= 4096 && o.theme.find_first_not_of(" \r\t\n") != o.theme.npos, "Enter a theme first");
}

Json pack(Run const& run) {
    auto const& o = run.options;
    Json slices = Json::array();
    for (auto const& s : run.slices) {
        auto const& f = s.frame;
        Json item = {{"frame",{f.left,f.right,f.middleY,f.height}}, {"group",s.lease.group},
                     {"channels",s.lease.channels}, {"pass",s.pass}, {"score",s.score},
                     {"best_score",s.bestScore}, {"pending",s.pending}, {"stamp",s.stamp},
                     {"history",Json::array()}};
        for (auto const& rev : s.history)
            item["history"].push_back({{"stamp",rev.stamp},{"palette",paletteJSON(rev.palette)}});
        if (s.pass) item["scene"] = sceneJSON(s.current);
        if (s.bestScore) item["best"] = sceneJSON(s.best);
        slices.push_back(std::move(item));
    }
    return {{"version",1},{"state",int(run.state)},{"layout",run.fingerprint},{"cursor",run.cursor},
            {"options",{{"theme",o.theme},{"quality",o.quality},{"persistent",o.persistent},
                        {"passes",o.passes},{"target",o.target},{"scope",int(o.scope)},{"from",o.from},{"to",o.to}}},
            {"style_contract",run.contract},{"replies",run.replies},{"slices",std::move(slices)}};
}

Run unpack(std::string const& data, Validator const& validator) {
    auto root = parseJSON(data);
    require(root.at("version") == 1, "Unsupported HydrogenDeco checkpoint");
    Run run;
    run.state = State(integer(root.at("state"),1,4,"checkpoint state"));
    run.fingerprint = root.at("layout").get<std::string>();
    require(!run.fingerprint.empty(), "Missing layout identity");
    auto const& o = root.at("options");
    run.options = {o.at("theme").get<std::string>(),integer(o.at("quality"),0,3,"quality"),
        o.at("persistent").get<bool>(),integer(o.at("passes"),2,8,"passes"),
        integer(o.at("target"),7,10,"target"),Scope(integer(o.at("scope"),0,2,"scope")),
        number(o.at("from"),-limit,limit,"range"),number(o.at("to"),-limit,limit,"range")};
    checkOptions(run.options);
    auto const& q = qualities[run.options.quality];
    run.contract = root.at("style_contract");
    int slots = int(validator.contract(run.contract,maxPalette).size());
    auto const& slices = root.at("slices");
    require(slices.is_array() && !slices.empty() && slices.size() <= maxSlices, "Invalid checkpoint slices");
    run.cursor = integer(root.at("cursor"),0,int(slices.size()),"slice index");
    std::unordered_set<int> colors, groups;
    for (auto const& item : slices) {
        Slice s{};
        auto const& f = item.at("frame");
        s.frame = {number(f.at(0),-limit,limit,"left"),number(f.at(1),-limit,limit,"right"),
                   number(f.at(2),-limit,limit,"Y"),number(f.at(3),1,2*limit,"height")};
        require(s.frame.left < s.frame.right && s.frame.right-s.frame.left <= q.width + .01, "Invalid slice width");
        s.lease.group = integer(item.at("group"),1,9999,"group");
        require(groups.insert(s.lease.group).second, "Repeated rollback group");
        auto const& channels = item.at("channels");
        require(channels.is_array() && int(channels.size()) == slots, "Invalid channel allocation");
        for (auto const& value : channels) {
            int id = integer(value,1,999,"channel");
            require(colors.insert(id).second, "Repeated channel");
            s.lease.channels.push_back(id);
        }
        s.pass = integer(item.at("pass"),0,run.options.persistent ? run.options.passes : 1,"pass");
        s.score = integer(item.at("score"),0,10,"score");
        s.bestScore = integer(item.at("best_score"),0,10,"best score");
        s.pending = item.at("pending").get<bool>();
        s.stamp = item.at("stamp").get<std::string>();
        auto loadScene = [&](Json const& obj) {
            auto palette = readPalette(obj.at("palette"),slots);
            require(int(palette.size()) == slots, "Invalid checkpoint palette size");
            return validator.draft({{"objects",obj.at("objects")}},palette,s.frame,q);
        };
        if (s.pass) s.current = loadScene(item.at("scene"));
        if (s.bestScore) s.best = loadScene(item.at("best"));
        auto const& history = item.at("history");
        require(history.is_array() && history.size() <= 32, "Invalid revision history");
        for (auto const& rev : history) {
            auto palette = readPalette(rev.at("palette"),slots);
            require(int(palette.size()) == slots, "Invalid revision colors");
            s.history.push_back({rev.at("stamp").get<std::string>(),std::move(palette)});
        }
        require(!s.pass || s.pending || !s.stamp.empty(), "Missing revision stamp");
        run.slices.push_back(std::move(s));
    }
    run.replies = root.at("replies");
    require(run.replies.is_array() && run.replies.size() <= 8, "Invalid conversation");
    return run;
}

void persist(Host& host, Run const& run) {
    host.save(pack(run).dump());
}

void synchronize(Host& host, Validator const& validator, Run& run, Slice& slice, bool remove = false) {
    if (!slice.pass) return;
    Edit edit{slice.lease,{}, {},slice.history,slice.stamp,slice.pending};
    if (!remove) {
        edit.desired = slice.current;
        edit.encoded = validator.encode(slice.current,slice.lease,slice.frame,qualities[run.options.quality]);
    }
    auto stamp = host.apply(edit,remove ? std::string{} : run.fingerprint);
    if (remove) return;
    require(!stamp.empty(), "Editor did not confirm the edit");
    if (slice.pending || slice.stamp != stamp) {
        slice.stamp = stamp;
        slice.pending = false;
        if (std::none_of(slice.history.begin(),slice.history.end(),[&](Revision const& revision) {
            return revision.stamp == stamp && revision.palette == slice.current.palette;
        })) slice.history.push_back({stamp,slice.current.palette});
        persist(host,run);
    }
}

void publishPass(Host& host, Validator const& validator, Run& run, Slice& slice) {
    // Write-ahead snapshot lets a resumed session recognize either side of
    // an interrupted edit, including a GD save older than the checkpoint.
    slice.pending = true;
    persist(host,run);
    synchronize(host,validator,run,slice);
}

Json system(std::string const& prompt) { return {{"role","system"},{"content",prompt}}; }
Json assistant(Json const& data) { return {{"role","assistant"},{"content",data.dump()}}; }
Json critique(int pass, Frame const& frame, std::string image) {
    return userMessage({{"task","critique"},{"pass",pass},{"frame_center_y",frame.middleY},
                        {"frame_height",frame.height},{"frame_center_x",(frame.left+frame.right)/2}},
                       std::move(image));
}

Run start(Host& host, Validator const& validator, Options const& options, Provider const& provider,
          Layout& layout) {
    auto frames = plan(layout,options);
    auto count = frames.size();
    auto capacity = std::min(maxPalette,int(layout.freeColors.size()/count));
    require(capacity > 0, "Not enough isolated color channels. Select a smaller range.");
    layout.freeGroups = host.allocateGroups(count);
    require(layout.freeGroups.size() == count, "Insufficient free rollback groups");
    Run run;
    run.fingerprint = layout.fingerprint;
    run.options = options;
    host.report({State::Working,{1,int(count),0,0,"Locking style contract"},options});
    auto info = layoutSummary(layout);
    info["theme"] = options.theme;
    info["max_palette"] = capacity;
    info["free_channels"] = layout.freeColors;
    info["reserved_free_groups"] = layout.freeGroups;
    info["slices"] = count;
    auto const& q = qualities[options.quality];
    auto messages = Json::array({system(stylePrompt()),userMessage(info)});
    run.contract = completion(host.send(requestBody(provider,q,messages)),provider.key);
    auto colors = validator.contract(run.contract,capacity);
    size_t next = 0;
    for (size_t i = 0; i < count; ++i) {
        Slice slice{};
        slice.frame = frames[i];
        slice.lease.group = layout.freeGroups[i];
        for (size_t j = 0; j < colors.size(); ++j)
            slice.lease.channels.push_back(layout.freeColors.at(next++));
        run.slices.push_back(std::move(slice));
    }
    persist(host,run);
    return run;
}

void finish(Host& host, Validator const& validator, Run& run, bool keep) {
    if (keep) {
        host.report(run.status("Restoring highest-scored renders"));
        for (auto& s : run.slices) {
            if (s.bestScore && s.current != s.best) {
                s.current = s.best;
                s.score = s.bestScore;
                publishPass(host,validator,run,s);
            }
        }
    }
    run.state = State::Review;
    run.replies = Json::array();
    persist(host,run);
    host.report(run.status(keep ? "Stopped. Review best available renders." : "Ready for review. Accept or undo."));
}

void generate(Host& host, Validator const& validator, Run& run, Layout const& layout, Provider const& provider) {
    auto const& o = run.options;
    auto const& q = qualities[o.quality];
    auto palette = validator.contract(run.contract,maxPalette);
    auto interrupted = [&]() {
        auto signal = host.signal();
        if (signal == Signal::Run) return false;
        if (signal == Signal::Keep) finish(host,validator,run,true);
        else host.report(run.status("Paused. Resume from checkpoint."));
        return true;
    };
    while (run.cursor < run.slices.size()) {
        if (interrupted()) return;
        auto& s = run.slices[run.cursor];
        require(run.replies.size() == size_t(s.pass), "Checkpoint thread does not match pass");
        auto messages = Json::array({system(systemPrompt()),userMessage(
            sliceInput(layout,s.frame,q,o.theme,run.contract,validator.catalog()))});
        for (size_t i = 0; i < run.replies.size(); ++i) {
            if (i) messages.push_back(critique(int(i+1),s.frame,{}));
            messages.push_back(assistant(run.replies.at(i)));
        }
        while (s.pass == 0 || (o.persistent && s.pass < o.passes && s.score < o.target)) {
            if (interrupted()) return;
            auto status = run.status(s.pass ? "Capturing slice" : "Requesting draft");
            ++status.progress.pass;
            host.report(status);
            if (s.pass) {
                auto image = pngDataURL(host.capture(s.frame,run.fingerprint));
                messages.push_back(critique(s.pass+1,s.frame,std::move(image)));
                status.progress.status = "Requesting visual critique";
                host.report(status);
                if (interrupted()) return;
            }
            auto response = host.send(requestBody(provider,q,messages));
            if (interrupted()) return;
            auto reply = completion(response,provider.key);
            if (!s.pass) {
                s.current = validator.draft(reply,palette,s.frame,q);
            } else {
                auto candidate = validator.patch(s.current,reply,s.frame,q);
                // A score belongs to the image just sent, never to an unrendered patch.
                s.score = integer(reply.at("score"),1,10,"score");
                if (s.score > s.bestScore) {
                    s.bestScore = s.score;
                    s.best = s.current;
                }
                if (s.score < o.target) s.current = std::move(candidate);
            }
            ++s.pass;
            messages.push_back(assistant(reply));
            run.replies.push_back(std::move(reply));
            host.report(run.status("Saving validated pass"));
            publishPass(host,validator,run,s);
            if (interrupted()) return;
        }
        ++run.cursor;
        run.replies = Json::array();
        persist(host,run);
    }
    finish(host,validator,run,false);
}
}

std::vector<Frame> plan(Layout const& layout, Options const& o) {
    checkOptions(o);
    double width = qualities[o.quality].width;
    double left = layout.viewX - width/2, right = left + width;
    if (o.scope == Scope::Custom) {
        left = o.from;
        right = o.to;
    } else if (o.scope == Scope::Full) {
        require(!layout.gameplay.empty(), "Full Level needs Layer 0 objects");
        auto [first,last] = std::minmax_element(layout.gameplay.begin(),layout.gameplay.end(),
            [](auto const& a, auto const& b){return a.x < b.x;});
        left = first->x - 15;
        right = last->x + 15;
    }
    require(left >= -limit && right <= limit && left < right, "Invalid level bounds");
    require((right-left)/width <= maxSlices, "Too many slices. Use a smaller custom range.");
    std::vector<Frame> result;
    double middle = layout.viewY;
    for (double x = left; x < right; x += width) {
        double end = std::min(x+width,right);
        double low = limit, high = -limit;
        for (auto const& g : layout.gameplay) {
            if (g.x < x - 60 || g.x >= end + 60) continue;
            low = std::min(low,g.y);
            high = std::max(high,g.y);
        }
        if (low <= high) middle = (low+high)/2;
        result.push_back({x,end,middle,std::max({270., (end-x+60)*9/16, high-low+120})});
    }
    return result;
}

void execute(Host& host, Command cmd, Options const& options, Provider const& provider) {
    auto saved = host.load();
    if (saved.empty() && cmd == Command::Inspect) {
        host.report({State::Empty,{0,0,0,0,"Ready"},options});
        return;
    }
    Validator validator(host.catalog());
    Run run;
    Layout layout;
    if (!saved.empty()) run = unpack(saved,validator);
    else require(cmd == Command::Generate, "No checkpoint for this level");
    if (cmd == Command::Inspect) {
        auto text = run.state == State::Working ? "Checkpoint found. Resume or undo." :
                    run.state == State::Undoing ? "Undo interrupted. Retry undo." :
                    run.state == State::Accepted ? "Accepted. Undo available until next run." : "Review, accept or undo.";
        host.report(run.status(text));
        return;
    }
    if (cmd == Command::Undo) {
        run.state = State::Undoing;
        persist(host,run);
        for (auto& slice : run.slices) synchronize(host,validator,run,slice,true);
        host.clear();
        host.report({State::Empty,{0,0,0,0,"AI decoration removed"},run.options});
        return;
    }
    if (cmd == Command::Generate) {
        require(saved.empty() || run.state == State::Accepted, "Resume, accept or undo the existing run first");
        endpoint(provider);
        checkOptions(options);
        layout = host.scan();
        run = start(host,validator,options,provider,layout);
    } else {
        require(run.state != State::Undoing, "Complete Undo AI Deco first");
        if (cmd == Command::Resume) {
            require(run.state == State::Working, "This run is complete");
            endpoint(provider);
        }
        if (cmd == Command::Accept) require(run.state == State::Review, "Stop or finish the run first");
        host.report(run.status("Checking saved slices"));
        layout = host.scan();
        require(layout.fingerprint == run.fingerprint, "Layer 0 changed. Restore the layout or undo AI deco.");
        for (auto& slice : run.slices) synchronize(host,validator,run,slice);
        if (cmd == Command::Accept) {
            run.state = State::Accepted;
            persist(host,run);
            host.report(run.status("Accepted. Save your level in GD."));
            return;
        }
        if (cmd == Command::Keep) {
            require(run.state != State::Accepted, "Already accepted");
            finish(host,validator,run,true);
            return;
        }
    }
    generate(host,validator,run,layout,provider);
}
}
