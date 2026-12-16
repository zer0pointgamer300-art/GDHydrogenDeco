#pragma once
#include "llm_client.hpp"
#include <json.hpp>

namespace hydrogen {
using Json = nlohmann::json;
Json parseJSON(std::string_view text);
Json extractObject(std::string_view text);
Json completion(Response const&, std::string const& key);
std::string requestBody(Provider const&, Quality const&, Json const& messages);
std::string connectionTest(Provider const&);
Json userMessage(Json const& data, std::string image = {});
Json layoutSummary(Layout const& layout);
Json sliceInput(Layout const&, Frame const&, Quality const&, std::string const& theme,
                Json const& contract, Json const& catalog);
std::string const& systemPrompt();
std::string const& stylePrompt();
}
