#pragma once
#include "types.hpp"
#include <functional>

namespace hydrogen {
struct Response {
    int status;
    std::int64_t latencyMs;
    std::string body;
};
// Blocking by design. The session invokes this only on a worker thread.
Response post(Provider const& provider, std::string const& body, bool test,
              std::function<bool()> cancelled);
std::string endpoint(Provider const&);
std::string redact(std::string text, std::string const& secret);
}
