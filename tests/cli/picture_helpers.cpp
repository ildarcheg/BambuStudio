#include "picture_helpers.hpp"
#include "test_helpers.hpp"

#include <catch2/catch.hpp>
#include <boost/nowide/fstream.hpp>
#include <png.h>

#include <cstring>

namespace bambu_cli_test {

Picture make_picture(unsigned int width, unsigned int height, uint8_t seed) {
    Picture p;
    p.width = width; p.height = height;
    p.rgba.reserve(size_t(width) * height * 4);
    for (unsigned int y = 0; y < height; ++y)
        for (unsigned int x = 0; x < width; ++x) {
            p.rgba.push_back(static_cast<uint8_t>(x * 255 / width));
            p.rgba.push_back(static_cast<uint8_t>(y * 255 / height));
            p.rgba.push_back(seed);
            p.rgba.push_back(static_cast<uint8_t>(x + 3 * y));
        }
    return p;
}

Picture placeholder_picture() {
    Picture p;
    p.width = p.height = 128;
    p.rgba.assign(128 * 128 * 4, 0xC0);
    return p;
}

std::vector<uint8_t> encode_png(const Picture& p, PngKind kind) {
    png_image img;
    std::memset(&img, 0, sizeof(img));
    img.version = PNG_IMAGE_VERSION;
    img.width = p.width; img.height = p.height;

    const size_t n = size_t(p.width) * p.height;
    std::vector<uint8_t>      buf8;
    std::vector<png_uint_16>  buf16;
    std::vector<uint8_t>      map;
    const void*               data = nullptr;
    switch (kind) {
        case PngKind::Rgba8:
            img.format = PNG_FORMAT_RGBA; data = p.rgba.data(); break;
        case PngKind::Rgb8:
            img.format = PNG_FORMAT_RGB;
            for (size_t i = 0; i < n; ++i)
                buf8.insert(buf8.end(), &p.rgba[i * 4], &p.rgba[i * 4] + 3);
            data = buf8.data(); break;
        case PngKind::Gray8:
            img.format = PNG_FORMAT_GRAY;
            for (size_t i = 0; i < n; ++i) buf8.push_back(p.rgba[i * 4]);
            data = buf8.data(); break;
        case PngKind::Palette8:
            img.format = PNG_FORMAT_RGB_COLORMAP;
            img.colormap_entries = 256;
            for (int i = 0; i < 256; ++i) {
                map.push_back(uint8_t(i)); map.push_back(uint8_t(255 - i)); map.push_back(7);
            }
            for (size_t i = 0; i < n; ++i) buf8.push_back(p.rgba[i * 4]);
            data = buf8.data(); break;
        case PngKind::Rgb16:
            img.format = PNG_FORMAT_LINEAR_RGB;
            for (size_t i = 0; i < n; ++i)
                for (int c = 0; c < 3; ++c)
                    buf16.push_back(static_cast<png_uint_16>(p.rgba[i * 4 + c] * 257));
            data = buf16.data(); break;
    }
    png_alloc_size_t size = 0;
    REQUIRE(png_image_write_to_memory(&img, nullptr, &size, 0, data, 0, map.data()));
    std::vector<uint8_t> out(size);
    REQUIRE(png_image_write_to_memory(&img, out.data(), &size, 0, data, 0, map.data()));
    out.resize(size);
    return out;
}

Picture decode_picture(const std::vector<uint8_t>& png) {
    png_image img;
    std::memset(&img, 0, sizeof(img));
    img.version = PNG_IMAGE_VERSION;
    REQUIRE(!png.empty());
    REQUIRE(png_image_begin_read_from_memory(&img, png.data(), png.size()));
    img.format = PNG_FORMAT_RGBA;
    Picture p;
    p.width = img.width; p.height = img.height;
    p.rgba.resize(PNG_IMAGE_SIZE(img));
    REQUIRE(png_image_finish_read(&img, nullptr, p.rgba.data(), 0, nullptr));
    return p;
}

std::string write_temp(const std::vector<uint8_t>& bytes, const std::string& suffix) {
    const std::string path = fresh_temp_path(suffix);
    boost::nowide::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes.data()),
              static_cast<std::streamsize>(bytes.size()));
    REQUIRE(out.good());
    return path;
}

std::vector<std::string> picture_entries(const std::string& project, int n) {
    const auto raw = read_zip_entry(project, "Metadata/model_settings.config");
    const std::string xml(raw.begin(), raw.end());
    size_t at = 0;
    for (int i = 0; i < n; ++i) {
        at = xml.find("<plate>", at);
        REQUIRE(at != std::string::npos);
        ++at;
    }
    const std::string plate = xml.substr(at, xml.find("</plate>", at) - at);
    std::vector<std::string> out;
    for (size_t k = plate.find("key=\""); k != std::string::npos; k = plate.find("key=\"", k)) {
        k += 5;
        const std::string key = plate.substr(k, plate.find('"', k) - k);
        if (key == "thumbnail_file" || key == "thumbnail_no_light_file" ||
            key == "top_file" || key == "pick_file")
            out.push_back(key);
    }
    return out;
}

} // namespace bambu_cli_test
