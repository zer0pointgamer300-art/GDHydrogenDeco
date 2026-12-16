#pragma once
#include "llm_client.hpp"

namespace hydrogen {
enum class Command { Inspect, Generate, Resume, Keep, Accept, Undo };
enum class State { Empty, Working, Review, Accepted, Undoing };
enum class Signal { Run, Pause, Keep };
struct Status {
    State state = State::Empty;
    Progress progress;
    Options options;
};

// The engine, including all JSON work, always runs on a worker. The editor
// implements only the typed operations below, never a model-provided command.
class Host {
public:
    virtual ~Host() = default;
    virtual Layout scan() = 0;
    virtual std::vector<int> allocateGroups(size_t count) = 0;
    virtual std::string apply(Edit const&, std::string const& fingerprint) = 0;
    virtual Pixels capture(Frame const&, std::string const& fingerprint) = 0;
    virtual std::string catalog() = 0;
    virtual std::string load() = 0;
    virtual void save(std::string const&) = 0;
    virtual void clear() = 0;
    virtual Response send(std::string const& body) = 0;
    virtual Signal signal() const = 0;
    virtual void report(Status const&) = 0;
};

std::vector<Frame> plan(Layout const&, Options const&);
void execute(Host&, Command, Options const&, Provider const&);
}
