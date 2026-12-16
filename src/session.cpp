#include "session.hpp"
#include "editor.hpp"
#include "protocol.hpp"
#include <Geode/Geode.hpp>
#include <asp/fs.hpp>
#include <atomic>
#include <future>
#include <mutex>
#include <thread>

namespace hydrogen {
namespace fs = asp::fs;
struct Session::Shared {
    LevelEditorLayer* owner;
    fs::Path file, temp, resource;
    std::atomic<bool> active{true};
    std::atomic<Signal> control{Signal::Run};
    std::mutex lock;
    View view;

    template<class F>
    auto main(F callback) {
        using T = std::invoke_result_t<F,LevelEditorLayer*>;
        auto task = std::make_shared<std::packaged_task<T()>>(
            [this,callback=std::move(callback)]() mutable -> T {
                require(active.load(),"Editor closed");
                editor::check(owner);
                return callback(owner);
            });
        auto result = task->get_future();
        geode::queueInMainThread([task] { (*task)(); });
        // Only the worker waits. No main-thread waits or lock held across the queue.
        return result.get();
    }
    void checkAuth(Provider const& p) {
        if (p.key.empty()) return;
        main([](LevelEditorLayer*) {
            auto loader = geode::Loader::get()->getInstalledMod("geode.loader");
            require(loader && !loader->getSettingValue<bool>("verbose-curl-logs"),
                    "Disable Geode Verbose Curl Logs before using an API key");
        });
    }
};

namespace {
using Shared = Session::Shared;
template<class T>
T checked(fs::Result<T> result) {
    if (result.isErr()) throw Error("HydrogenDeco storage: " + result.unwrapErr().toString());
    if constexpr (!std::is_void_v<T>) return std::move(result).unwrap();
}
struct Worker final : Host {
    Shared& data;
    Provider const& provider;
    Worker(Shared& data, Provider const& provider) : data(data),provider(provider) {}
    Layout scan() override { return data.main(editor::scan); }
    std::vector<int> allocateGroups(size_t count) override {
        return data.main([count](auto layer){ return editor::allocateGroups(layer,count); });
    }
    std::string apply(Edit const& edit, std::string const& fingerprint) override {
        return data.main([&](auto layer){ return editor::apply(layer,edit,fingerprint); });
    }
    Pixels capture(Frame const& frame, std::string const& fingerprint) override {
        return data.main([&](auto layer){ return editor::capture(layer,frame,fingerprint); });
    }
    std::string catalog() override { return checked(fs::readToString(data.resource)); }
    std::string load() override {
        auto result = fs::readToString(data.file);
        if (result.isErr() && result.unwrapErr().kind() == fs::ErrorKind::NotFound) return {};
        return checked(std::move(result));
    }
    void save(std::string const& bytes) override {
        require(data.active,"Editor closed");
        auto file = checked(fs::File::create(data.temp));
        checked(file.writeAll(bytes));
        checked(file.sync());
        file.close();
        checked(fs::rename(data.temp,data.file));
    }
    void clear() override { checked(fs::removeFile(data.file)); }
    Response send(std::string const& body) override {
        data.checkAuth(provider);
        return post(provider,body,false,[this]{ return signal() != Signal::Run; });
    }
    Signal signal() const override {
        return data.active ? data.control.load() : Signal::Pause;
    }
    void report(Status const& status) override {
        std::lock_guard guard(data.lock);
        data.view.status = status;
    }
};
}

Session::Session(LevelEditorLayer* layer) : shared(std::make_shared<Shared>()) {
    shared->owner = layer;
    auto mod = geode::Mod::get();
    auto name = "hydrogen-" + editor::identity(layer);
    shared->file = mod->getSaveDir() / (name + ".json");
    shared->temp = mod->getSaveDir() / (name + ".tmp");
    shared->resource = mod->getResourcesDir() / "gd22_object_catalog.json";
    start(Command::Inspect,{},{});
}
Session::~Session() { shared->active = false; }
View Session::view() const {
    std::lock_guard guard(shared->lock);
    return shared->view;
}
void Session::start(Command cmd, Options const& options, Provider const& provider) {
    {
        std::lock_guard guard(shared->lock);
        auto& v = shared->view;
        if (v.busy) return;
        shared->control = Signal::Run;
        v.busy = true;
        v.canInterrupt = cmd == Command::Generate || cmd == Command::Resume;
        v.status.progress.status = cmd == Command::Undo ? "Removing AI objects" : "Checking level";
    }
    std::thread([data=shared,cmd,options,provider] {
        Worker host(*data,provider);
        try {
            execute(host,cmd,options,provider);
        } catch (std::exception const& e) {
            // Re-read durable state so a failed draft still offers Resume and Undo.
            try { execute(host,Command::Inspect,options,provider); } catch (...) {}
            std::lock_guard guard(data->lock);
            data->view.status.progress.status = redact(e.what(),provider.key);
        }
        std::lock_guard guard(data->lock);
        data->view.busy = data->view.canInterrupt = false;
    }).detach();
}
void Session::interrupt(Signal signal) {
    std::lock_guard guard(shared->lock);
    if (!shared->view.canInterrupt) return;
    shared->control = signal;
    shared->view.status.progress.status = signal == Signal::Pause ? "Pausing..." : "Stopping...";
}
void Session::test(Provider provider) {
    {
        std::lock_guard guard(shared->lock);
        if (shared->view.testing) return;
        shared->view.testing = true;
        shared->view.test = "Testing connection...";
    }
    std::thread([data=shared,provider=std::move(provider)] {
        std::string result;
        try {
            auto body = connectionTest(provider);
            data->checkAuth(provider);
            auto response = post(provider,body,true,[&]{ return !data->active; });
            completion(response,provider.key);
            result = fmt::format("HTTP {} ({} ms) - JSON received",response.status,response.latencyMs);
        } catch (std::exception const& e) {
            result = redact(e.what(),provider.key);
        }
        std::lock_guard guard(data->lock);
        data->view.test = std::move(result);
        data->view.testing = false;
    }).detach();
}
}
