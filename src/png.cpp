#include "types.hpp"
#include <algorithm>
#define STB_IMAGE_WRITE_STATIC
#define STBI_WRITE_NO_STDIO
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>

namespace hydrogen {
std::string pngDataURL(Pixels pixels) {
    constexpr int stride = imageWidth * 4;
    require(pixels.size() == stride * imageHeight, "Invalid RGBA capture size");
    // glReadPixels starts at the lower left. Do not mutate global STB flip state.
    for (int y = 0; y < imageHeight / 2; ++y) {
        auto top = pixels.begin() + y * stride;
        std::swap_ranges(top, top + stride, pixels.begin() + (imageHeight - 1 - y) * stride);
    }
    Pixels png;
    auto append = [](void* context, void* bytes, int n) {
        auto& output = *static_cast<Pixels*>(context);
        auto p = static_cast<std::uint8_t*>(bytes);
        output.insert(output.end(), p, p + n);
    };
    require(stbi_write_png_to_func(append, &png, imageWidth, imageHeight, 4, pixels.data(), stride),
            "Could not encode editor screenshot");
    constexpr char table[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string result = "data:image/png;base64,";
    result.reserve(result.size() + 4 * ((png.size() + 2) / 3));
    for (size_t i = 0; i < png.size(); i += 3) {
        auto remaining = png.size() - i;
        unsigned bits = unsigned(png[i]) << 16;
        if (remaining > 1) bits |= unsigned(png[i + 1]) << 8;
        if (remaining > 2) bits |= png[i + 2];
        result += table[bits >> 18];
        result += table[(bits >> 12) & 63];
        result += remaining > 1 ? table[(bits >> 6) & 63] : '=';
        result += remaining > 2 ? table[bits & 63] : '=';
    }
    return result;
}
}
