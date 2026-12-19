#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace bambu_cli_test {

// An image, RGBA, 8 bits per channel, top row first.
struct Picture {
    unsigned int         width = 0, height = 0;
    std::vector<uint8_t> rgba;
    bool operator==(const Picture& o) const {
        return width == o.width && height == o.height && rgba == o.rgba;
    }
};

// A test picture with no symmetry, so a flip, a mirror or a swap with
// another <seed> shows. Alpha varies, including 0 with a colour.
Picture make_picture(unsigned int width, unsigned int height, uint8_t seed = 0);

// The gray 128x128 picture a save writes for a plate that has none.
Picture placeholder_picture();

enum class PngKind { Rgba8, Rgb8, Gray8, Palette8, Rgb16 };
std::vector<uint8_t> encode_png(const Picture& p, PngKind kind = PngKind::Rgba8);

// Test-fails (REQUIRE) on undecodable input.
Picture decode_picture(const std::vector<uint8_t>& png);

// Write <bytes> to a fresh temp path ending in <suffix>; returns the path.
std::string write_temp(const std::vector<uint8_t>& bytes, const std::string& suffix);

// The picture entries model_settings.config lists for the 1-based plate
// <n>, e.g. {"thumbnail_file", "top_file"}, in document order.
std::vector<std::string> picture_entries(const std::string& project, int n);

} // namespace bambu_cli_test
