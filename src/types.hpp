#pragma once
#include <array>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace hydrogen {
using Error = std::runtime_error;
inline void require(bool condition, std::string_view reason) {
    if (!condition) throw Error(std::string(reason));
}

struct Provider {
    std::string base, key, model;
    bool reasoning = true;
};
struct Quality {
    const char* name;
    const char* effort;
    int tokens, width, minimum, maximum, glowPercent;
};
inline constexpr std::array<Quality, 4> qualities{{
    {"Low",    "low",   16384, 600,  150,  300, 12},
    {"Medium", "medium",32768, 450,  350,  600, 12},
    {"High",   "high",  65536, 350,  700, 1200, 15},
    {"Ultra",  "xhigh", 65536, 275, 1200, 2000, 15}
}};
enum class Scope { Current, Custom, Full };
struct Options {
    std::string theme;
    int quality = 1;
    bool persistent = false;
    int passes = 4, target = 9;
    Scope scope = Scope::Current;
    double from = 0, to = 0;
};

struct Geometry {
    int id, type;
    double x, y, rotation, sx, sy;
    bool portal;
};
struct Layout {
    std::vector<Geometry> gameplay;
    std::vector<int> freeColors, freeGroups;
    double viewX = 0, viewY = 0;
    std::string guidelines;
    int song = 0, speed = 0;
    double offset = 0;
    std::string fingerprint;
};
struct Frame {
    double left, right, middleY, height;
    bool operator==(Frame const&) const = default;
};
struct Lease {
    int group;
    std::vector<int> channels;
    bool operator==(Lease const&) const = default;
};
inline constexpr int aiLayer = 10;
inline constexpr int colorTrigger = 899;

using RGB = std::array<int, 3>;
struct Color {
    RGB rgb{};
    bool blending = false;
    bool operator==(Color const&) const = default;
};
struct Object {
    int uid = 0, id = 0;
    double x = 0, y = 0;
    int slot = 0;
    double rotation = 0, scale = 1;
    int z = 0;
    RGB rgb{};
    double seconds = 0;
    bool operator==(Object const&) const = default;
};
struct Scene {
    std::vector<Color> palette;
    std::vector<Object> objects;
    bool operator==(Scene const&) const = default;
};
struct Revision {
    std::string stamp;
    std::vector<Color> palette;
};
struct Edit {
    Lease lease;
    Scene desired;
    std::string encoded;
    std::vector<Revision> history;
    std::string expected;
    bool pending = false;
};
struct Progress {
    int slice = 0, total = 0, pass = 0, score = 0;
    std::string status;
};
using Pixels = std::vector<std::uint8_t>;
inline constexpr int imageWidth = 960, imageHeight = 540;
std::string pngDataURL(Pixels pixels);
}
