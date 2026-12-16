#include "session.hpp"
#include <Geode/Geode.hpp>
#include <Geode/modify/EditorUI.hpp>
#include <Geode/ui/Button.hpp>
#include <Geode/ui/Label.hpp>
#include <Geode/ui/Popup.hpp>
#include <Geode/ui/TextInput.hpp>
#include <algorithm>
#include <charconv>
#include <cmath>

namespace hydrogen::ui {
using namespace cocos2d;
using geode::Button;
using geode::Label;
using geode::Mod;
using geode::NineSlice;
using geode::TextInput;
namespace {
constexpr ccColor3B ink{20,31,52}, muted{172,197,218}, white{245,251,255};
constexpr ccColor3B blue{49,76,112}, selected{30,131,161}, mint{100,237,205};
constexpr ccColor3B green{22,135,110}, rose{161,64,89};

Provider settings() {
    auto mod = Mod::get();
    return {mod->getSavedValue<std::string>("base-url"),mod->getSavedValue<std::string>("api-key"),
            mod->getSavedValue<std::string>("model"),mod->getSavedValue<bool>("reasoning",true)};
}

Label* label(CCNode* parent, std::string text, float x, float y, float width,
             ccColor3B color = white, float scale = .42f, bool left = false) {
    auto node = Label::create(std::move(text),"bigFont.fnt");
    node->setRichTextEnabled(false);
    node->setColor(color);
    node->setLimitLabelWidth(width,scale);
    node->setAnchorPoint({left ? 0.f : .5f,.5f});
    node->setPosition({x,y});
    parent->addChild(node,2);
    return node;
}
struct Key {
    Button* button = nullptr;
    NineSlice* bg = nullptr;
    Label* caption = nullptr;
    void enable(bool on) const {
        button->setEnabled(on);
        bg->setOpacity(on ? 255 : 85);
        caption->setOpacity(on ? 255 : 115);
    }
    void highlight(bool on) const { bg->setColor(on ? selected : blue); }
    void text(std::string s) const { caption->setText(std::move(s)); }
};

Key key(CCNode* parent, std::string text, float x, float y, float w, float h,
        Button::ButtonCallback callback, ccColor3B color = blue) {
    auto container = CCNode::create();
    container->setContentSize({w,h});
    container->setAnchorPoint({.5f,.5f});
    auto bg = NineSlice::create("square02b_001.png",{0,0,80,80});
    bg->setScaleMultiplier(.22f);
    bg->setContentSize({w,h});
    bg->setPosition({w/2,h/2});
    bg->setColor(color);
    container->addChild(bg);
    auto caption = label(container,std::move(text),w/2,h/2+.5f,w-8,white,.42f);
    auto button = Button::createWithNode(container,std::move(callback));
    button->setScaleMultiplier(1.06f);
    button->setPosition({x,y});
    parent->addChild(button,3);
    return {button,bg,caption};
}

TextInput* input(CCNode* parent, float x, float y, float w, std::string placeholder, int limit) {
    auto t = TextInput::create({w,27},std::move(placeholder),"chatFont.fnt");
    t->setFontScale(.72f);
    t->setPlaceholderScale(.65f);
    t->setPadding({7,2});
    t->setFilter("");
    t->setAlignment(Label::Alignment::Left);
    t->setMaxCharCount(limit);
    t->setPosition({x,y});
    parent->addChild(t,4);
    return t;
}
std::string shortText(std::string text) {
    std::replace(text.begin(),text.end(),'\n',' ');
    if (text.size() <= 62) return text;
    size_t end = 59;
    while (end && (static_cast<unsigned char>(text[end]) & 0xc0) == 0x80) --end;
    return text.substr(0,end) + "...";
}

class Panel : public geode::Popup {
protected:
    CCNode* body = nullptr;
    bool frame(float width, float height) {
        auto win = CCDirector::sharedDirector()->getWinSize();
        float scale = std::min({1.f,(win.width-32)/width,(win.height-24)/height});
        if (!Popup::init(width*scale,height*scale,"square02b_001.png",{0,0,80,80})) return false;
        m_bgSprite->setColor(ink);
        m_bgSprite->setScaleMultiplier(.52f);
        body = CCNode::create();
        body->setScale(scale);
        body->setContentSize({width,height});
        body->setAnchorPoint({.5f,.5f});
        body->setPosition({width*scale/2,height*scale/2});
        m_mainLayer->addChild(body,1);
        return true;
    }
    template<class T, class... Args>
    static void open(Args&&... args) {
        auto popup = new T;
        if (!popup->setup(std::forward<Args>(args)...)) { delete popup; return; }
        popup->autorelease();
        popup->show();
    }
};

class Details final : public Panel {
public:
    bool setup(std::string const& text) {
        if (!frame(400,230)) return false;
        label(body,"Request details",200,207,320,mint,.58f);
        // Plain text, selectable and scrollable, with no provider markup parsing.
        auto box = TextInput::createMultiline({370,169},"","chatFont.fnt");
        box->setFontScale(.73f);
        box->setWrap(true);
        box->setFilter("");
        box->setMaxCharCount(0);
        box->setString(text);
        box->setPosition({200,101});
        body->addChild(box);
        return true;
    }
};

class Settings final : public Panel {
    std::shared_ptr<Session> session;
    TextInput *base, *token, *model;
    Label* status;
    Key reasoning, test;
    bool sendEffort;
    std::string previous;
    Provider read() {
        return {base->getString(),token->getString(),model->getString(),sendEffort};
    }
    void save() {
        auto p = read();
        auto mod = Mod::get();
        mod->setSavedValue("base-url",p.base);
        mod->setSavedValue("api-key",p.key);
        mod->setSavedValue("model",p.model);
        mod->setSavedValue("reasoning",p.reasoning);
        onClose(nullptr);
    }
    void updateReasoning() {
        reasoning.text(sendEffort ? "Send reasoning_effort: ON" : "Send reasoning_effort: OFF");
        reasoning.highlight(sendEffort);
    }
    void tick(float) {
        auto v = session->view();
        if (previous != v.test) {
            previous = v.test;
            status->setText(shortText(v.test));
        }
        test.enable(!v.testing);
    }
public:
    bool setup(std::shared_ptr<Session> value) {
        if (!frame(426,286)) return false;
        session = std::move(value);
        auto p = settings();
        label(body,"Provider settings",213,264,360,mint,.61f);
        label(body,"Base URL",18,228,84,muted,.39f,true);
        label(body,"API key",18,194,84,muted,.39f,true);
        label(body,"Model ID",18,160,84,muted,.39f,true);
        base = input(body,255,228,306,"http://127.0.0.1:11434/v1",1024);
        token = input(body,255,194,306,"Optional bearer token",4096);
        model = input(body,255,160,306,"Model ID from your server",256);
        token->setPasswordMode(true);
        base->setString(p.base);
        token->setString(p.key);
        model->setString(p.model);
        sendEffort = p.reasoning;
        reasoning = key(body,"",135,126,234,26,[this](Button*){sendEffort=!sendEffort; updateReasoning();});
        updateReasoning();
        test = key(body,"Test Connection",334,126,148,26,[this](Button*){session->test(read());},green);
        status = label(body,"Test uses the values above",18,95,311,white,.36f,true);
        key(body,"Details",371,95,74,22,[this](Button*){open<Details>(session->view().test);});
        label(body,"Keys are stored locally in Geode saves. Use HTTPS for remote servers.",213,68,390,muted,.34f);
        key(body,"Cancel",112,32,186,32,[this](Button*){onClose(nullptr);});
        key(body,"Save Settings",314,32,186,32,[this](Button*){save();},green);
        tick(0);
        schedule(schedule_selector(Settings::tick),.15f);
        return true;
    }
};

class Main final : public Panel {
    std::shared_ptr<Session> session;
    Options options;
    TextInput *theme, *from, *to;
    std::array<Key,4> modes;
    std::array<Key,3> scopes;
    std::array<Key,4> steppers;
    std::array<Key,4> presets;
    Key persistent, generate, pause, keep, accept, undo;
    Label *passes, *target, *counter, *status, *scopeHint;
    std::string detail, localIssue;
    bool restored = false;

    void loadOptions(Options const& value) {
        options = value;
        theme->setString(options.theme);
        from->setString(fmt::format("{}",options.from));
        to->setString(fmt::format("{}",options.to));
    }
    void step(int i) {
        if (i < 2) options.passes = std::clamp(options.passes + (i ? 1 : -1),2,8);
        else options.target = std::clamp(options.target + (i == 3 ? 1 : -1),7,10);
        tick(0);
    }
    static double coordinate(TextInput* field) {
        auto const& value = field->getString();
        double result = 0;
        auto end = value.data() + value.size();
        auto parsed = std::from_chars(value.data(),end,result);
        require(parsed.ec == std::errc{} && parsed.ptr == end && std::isfinite(result),
                "Enter numeric X coordinates");
        return result;
    }
    void run(Command cmd) {
        localIssue.clear();
        try {
            if (cmd == Command::Generate) {
                options.theme = theme->getString();
                if (options.scope == Scope::Custom) {
                    options.from = coordinate(from);
                    options.to = coordinate(to);
                }
                auto mod = Mod::get();
                mod->setSavedValue("theme",options.theme);
                mod->setSavedValue("quality",options.quality);
                mod->setSavedValue("persistent",options.persistent);
                mod->setSavedValue("passes",options.passes);
                mod->setSavedValue("target",options.target);
            }
            session->start(cmd,options,settings());
        } catch (std::exception const& e) { localIssue = e.what(); }
        tick(0);
    }
    void tick(float) {
        auto v = session->view();
        auto state = v.status.state;
        bool paused = !v.busy && state == State::Working;
        bool editable = !v.busy && (state == State::Empty || state == State::Accepted);
        if (!restored && !v.busy) {
            if (state != State::Empty) loadOptions(v.status.options);
            restored = true;
        }
        theme->setEnabled(editable);
        for (auto k : presets) k.enable(editable);
        for (int i=0; i<4; ++i) {
            modes[i].highlight(i == options.quality);
            modes[i].enable(editable);
            steppers[i].enable(editable && options.persistent);
        }
        for (int i=0; i<3; ++i) {
            scopes[i].highlight(i == int(options.scope));
            scopes[i].enable(editable);
        }
        persistent.text(options.persistent ? "Persistent: ON" : "Persistent: OFF");
        persistent.highlight(options.persistent);
        persistent.enable(editable);
        passes->setText(std::to_string(options.passes));
        target->setText(std::to_string(options.target));
        bool range = options.scope == Scope::Custom;
        for (auto t : {from,to}) {
            t->setVisible(range);
            t->setEnabled(editable && range);
        }
        scopeHint->setVisible(!range);
        auto q = qualities.at(options.quality);
        scopeHint->setText(fmt::format("{} units   /   {}-{} objects per slice   /   Layer 10",q.width,q.minimum,q.maximum));
        auto const& p = v.status.progress;
        counter->setText(fmt::format("Slice {}/{}    Pass {}    Score {}",p.slice,p.total,p.pass,
            p.score ? std::to_string(p.score)+"/10" : "-"));
        detail = localIssue.empty() ? p.status : localIssue;
        status->setText(shortText(detail));
        generate.text(paused ? "Resume" : "Generate");
        generate.enable(paused || editable);
        pause.enable(v.canInterrupt);
        keep.enable(v.canInterrupt || paused || (!v.busy && state == State::Review && options.persistent));
        accept.enable(!v.busy && state == State::Review);
        undo.enable(!v.busy && state != State::Empty);
    }
public:
    bool setup(std::shared_ptr<Session> value) {
        if (!frame(462,294)) return false;
        session = std::move(value);
        label(body,"HydrogenDeco",32,273,210,mint,.62f,true);
        key(body,"Settings",401,273,92,25,[this](Button*){open<Settings>(session);});
        theme = input(body,231,242,432,"Describe a theme, mood and materials...",1024);
        constexpr std::array names{"Neon","Ethereal","Industrial","Forest"};
        constexpr std::array prompts{
            "Neon city at midnight, luminous signage, rain and crisp silhouettes",
            "Ethereal sky ruins, soft moonlight, floating stone and distant stars",
            "Industrial foundry, worn steel, amber heat and rhythmic machinery",
            "Layered bioluminescent forest, jade foliage, mist and tiny fireflies"};
        for (int i=0;i<4;++i) {
            presets[i] = key(body,names[i],67.5f+109*i,214,105,22,
                [this,i,prompts](Button*){ theme->setString(prompts[i]); });
            modes[i] = key(body,qualities[i].name,67.5f+109*i,186,105,25,
                [this,i](Button*){ options.quality=i; tick(0); });
        }
        persistent = key(body,"",80,155,130,26,[this](Button*){ options.persistent=!options.persistent; tick(0); });
        label(body,"Passes",181,155,57,muted,.36f);
        label(body,"Target",334,155,56,muted,.36f);
        passes = label(body,"4",254,155,25);
        target = label(body,"9",405,155,25);
        constexpr float coords[]{225,283,376,434};
        for (int i=0;i<4;++i)
            steppers[i] = key(body,i%2 ? "+" : "-",coords[i],155,26,26,[this,i](Button*){step(i);});
        constexpr std::array ranges{"Current Slice","Custom X-Range","Full Level"};
        for (int i=0;i<3;++i)
            scopes[i] = key(body,ranges[i],85+146*i,124,140,25,
                [this,i](Button*){options.scope=Scope(i);tick(0);});
        scopeHint = label(body,"",231,95,414,muted,.37f);
        from = input(body,123,95,210,"From X (inclusive)",15);
        to = input(body,339,95,210,"To X (exclusive)",15);
        for (auto field : {from,to}) field->setFilter("-0123456789.");
        counter = label(body,"",16,71,346,mint,.38f,true);
        status = label(body,"",16,55,346,white,.35f,true);
        key(body,"Details",407,63,80,26,[this](Button*){open<Details>(detail);});
        generate = key(body,"Generate",57,25,84,32,[this](Button*) {
            run(session->view().status.state == State::Working ? Command::Resume : Command::Generate);
        },green);
        pause = key(body,"Pause",134,25,60,32,[this](Button*){session->interrupt(Signal::Pause);});
        keep = key(body,"Stop & Keep Best",229,25,120,32,[this](Button*) {
            if (session->view().busy) session->interrupt(Signal::Keep);
            else run(Command::Keep);
        });
        accept = key(body,"Accept",325,25,62,32,[this](Button*){run(Command::Accept);},green);
        undo = key(body,"Undo AI Deco",404,25,86,32,[this](Button*){run(Command::Undo);},rose);

        auto mod = Mod::get();
        Options initial;
        initial.theme = mod->getSavedValue<std::string>("theme");
        initial.quality = std::clamp(mod->getSavedValue<int>("quality",1),0,3);
        initial.persistent = mod->getSavedValue<bool>("persistent",false);
        initial.passes = std::clamp(mod->getSavedValue<int>("passes",4),2,8);
        initial.target = std::clamp(mod->getSavedValue<int>("target",9),7,10);
        initial.to = 1200;
        loadOptions(initial);
        tick(0);
        schedule(schedule_selector(Main::tick),.15f);
        return true;
    }
    static void display(std::shared_ptr<Session> session) { open<Main>(std::move(session)); }
};
}

void install(EditorUI* ui, Button::ButtonCallback callback) {
    auto size = CCDirector::sharedDirector()->getWinSize();
    auto floating = key(ui,"Hydrogen",size.width/2,size.height-17,75,25,std::move(callback),selected);
    floating.button->setID("hydrogen-button"_spr);
    floating.button->setZOrder(100);
}
}

class $modify(HydrogenEditor, EditorUI) {
    struct Fields {
        std::shared_ptr<hydrogen::Session> session;
    };
    bool init(LevelEditorLayer* layer) {
        if (!EditorUI::init(layer)) return false;
        hydrogen::ui::install(this,[this](geode::Button*) {
            auto& session = m_fields->session;
            if (!session) session = std::make_shared<hydrogen::Session>(m_editorLayer);
            hydrogen::ui::Main::display(session);
        });
        return true;
    }
};
