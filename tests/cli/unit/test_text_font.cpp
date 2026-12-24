// Finding and checking the font of a text object (src/cli/text_font.hpp).
//
// The fonts come from resources/fonts, so these run on every machine. The
// lookup by face name is Windows only and uses fonts every Windows has.
#include <catch2/catch.hpp>

#include "../test_helpers.hpp"
#include "exceptions.hpp"
#include "text_font.hpp"

#include <boost/filesystem.hpp>
#include <boost/nowide/fstream.hpp>

#include <cstdint>
#include <iterator>
#include <string>
#include <vector>

using namespace bambu_cli;
using Catch::Matchers::Contains;
namespace fs = boost::filesystem;

namespace {

std::string font_path(const std::string& name) {
    return std::string(BAMBU_CLI_FONT_DIR) + "/" + name;
}

const std::string REGULAR = "HarmonyOS_Sans_SC_Regular.ttf";
const std::string BOLD    = "HarmonyOS_Sans_SC_Bold.ttf";
const std::string FACE    = "HarmonyOS Sans SC";

std::vector<unsigned char> read_bytes(const std::string& path) {
    boost::nowide::ifstream in(path, std::ios::binary);
    REQUIRE(in.good());
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

std::string write_bytes(const std::string& suffix, const std::vector<unsigned char>& data, size_t size) {
    const std::string path = bambu_cli_test::fresh_temp_path(suffix);
    boost::nowide::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(size));
    REQUIRE(out.good());
    return path;
}

} // namespace

TEST_CASE("read_face_names: family and style of a regular and a bold file", "[unit][text_font]") {
    const auto regular = read_face_names(read_bytes(font_path(REGULAR)));
    REQUIRE(regular.has_value());
    CHECK(regular->family == FACE);
    CHECK(regular->style == "Regular");
    CHECK(regular->regular);

    const auto bold = read_face_names(read_bytes(font_path(BOLD)));
    REQUIRE(bold.has_value());
    CHECK(bold->family == FACE);
    CHECK(bold->style == "Bold");
    CHECK_FALSE(bold->regular);
}

TEST_CASE("read_face_names: an OpenType (CFF) font is accepted", "[unit][text_font]") {
    const auto n = read_face_names(read_bytes(font_path("SourceHanSansJP-Normal.otf")));
    REQUIRE(n.has_value());
    CHECK_THAT(n->family, Contains("Source Han Sans"));
}

TEST_CASE("load_font_file: takes the face name from the file", "[unit][text_font]") {
    const LoadedFont f = load_font_file(font_path(REGULAR));
    REQUIRE(f.file != nullptr);
    CHECK(f.face == FACE);
#ifdef _WIN32
    CHECK(f.installed.has_value());
#else
    CHECK_FALSE(f.installed.has_value());
#endif
}

TEST_CASE("load_font_file: a non-ASCII path loads", "[unit][text_font]") {
    const auto data = read_bytes(font_path("NotoSansThai-Regular.ttf"));
    const std::string path = write_bytes("_\xC5\xA1rift \xD0\x96.ttf", data, data.size());
    CHECK(load_font_file(path).face == "Noto Sans Thai");
}

TEST_CASE("load_font_file: refuses a bold file and says which style it is", "[unit][text_font]") {
    REQUIRE_THROWS_AS(load_font_file(font_path(BOLD)), BadConfigError);
    REQUIRE_THROWS_WITH(load_font_file(font_path(BOLD)), Contains("Bold"));
}

TEST_CASE("load_font_file: a missing file is file_not_found", "[unit][text_font]") {
    REQUIRE_THROWS_AS(load_font_file(font_path("no-such-font.ttf")), FileNotFoundError);
}

// stb_truetype does no bounds checks: a cut-off file must be caught before it.
TEST_CASE("load_font_file: refuses files that are not a complete font", "[unit][text_font]") {
    const auto data = read_bytes(font_path(REGULAR));
    for (size_t size : {size_t(0), size_t(3), size_t(11), size_t(2000), size_t(100000), data.size() - 1000}) {
        INFO("first " << size << " bytes");
        const std::string cut = write_bytes("_cut.ttf", data, size);
        REQUIRE_THROWS_AS(load_font_file(cut), BadConfigError);
    }
    const std::string words = "This is not a font, only some words that are long enough to look at.";
    const std::string text = write_bytes("_words.ttf", {words.begin(), words.end()}, words.size());
    REQUIRE_THROWS_AS(load_font_file(text), BadConfigError);
}

namespace {

void put_u32(std::vector<unsigned char>& d, size_t pos, uint32_t v) {
    for (int i = 0; i < 4; ++i) d[pos + i] = static_cast<unsigned char>(v >> (24 - 8 * i));
}
uint32_t get_u32(const std::vector<unsigned char>& d, size_t pos) {
    return (uint32_t(d[pos]) << 24) | (uint32_t(d[pos + 1]) << 16) | (uint32_t(d[pos + 2]) << 8) | d[pos + 3];
}

// A font collection holding <font> twice. Its second font starts at 20 + size.
std::vector<unsigned char> make_collection(const std::vector<unsigned char>& font) {
    std::vector<unsigned char> out(20, 0);
    out[0] = out[1] = 't'; out[2] = 'c'; out[3] = 'f';
    put_u32(out, 4, 0x00010000);
    put_u32(out, 8, 2);
    for (int copy = 0; copy < 2; ++copy) {
        const size_t start = out.size();
        put_u32(out, 12 + 4 * copy, static_cast<uint32_t>(start));
        out.insert(out.end(), font.begin(), font.end());
        const size_t tables = (size_t(font[4]) << 8) | font[5];
        for (size_t t = 0; t < tables; ++t) {   // table offsets count from the start of the file
            const size_t field = start + 12 + 16 * t + 8;
            put_u32(out, field, get_u32(out, field) + static_cast<uint32_t>(start));
        }
    }
    return out;
}

} // namespace

// libslic3r opens every font of a collection, not only the one that is drawn.
TEST_CASE("load_font_file: checks every font of a collection", "[unit][text_font]") {
    const auto font = read_bytes(font_path("NotoSansThai-Regular.ttf"));
    const auto both = make_collection(font);
    CHECK(load_font_file(write_bytes("_two.ttc", both, both.size())).face == "Noto Sans Thai");
    for (size_t size : {size_t(10), size_t(18), size_t(20), 20 + font.size(), 20 + font.size() + 8,
                        both.size() - 1000}) {
        INFO("first " << size << " bytes of " << both.size());
        REQUIRE_THROWS_AS(load_font_file(write_bytes("_cut.ttc", both, size)), BadConfigError);
    }
    auto many = both;
    put_u32(many, 8, 0xFFFFFFFF);   // claims far more fonts than it has
    REQUIRE_THROWS_AS(load_font_file(write_bytes("_many.ttc", many, many.size())), BadConfigError);
}

TEST_CASE("check_glyphs: accepts what the font can draw", "[unit][text_font]") {
    const LoadedFont f = load_font_file(font_path(REGULAR));
    REQUIRE_NOTHROW(check_glyphs(f.file, "Zo\xC3\xAB & Jos\xC3\xA9\n\"Mary\" <3", f.face));
}

// A glyph without an outline (no-break space) counts as missing: the tool
// drops it from its letter list and moves every later letter by one place.
TEST_CASE("check_glyphs: names the character the font can't draw", "[unit][text_font]") {
    const LoadedFont f = load_font_file(font_path(REGULAR));
    const std::vector<std::pair<std::string, std::string>> cases = {
        {"John \xE0\xB8\x81", "U+0E01"},          // Thai ko kai
        {"a\xC2\xA0" "b", "U+00A0"},              // no-break space
        {"a\tb", "U+0009"},
        {"a\xF0\x9F\x98\x80", "U+1F600"},         // outside 16 bits
    };
    for (const auto& c : cases) {
        INFO(c.second);
        REQUIRE_THROWS_AS(check_glyphs(f.file, c.first, f.face), BadConfigError);
        REQUIRE_THROWS_WITH(check_glyphs(f.file, c.first, f.face), Contains(c.second) && Contains(FACE));
    }
}

#ifdef _WIN32
TEST_CASE("load_installed_font: finds a face whatever its case", "[unit][text_font]") {
    const LoadedFont f = load_installed_font("Arial");
    REQUIRE(f.file != nullptr);
    CHECK(f.face == "Arial");
    CHECK(f.installed == true);
    CHECK(load_installed_font("arial").face == "Arial");
}

// GDI hands out another font instead of failing; that must not pass.
TEST_CASE("load_installed_font: refuses a face Windows would replace", "[unit][text_font]") {
    for (const std::string face : {"No Such Font", "Arial Bold", ""}) {
        INFO("face '" << face << "'");
        REQUIRE_THROWS_AS(load_installed_font(face), BadConfigError);
    }
    REQUIRE_THROWS_WITH(load_installed_font("No Such Font"), Contains("No Such Font"));
}

// The tool always draws with the first font of a collection file.
TEST_CASE("load_installed_font: refuses a later face of a font collection", "[unit][text_font]") {
    if (!fs::exists("C:/Windows/Fonts/cambria.ttc")) {
        WARN("cambria.ttc is not installed; skipped");
        SUCCEED();
        return;
    }
    CHECK(load_installed_font("Cambria").face == "Cambria");
    REQUIRE_THROWS_AS(load_installed_font("Cambria Math"), BadConfigError);
}

TEST_CASE("load_font_file: says whether the face is installed", "[unit][text_font]") {
    CHECK(load_font_file("C:/Windows/Fonts/arial.ttf").installed == true);
}
#else
TEST_CASE("load_installed_font: points to --font-file off Windows", "[unit][text_font]") {
    REQUIRE_THROWS_AS(load_installed_font("Arial"), BadConfigError);
    REQUIRE_THROWS_WITH(load_installed_font("Arial"), Contains("--font-file"));
}
#endif
