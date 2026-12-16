#pragma once
#include "persistent_engine.hpp"
#include <memory>

class LevelEditorLayer;
namespace hydrogen {
struct View {
    Status status;
    bool busy = false, canInterrupt = false, testing = false;
    std::string test;
};

// Owned by EditorUI. Workers own only Shared, never a Cocos or popup reference.
class Session {
public:
    struct Shared;
    explicit Session(LevelEditorLayer*);
    ~Session();
    Session(Session const&) = delete;
    Session& operator=(Session const&) = delete;
    View view() const;
    void start(Command, Options const&, Provider const&);
    void interrupt(Signal);
    void test(Provider);
private:
    std::shared_ptr<Shared> shared;
};
}
