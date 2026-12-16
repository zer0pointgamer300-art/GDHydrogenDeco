#pragma once
#include "protocol.hpp"
#include <unordered_set>

namespace hydrogen {
int integer(Json const& value, int low, int high, std::string_view label);
double number(Json const& value, double low, double high, std::string_view label);
std::vector<Color> readPalette(Json const&, int limit);
Json paletteJSON(std::vector<Color> const&);
Json sceneJSON(Scene const&);

class Validator {
    Json catalog_;
    std::unordered_set<int> decorations_, glow_;
    std::vector<Object> rows(Json const&, Quality const&) const;
public:
    explicit Validator(std::string_view catalog);
    Json const& catalog() const { return catalog_; }
    std::vector<Color> contract(Json const&, int maxColors) const;
    Scene draft(Json const&, std::vector<Color> const&, Frame const&, Quality const&) const;
    Scene patch(Scene const&, Json const&, Frame const&, Quality const&) const;
    void validate(Scene const&, Frame const&, Quality const&) const;
    std::string encode(Scene const&, Lease const&, Frame const&, Quality const&) const;
};
}
