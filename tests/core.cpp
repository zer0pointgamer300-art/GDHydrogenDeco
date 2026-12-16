#include "deco_validator.hpp"
#include "persistent_engine.hpp"
#include <algorithm>
#include <deque>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>

using namespace hydrogen;

namespace {
int checks = 0;
void check(bool value, int line) {
    ++checks;
    if (!value) throw Error("Check failed on line " + std::to_string(line));
}
#define CHECK(expr) check(bool(expr),__LINE__)

template<class Fn>
void fails(Fn fn, std::string const& message = "") {
    try { fn(); }
    catch (std::exception const& e) {
        if (std::string(e.what()).find(message) == std::string::npos)
            throw Error("Expected '" + message + "', got '" + e.what() + "'");
        ++checks;
        return;
    }
    throw Error("Did not reject: " + message);
}

std::string catalogFile() {
    std::ifstream file("resources/gd22_object_catalog.json");
    CHECK(file.good());
    std::ostringstream ss;
    ss << file.rdbuf();
    return ss.str();
}
Provider provider{"http://127.0.0.1:11434/v1///","private-test-token","local-visual",true};
Json style() {
    return parseJSON(R"({"style":"Iridescent constellations","palette":[{"rgb":[25,81,113],"blending":false},{"rgb":[101,232,242],"blending":true}]})");
}
Json draft(double x = 25) {
    return {{"objects",Json::array({{1,3624,x,20,0,0,1,-3},{2,3625,x+5,70,1,25,1.2,1},
                                    {3,899,x,60,0,47,160,182,1.5}})}};
}
Json patch(int score, bool remove = true) {
    auto result = parseJSON(R"({"score":8,"remove_ids":[],"add_objects":[],"update_colors":[]})");
    result["score"] = score;
    if (remove) {
        result["remove_ids"].push_back(1);
        result["add_objects"].push_back({4,3621,45,25,0,0,1,5});
        result["update_colors"].push_back({{"slot",0},{"rgb",{10,20,30}},{"blending",false}});
    }
    return result;
}
Response reply(Json const& result) {
    Json body = {{"choices",Json::array({{{"message",{{"content",result.dump()}}},{"finish_reason","stop"}}})}};
    return {200,12,body.dump()};
}
Options settings() {
    return {"crystal cave",0,true,4,9,Scope::Current,0,0};
}
Layout layout() {
    Layout l;
    l.gameplay = {{1,0,15,15,0,1,1,false},{13,5,200,30,0,1,1,true},{8,2,710,15,0,1,1,false}};
    l.freeColors = {998,997,995,994,993,991,990,989};
    l.guidelines = "0~1~0.5~1~1~0.8~1.5~1~";
    l.fingerprint = "original";
    l.viewX = 300;
    l.viewY = 120;
    return l;
}

void protocolChecks() {
    auto p = provider;
    CHECK(endpoint(p) == "http://127.0.0.1:11434/v1/chat/completions");
    p.base = "https://host/api/v1";
    CHECK(endpoint(p) == "https://host/api/v1/chat/completions");
    p.model = " ";
    fails([&]{ endpoint(p); },"Model ID");
    p = provider;
    for (auto url : {"", "file:///etc", "https://", "http://name@host", "https://server?key=X", "http://a\nb"}) {
        p.base = url;
        fails([&]{ endpoint(p); },"Base URL");
    }
    p = provider;
    p.key = "injection\r\nX: test";
    fails([&]{ connectionTest(p); },"control");
    p = provider;
    std::array expectedEffort{"low","medium","high","xhigh"};
    std::array expectedTokens{16384,32768,65536,65536};
    for (size_t i = 0; i < qualities.size(); ++i) {
        auto data = requestBody(p,qualities[i],Json::array({userMessage(style())}));
        auto body = parseJSON(data);
        CHECK(body["model"] == p.model);
        CHECK(body["response_format"]["type"] == "json_object");
        CHECK(body["reasoning_effort"] == expectedEffort[i]);
        CHECK(body["max_tokens"] == expectedTokens[i]);
        CHECK(data.find(p.key) == data.npos);
    }
    p.reasoning = false;
    CHECK(!parseJSON(connectionTest(p)).contains("reasoning_effort"));
    auto content = R"({"brace":"}","quote":"\"","nested":{"x":0}})";
    CHECK(extractObject(std::string("text\n```json\n") + content + "\n```") == parseJSON(content));
    CHECK(completion(reply(style()),p.key) == style());
    fails([]{ extractObject("abc"); },"No JSON");
    fails([]{ extractObject("{\"a\":{"); },"Truncated");
    fails([]{ extractObject("{} {}"); },"multiple");
    fails([]{ parseJSON(std::string(70,'[') + std::string(70,']')); },"nesting");
    fails([]{ completion({403,51,R"({"error":{"message":"denied"}})"},""); },"HTTP 403 (51 ms) - denied");
    fails([]{ completion({-7,2,"Connection refused"},""); },"Transport -7 (2 ms) - Connection refused");
    fails([]{ completion({503,49,"busy"},""); },"HTTP 503 (49 ms) - busy");
    fails([]{ completion({401,3,"invalid private-test-token"},provider.key); },"invalid [redacted]");
    fails([]{ completion(reply({{"echo",provider.key}}),provider.key); },"discarded");
    fails([]{ completion({200,1,R"({"choices":[{"finish_reason":"length"}]})"},""); },"token limit");
    fails([]{ completion({200,1,"not JSON"},""); },"HTTP 200");
    fails([]{ pngDataURL({1,2,3}); },"capture size");
    auto l = layout();
    CHECK(layoutSummary(l)["estimated_bpm"] == 120);
    CHECK(layoutSummary(l)["portals_id_x_y"].size() == 1);
    l.guidelines.clear();
    CHECK(layoutSummary(l)["estimated_bpm"].is_null());
    auto o = settings();
    for (int i = 0; i < 4; ++i) {
        o.quality = i;
        auto frames = plan(l,o);
        CHECK(frames.size() == 1);
        CHECK(frames[0].right - frames[0].left == qualities[i].width);
    }
    o.scope = Scope::Full;
    CHECK(plan(l,o).size() == 3);
    CHECK(plan(l,o).back().right == 725);
    o.scope = Scope::Custom;
    o.from = 100;
    o.to = 99;
    fails([&]{plan(l,o);},"increasing");
    o.to = 680;
    CHECK(plan(l,o).back().left == 650);
    CHECK(plan(l,o).back().right == 680);
    o.passes = 9;
    fails([&]{plan(l,o);},"pass");
}

void validatorChecks() {
    auto catalog = catalogFile();
    Validator v(catalog);
    auto tampered = parseJSON(catalog);
    tampered["decoration"]["1"] = "solid";
    fails([&]{Validator wrong(tampered.dump());},"catalog mismatch");
    auto palette = v.contract(style(),2);
    fails([&]{ v.contract(style(),1); },"palette");
    auto frame = plan(layout(),settings()).at(0);
    auto q = qualities[0];
    auto scene = v.draft(draft(),palette,frame,q);
    CHECK(scene.objects.size() == 3);
    auto code = v.encode(scene,{43,{980,981}},frame,q);
    CHECK(code.find("20,10,57,43,21,980,22,980") != code.npos);
    CHECK(code.find("20,10,57,43,23,980,7,47,8,160,9,182") != code.npos);
    CHECK(std::count(code.begin(),code.end(),';') == 3);
    fails([&]{ v.encode(scene,{0,{980,981}},frame,q); },"allocation");
    fails([&]{ v.encode(scene,{12,{980,980}},frame,q); },"allocation");
    auto patched = v.patch(scene,patch(8),frame,q);
    CHECK(patched.objects.back().uid == 4 && patched.palette[0].rgb[0] == 10);
    CHECK(scene.objects.front().uid == 1 && scene.palette[0].rgb[0] == 25);
    for (int id : {1,8,39,13,36,901,1006,9999}) {
        auto bad = draft();
        bad["objects"][0][1] = id;
        fails([&]{v.draft(bad,palette,frame,q);},"Unsafe");
    }
    for (auto const& [index,value] : std::vector<std::pair<int,Json>>{
            {0,2},{0,0},{1,4294970920LL},{1,1.5},{2,600},{2,-1},{3,9000},{4,2},{5,361},{6,10},
            {6,"1;1,8"},{7,-101}}) {
        auto bad = draft();
        bad["objects"][0][index] = value;
        fails([&]{v.draft(bad,palette,frame,q);});
    }
    auto bad = draft();
    bad["objects"][2][5] = 256;
    fails([&]{v.draft(bad,palette,frame,q);},"RGB");
    bad = draft();
    bad["layer"] = 0;
    fails([&]{v.draft(bad,palette,frame,q);},"unexpected");
    bad = patch(8);
    bad["remove_ids"] = {1,1};
    fails([&]{v.patch(scene,bad,frame,q);},"Duplicate");
    bad["remove_ids"] = {999};
    fails([&]{v.patch(scene,bad,frame,q);},"foreign");
    bad = patch(8);
    bad["update_colors"][0]["slot"] = 10;
    fails([&]{v.patch(scene,bad,frame,q);},"slot");
    fails([&]{v.patch(scene,patch(12),frame,q);},"score");
    for (auto const& mode : qualities) {
        auto objects = Json::array();
        for (int i = 1; i <= 100; ++i)
            objects.push_back({i,i<=mode.glowPercent?503:3624,i,30,1,0,1,1});
        auto valid = v.draft({{"objects",objects}},palette,frame,mode);
        auto update = patch(9,false);
        update["update_colors"].push_back({{"slot",1},{"rgb",{10,20,30}},{"blending",false}});
        fails([&]{v.patch(valid,update,frame,mode);},"blending");
        objects.back()[1] = 503;
        fails([&]{v.draft({{"objects",objects}},palette,frame,mode);},"glow budget");
        objects.clear();
        for (int i = 1; i <= mode.maximum; ++i) objects.push_back({i,3621,10,20,0,0,1,1});
        CHECK(int(v.draft({{"objects",objects}},palette,frame,mode).objects.size()) == mode.maximum);
        objects.push_back({mode.maximum+1,3621,10,20,0,0,1,1});
        fails([&]{v.draft({{"objects",objects}},palette,frame,mode);},"bounded");
    }
}

struct Fake : Host {
    Layout world = layout();
    std::string disk;
    std::map<int,Scene> live;
    std::deque<Response> server;
    std::vector<Json> requests;
    int captures = 0, writes = 0, applies = 0;
    int interruptAt = 0, failAt = 0;
    Signal control = Signal::Run;
    Status last;
    bool crashAfterApply = false;
    Layout scan() override { return world; }
    std::vector<int> allocateGroups(size_t count) override {
        std::vector<int> result;
        while (count--) result.push_back(43+int(result.size()));
        return result;
    }
    std::string apply(Edit const& edit, std::string const& fingerprint) override {
        ++applies;
        if (edit.desired.objects.empty()) {
            live.erase(edit.lease.group);
            return {};
        }
        CHECK(fingerprint == world.fingerprint);
        CHECK(!edit.encoded.empty());
        if (applies == failAt) throw Error("Simulated editor interruption");
        live[edit.lease.group] = edit.desired;
        if (crashAfterApply) throw Error("Simulated interruption after apply");
        return std::to_string(std::hash<std::string>()(edit.encoded + paletteJSON(edit.desired.palette).dump()));
    }
    Pixels capture(Frame const&, std::string const&) override {
        ++captures;
        Pixels rgba(960*540*4,255);
        rgba[0] = 3;
        return rgba;
    }
    std::string catalog() override { return catalogFile(); }
    std::string load() override { return disk; }
    void save(std::string const& bytes) override {
        CHECK(bytes.find(provider.key) == bytes.npos);
        CHECK(bytes.find("data:image") == bytes.npos);
        disk = bytes;
        ++writes;
    }
    void clear() override { disk.clear(); }
    Response send(std::string const& body) override {
        CHECK(!server.empty());
        requests.push_back(parseJSON(body));
        if (int(requests.size()) == interruptAt) control = Signal::Pause;
        auto output = server.front();
        server.pop_front();
        return output;
    }
    Signal signal() const override { return control; }
    void report(Status const& value) override { last = value; }
    void run(Command cmd = Command::Generate, Options o = settings()) { execute(*this,cmd,o,provider); }
};

void engineChecks() {
    Fake f;
    f.run(Command::Inspect);
    CHECK(f.last.state == State::Empty);
    f.server = {reply(style()),reply(draft()),reply(patch(8)),reply(patch(9,false))};
    f.run();
    CHECK(f.requests.size()==4 && f.captures==2 && f.writes>=7);
    CHECK(f.last.state==State::Review && f.last.progress.pass==3 && f.last.progress.score==9);
    CHECK(f.live.at(43).objects.back().uid == 4);
    auto contractInput = parseJSON(f.requests[0]["messages"][1]["content"].get<std::string>());
    CHECK(contractInput["reserved_free_groups"][0] == 43);
    auto layoutData = parseJSON(f.requests[1]["messages"][1]["content"].get<std::string>());
    CHECK(layoutData["layer0_readonly_id_x_y_angle_sx_sy_type"].size()==2);
    CHECK(layoutData["locked_contract"]==style());
    CHECK(f.requests[2]["messages"].size()==4 && f.requests[3]["messages"].size()==6);
    auto image = f.requests[2]["messages"][3]["content"][1];
    CHECK(image["type"]=="image_url");
    CHECK(image["image_url"]["url"].get<std::string>().starts_with("data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAA8AAAAIc"));
    CHECK(f.requests[3]["messages"][3]["content"][1]==image);
    f.run(Command::Accept);
    CHECK(f.last.state==State::Accepted);
    f.world.fingerprint = "other";
    f.run(Command::Undo);
    CHECK(f.live.empty() && f.disk.empty());
    CHECK(f.last.state==State::Empty);

    Fake single;
    auto o = settings();
    o.persistent = false;
    o.scope = Scope::Full;
    single.server = {reply(style()),reply(draft()),reply(draft(670))};
    single.run(Command::Generate,o);
    CHECK(single.requests.size()==3 && !single.captures && single.live.size()==2);
    auto state = parseJSON(single.disk);
    CHECK(state["slices"][0]["channels"] == Json({998,997}));
    CHECK(state["slices"][1]["channels"] == Json({995,994}));
    CHECK(single.live.at(44).objects.front().x == 670);
    single.run(Command::Undo);
    CHECK(single.live.empty());

    Fake best;
    o = settings();
    o.passes = 3;
    best.server = {reply(style()),reply(draft()),reply(patch(8)),reply(patch(5,false))};
    best.run(Command::Generate,o);
    CHECK(best.captures == 2 && best.live.at(43).objects.back().uid == 4);
    best.run(Command::Keep);
    CHECK(best.live.at(43).objects.front().uid == 1);
    CHECK(best.last.progress.score == 8);

    Fake pause;
    pause.interruptAt = 3;
    pause.server = {reply(style()),reply(draft()),reply(patch(8))};
    pause.run();
    CHECK(pause.last.state==State::Working && pause.last.progress.pass==1);
    CHECK(parseJSON(pause.disk)["replies"].size()==1);
    pause.live.clear(); // GD did not save the level before being backgrounded
    pause.control = Signal::Run;
    pause.world.fingerprint = "different";
    fails([&]{pause.run(Command::Resume);},"Layer 0 changed");
    CHECK(pause.live.empty());
    pause.world.fingerprint = "original";
    pause.server.push_back(reply(patch(10,false)));
    pause.run(Command::Resume);
    CHECK(pause.last.state==State::Review && pause.last.progress.score==10);
    CHECK(pause.live.size()==1 && pause.requests.size()==4);
    CHECK(pause.requests.back()["messages"].size()==4);

    Fake crash;
    crash.failAt = 1;
    crash.server = {reply(style()),reply(draft())};
    fails([&]{crash.run(Command::Generate,o);},"interruption");
    CHECK(parseJSON(crash.disk)["slices"][0]["pending"]==true);
    crash.server.push_back(reply(patch(10,false)));
    crash.run(Command::Resume);
    CHECK(crash.last.state==State::Review && crash.live.size()==1);
    auto edited = parseJSON(crash.disk);
    edited["slices"][0]["scene"]["objects"][0][1] = 8;
    crash.disk = edited.dump();
    fails([&]{crash.run(Command::Inspect);},"Unsafe");

    Fake http;
    http.server = {reply(style()),{429,350,"rate limited"}};
    fails([&]{http.run();},"HTTP 429 (350 ms) - rate limited");
    CHECK(!http.disk.empty() && http.live.empty());
    http.server.push_back(reply(draft()));
    http.server.push_back(reply(patch(10,false)));
    http.run(Command::Resume);
    CHECK(http.live.size()==1);
    Fake broken;
    auto invalid = draft();
    invalid["objects"][0][1] = 8;
    broken.server = {reply(style()),reply(invalid)};
    fails([&]{broken.run();},"Unsafe");
    CHECK(broken.applies==0);
    broken.run(Command::Undo);
    CHECK(broken.disk.empty());
    broken.world.freeColors.clear();
    fails([&]{broken.run();},"Not enough");
    CHECK(broken.requests.size()==2);
}
}

int main() {
    try {
        protocolChecks();
        validatorChecks();
        engineChecks();
        std::cout << checks << " checks passed\n";
    } catch (std::exception const& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
