#include "llm_client.hpp"
#include <Geode/utils/web.hpp>
#include <chrono>
#include <future>

namespace hydrogen {
Response post(Provider const& provider, std::string const& body, bool test,
              std::function<bool()> cancelled) {
    using namespace std::chrono;
    auto url = endpoint(provider);
    geode::utils::web::WebRequest request;
    request.followRedirects(false)
        .timeout(asp::Duration::fromSecs(test ? 45 : 900))
        .header("Content-Type", "application/json")
        .bodyString(body);
    if (!provider.key.empty()) request.header("Authorization", "Bearer " + provider.key);

    auto start = steady_clock::now();
    using geode::utils::web::WebResponse;
    auto result = std::make_shared<std::promise<WebResponse>>();
    auto ready = result->get_future();
    // Geode delivers the opaque response on its main queue. The callback only
    // transfers ownership. Parsing and body access stay on this worker.
    auto task = geode::async::spawn(request.post(std::move(url)),
        [result](WebResponse response) { result->set_value(std::move(response)); });
    while (ready.wait_for(milliseconds(100)) != std::future_status::ready) {
        if (cancelled()) {
            task.abort();
            return {-998,duration_cast<milliseconds>(steady_clock::now()-start).count(),"Request cancelled"};
        }
    }
    auto response = ready.get();
    auto elapsed = duration_cast<milliseconds>(steady_clock::now() - start).count();
    if (response.data().size() > 8 * 1024 * 1024)
        throw Error("HTTP " + std::to_string(response.code()) + " - Response exceeds 8 MiB");
    return {response.code(), elapsed, response.string().unwrapOr("")};
}
}
