// Per-plate custom G-code at a layer (plan
// 2026-12-16-plate-custom-gcode-at-layer): resolve_custom_gcode and its
// helpers, add_custom_gcodes / remove_custom_gcodes, check_layer_item_z and
// the list_pauses gcode field. The project is the committed reference (one
// plate "Plate 01 test", layer_height 0.2, first layer 0.2) plus a 10 mm
// cube: grid top layer 50 at z 10. Existing items are injected straight
// into Model::plates_custom_gcodes.
#include <catch2/catch.hpp>
#include "unit_helpers.hpp"
#include "test_helpers.hpp"

#include "exception_dispatch.hpp"
#include "exceptions.hpp"
#include "io.hpp"
#include "project_ops.hpp"
#include "project_state.hpp"

#include <libslic3r/CustomGCode.hpp>
#include <libslic3r/Model.hpp>

#include <boost/filesystem.hpp>
#include <boost/nowide/convert.hpp>
#include <boost/nowide/fstream.hpp>

#include <cmath>
#include <functional>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

using bambu_cli::CustomGCodeSource;
using bambu_cli::ProjectState;
namespace CG = Slic3r::CustomGCode;

namespace {

const std::string P1 = "Plate 01 test";
const std::string PL = "plate 'Plate 01 test'";
const double NaN = std::numeric_limits<double>::quiet_NaN();

// The guide's bed-drop recipe (plan section 7), as a file would hold it.
const std::string RECIPE =
    "; bed-drop.gcode: lower the bed 100 mm, pause, raise it back\n"
    "G91\nG1 F600\nG1 Z100\nG90\nM83\nM400 U1\nG91\nG1 Z-100\nG90\nM83\n";
const std::string RECIPE_STORED = RECIPE.substr(0, RECIPE.size() - 1);

double r6(double z) { return std::round(z * 1e6) / 1e6; }

void make_project(ProjectState& s) {
    bambu_cli_unit::load_reference_into(s);
    REQUIRE(bambu_cli::add_object_to_plate(
        s, P1, bambu_cli_unit::fixture_stl("cube.stl"), "cube").ok);
}

void set_project(ProjectState& s, const std::string& key, const std::string& value) {
    s.project_config.set_deserialize_strict(key, value);
}

void put(ProjectState& s, CG::Type type, double z, const std::string& extra = "") {
    auto& info = s.model.plates_custom_gcodes[0];
    info.gcodes.push_back({z, type, 1, "", extra});
    std::stable_sort(info.gcodes.begin(), info.gcodes.end());
}

const std::vector<CG::Item>& items_of(const ProjectState& s) {
    auto it = s.model.plates_custom_gcodes.find(0);
    REQUIRE(it != s.model.plates_custom_gcodes.end());
    return it->second.gcodes;
}

CustomGCodeSource text_src(const std::string& t, bool unescape = true) {
    CustomGCodeSource src;
    src.text = t;
    src.unescape = unescape;
    return src;
}

CustomGCodeSource file_src(const std::string& path) {
    CustomGCodeSource src;
    src.file = path;
    return src;
}

std::string resolve(const std::string& t, bool unescape = false) {
    return bambu_cli::resolve_custom_gcode(text_src(t, unescape));
}

std::string write_temp(const std::string& bytes, const std::string& suffix = ".gcode") {
    const std::string path = bambu_cli_test::fresh_temp_path(suffix);
    boost::nowide::ofstream out(path, std::ios::out | std::ios::binary);
    out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    REQUIRE(out.good());
    return path;
}

// <f> throws; its message is exactly <msg> and it dispatches to <exit_code>.
void pin(const std::function<void()>& f, int exit_code, const std::string& msg) {
    INFO("expected: " << msg);
    try {
        f();
        FAIL("no throw");
    } catch (const std::exception& e) {
        CHECK(std::string(e.what()) == msg);
        CHECK(bambu_cli::exception_dispatch::dispatch(e).exit_code == exit_code);
    }
}

std::function<void()> res(const std::string& t, bool unescape = false) {
    return [t, unescape] { resolve(t, unescape); };
}

std::function<void()> add(ProjectState& s, std::vector<int> layers,
                          std::vector<double> zs = {},
                          CustomGCodeSource src = text_src("M117 hi"),
                          std::string plate = P1) {
    return [&s, layers, zs, src, plate] {
        bambu_cli::add_custom_gcodes(s, plate, layers, zs, src);
    };
}

std::function<void()> rm(ProjectState& s, std::vector<int> layers,
                         std::vector<double> zs = {}, bool all = false) {
    return [&s, layers, zs, all] {
        bambu_cli::remove_custom_gcodes(s, P1, layers, zs, all);
    };
}

} // namespace

// ---------------------------------------------------------------------------
// resolve_custom_gcode: sources and escapes
// ---------------------------------------------------------------------------

TEST_CASE("resolve_custom_gcode: --gcode escapes", "[unit][custom_gcode]") {
    CHECK(resolve("G91\\nG1 Z1", true) == "G91\nG1 Z1");
    CHECK(resolve("a\\\\b", true) == "a\\b");
    CHECK(resolve("a\\tb", true) == "atb");        // \t is a plain t
    CHECK(resolve("a\\rb", true) == "a\nb");       // \r is CR, which becomes LF
    CHECK(resolve("a\\qb", true) == "aqb");
    CHECK(resolve("a\nb", true) == "a\nb");        // a real newline passes
    CHECK(resolve("G1\tX1", true) == "G1\tX1");    // a real tab is kept
    pin(res("M117 x\\", true), 1,
        "--gcode ends with a lone backslash; write \\\\ for a backslash");
}

TEST_CASE("resolve_custom_gcode: inline text without unescape is verbatim",
          "[unit][custom_gcode]") {
    CHECK(resolve("a\\nb\\") == "a\\nb\\");
}

TEST_CASE("resolve_custom_gcode: line ends and trailing whitespace",
          "[unit][custom_gcode]") {
    CHECK(resolve("a\r\nb\rc\n") == "a\nb\nc");
    CHECK(resolve("a \t\n\n  ") == "a");
    CHECK(resolve("  G1 X1\n\nG1 X2") == "  G1 X1\n\nG1 X2");   // leading and inner kept
    CHECK(resolve(RECIPE) == RECIPE_STORED);
    CHECK(RECIPE_STORED.size() == 117);
}

TEST_CASE("resolve_custom_gcode: both or neither source -> exit 1",
          "[unit][custom_gcode]") {
    CustomGCodeSource both = text_src("G1");
    both.file = "x.gcode";
    pin([&] { bambu_cli::resolve_custom_gcode(both); }, 1,
        "give --gcode or --gcode-file, not both");
    pin([] { bambu_cli::resolve_custom_gcode(CustomGCodeSource{}); }, 1,
        "give --gcode or --gcode-file");
}

// ---------------------------------------------------------------------------
// resolve_custom_gcode: refusals, in check order
// ---------------------------------------------------------------------------

TEST_CASE("resolve_custom_gcode: empty text", "[unit][custom_gcode]") {
    pin(res(""), 1, "the custom G-code is empty");
    pin(res(" \t\n\r\n"), 1, "the custom G-code is empty");
    pin(res("", true), 1, "the custom G-code is empty");   // --gcode ""
}

TEST_CASE("resolve_custom_gcode: strict UTF-8", "[unit][custom_gcode]") {
    const std::string bad = "the custom G-code is not valid UTF-8 (line ";
    pin(res("\xC0\x80"), 1, bad + "1)");                    // overlong
    pin(res("\xE0\x80\x80"), 1, bad + "1)");                // overlong, 3 bytes
    pin(res("ok\n\xED\xA0\x80"), 1, bad + "2)");            // surrogate
    pin(res("\xF4\x90\x80\x80"), 1, bad + "1)");            // above U+10FFFF
    pin(res("\xF5\x80\x80\x80"), 1, bad + "1)");
    pin(res("G1\n\nM117 \xE2\x82"), 1, bad + "3)");         // truncated
    pin(res("\x80"), 1, bad + "1)");                        // lone continuation
    pin(res("\xEF\xBF\xBE"), 1,
        "the custom G-code contains U+FFFE, which a 3MF file cannot store (line 1)");
    pin(res("G1\n\xEF\xBF\xBF"), 1,
        "the custom G-code contains U+FFFF, which a 3MF file cannot store (line 2)");
    // CJK, a 4-byte emoji and the highest code point pass.
    CHECK(resolve("; \xE6\xB8\xA9\xE5\xBA\xA6 \xF0\x9F\x99\x82 \xF4\x8F\xBF\xBF") ==
          "; \xE6\xB8\xA9\xE5\xBA\xA6 \xF0\x9F\x99\x82 \xF4\x8F\xBF\xBF");
}

TEST_CASE("resolve_custom_gcode: control characters", "[unit][custom_gcode]") {
    pin(res("G1\x07"), 1,
        "the custom G-code contains control character 0x07 (line 1); only tab and "
        "newline are allowed");
    pin(res(std::string("G1\nG1\0X", 7)), 1,
        "the custom G-code contains control character 0x00 (line 2); only tab and "
        "newline are allowed");
    pin(res("G1\x1B"), 1,
        "the custom G-code contains control character 0x1B (line 1); only tab and "
        "newline are allowed");
    // UTF-8 is checked first.
    pin(res("\x07\xC0"), 1, "the custom G-code is not valid UTF-8 (line 1)");
}

TEST_CASE("resolve_custom_gcode: the 1023-byte limit", "[unit][custom_gcode]") {
    CHECK(resolve(std::string(1023, 'G')).size() == 1023);
    CHECK(resolve(std::string(1023, 'G') + "\n\n \t").size() == 1023);   // trailing ws
    pin(res(std::string(1024, 'G')), 1,
        "the custom G-code is 1024 bytes; the limit is 1023, the size of Bambu "
        "Studio's custom G-code editor");
    // The limit applies after normalization: CRLF counts as one byte.
    std::string crlf;
    for (int i = 0; i < 511; ++i) crlf += "G\r\n";
    CHECK(resolve(crlf).size() == 1021);
}

TEST_CASE("resolve_custom_gcode: lines the slicer reads as markers are refused",
          "[unit][custom_gcode]") {
    const std::string pre =
        "the custom G-code has lines Bambu Studio's slicer reads as its own markers or "
        "commands: ";
    pin(res("G1\n; CHANGE_LAYER\n; FEATURE: Outer wall"), 1,
        pre + "; CHANGE_LAYER, ; FEATURE: Outer wall");
    pin(res("; PAUSE_PRINTING"), 1, pre + "; PAUSE_PRINTING");
    pin(res(";_GP_ESTIMATED_PRINTING_TIME_PLACEHOLDER"), 1,
        pre + ";_GP_ESTIMATED_PRINTING_TIME_PLACEHOLDER");
    // At most five are named.
    pin(res("; WIPE_START\n; WIPE_END\n; CUSTOM_GCODE\n; COLOR_CHANGE\n; CHANGE_LAYER\n"
            "; LAYER_HEIGHT: 0.2"), 1,
        pre + "; WIPE_START, ; WIPE_END, ; CUSTOM_GCODE, ; COLOR_CHANGE, ; CHANGE_LAYER");
    // The processor only reads a tag at the start of a line, after ";".
    CHECK(resolve(";CHANGE_LAYER") == ";CHANGE_LAYER");
    CHECK(resolve("G1 X1 ; CHANGE_LAYER") == "G1 X1 ; CHANGE_LAYER");
    CHECK(resolve(" ; CHANGE_LAYER") == " ; CHANGE_LAYER");
    CHECK(resolve("; my own comment") == "; my own comment");

    // GCodeProcessor: CustomTags and its other markers.
    pin(res("; FLUSH_START"), 1, pre + "; FLUSH_START");
    pin(res("; SKIPTYPE: x"), 1, pre + "; SKIPTYPE: x");
    pin(res("; FilamentChangeGCodeEnd"), 1, pre + "; FilamentChangeGCodeEnd");
    pin(res("; Z_HEIGHT: 5"), 1, pre + "; Z_HEIGHT: 5");
    pin(res("; start printing object, unique label id: 1"), 1,
        pre + "; start printing object, unique label id: 1");
    pin(res("; stop printing object"), 1, pre + "; stop printing object");
    pin(res("; PA_LINE_CALIBRATION_START"), 1, pre + "; PA_LINE_CALIBRATION_START");
    // ";V<code>" lines run as commands in the processor: this one would
    // count a pause the printer never makes.
    pin(res(";VM400 U1"), 1, pre + ";VM400 U1");
    pin(res(";vG1 Z5"), 1, pre + ";vG1 Z5");
    pin(res(";VT1"), 1, pre + ";VT1");
    CHECK(resolve(";very slow") == ";very slow");
    CHECK(resolve(";V") == ";V");
    CHECK(resolve("; VM400") == "; VM400");
    // GCodeEditor: its ";_" markers, object / cooling / slow-down comments,
    // and the markers it finds anywhere in a line.
    pin(res(";_EXTRUDE_END"), 1, pre + ";_EXTRUDE_END");
    pin(res(";_my_note"), 1, pre + ";_my_note");
    pin(res("; OBJECT_ID: x"), 1, pre + "; OBJECT_ID: x");
    pin(res("; COOLING_NODE: 1"), 1, pre + "; COOLING_NODE: 1");
    pin(res("; Slow Down Start"), 1, pre + "; Slow Down Start");
    pin(res("G1 X1 F600 ;_EXTRUDE_SET_SPEED"), 1, pre + "G1 X1 F600 ;_EXTRUDE_SET_SPEED");
    pin(res("G1 X1 ;_WIPE"), 1, pre + "G1 X1 ;_WIPE");
    pin(res("M106 P2 S0 ;not reset fan"), 1, pre + "M106 P2 S0 ;not reset fan");
    pin(res("M106 ;set fan changing filament"), 1, pre + "M106 ;set fan changing filament");
    CHECK(resolve("; _ spaced") == "; _ spaced");
    CHECK(resolve("G1 X1 ; slow down start") == "G1 X1 ; slow down start");
    // Mixed kinds are listed in line order.
    pin(res("G1\n;VM400\n; CHANGE_LAYER\n;_X"), 1, pre + ";VM400, ; CHANGE_LAYER, ;_X");
}

TEST_CASE("resolve_custom_gcode: relative moves with a feedrate are refused",
          "[unit][custom_gcode]") {
    const auto msg = [](int line, const std::string& text) {
        return "the custom G-code has a relative move with a feedrate (line " +
               std::to_string(line) + ": " + text +
               "); Bambu Studio's G-code post-processor can drop such a line. Set the "
               "feedrate on its own line first (G1 F600) and leave F off the moves";
    };
    pin(res("G91\nG1 Z100 F600\nG90"), 1, msg(2, "G1 Z100 F600"));
    pin(res("G91\nG1 F600\nG1 Z100\nG1 X5 Y5 F1200\nG90"), 1, msg(4, "G1 X5 Y5 F1200"));
    pin(res("G91\nG0 Z1 F600"), 1, msg(2, "G0 Z1 F600"));
    pin(res("G91\nG2 X1 Y1 I1 J0 F600\nG90"), 1, msg(2, "G2 X1 Y1 I1 J0 F600"));
    pin(res("  g91 ; relative\nG1 Z1 F600"), 1, msg(2, "G1 Z1 F600"));
    pin(res("G90\nG91\nG1 Z1 F600 ; up"), 1, msg(3, "G1 Z1 F600 ; up"));
    // The recipe's form passes: the feedrate on its own line, moves without F.
    CHECK(resolve("G91\nG1 F600\nG1 Z100\nG90") == "G91\nG1 F600\nG1 Z100\nG90");
    // Absolute moves keep their F: the post-processor only drops one that
    // really goes nowhere.
    CHECK(resolve("G1 Z100 F600") == "G1 Z100 F600");
    CHECK(resolve("G91\nG90\nG1 Z5 F600") == "G91\nG90\nG1 Z5 F600");
    // Only an axis and an F together are at risk; E moves are relative
    // anyway (M83), and a comment's F is not a word.
    CHECK(resolve("G91\nG1 E2 F300\nG90") == "G91\nG1 E2 F300\nG90");
    CHECK(resolve("G91\nG1 Z1 ; F600\nG90") == "G91\nG1 Z1 ; F600\nG90");
    // Lines the post-processor doesn't parse as moves pass, as it does.
    CHECK(resolve("G91\nG1\tZ1 F600\nG90") == "G91\nG1\tZ1 F600\nG90");
    CHECK(resolve("G91\ng1 Z1 F600\nG90") == "G91\ng1 Z1 F600\nG90");
    CHECK(resolve(RECIPE) == RECIPE_STORED);
}

// ---------------------------------------------------------------------------
// resolve_custom_gcode: files
// ---------------------------------------------------------------------------

TEST_CASE("resolve_custom_gcode: --gcode-file is read verbatim",
          "[unit][custom_gcode]") {
    const auto r = [](const std::string& path) {
        return bambu_cli::resolve_custom_gcode(file_src(path));
    };
    CHECK(r(write_temp(RECIPE)) == RECIPE_STORED);
    CHECK(r(write_temp("\xEF\xBB\xBFG1\r\nG2\r\n")) == "G1\nG2");   // BOM, CRLF
    CHECK(r(write_temp("a\\nb")) == "a\\nb");                       // no unescape
    // A non-ASCII path.
    CHECK(r(write_temp("M117 x", "_\xD0\xBF\xD1\x83\xD1\x82\xD1\x8C.gcode")) == "M117 x");
}

TEST_CASE("resolve_custom_gcode: file errors", "[unit][custom_gcode]") {
    const std::string missing = bambu_cli_test::fresh_temp_path("_missing.gcode");
    pin([&] { bambu_cli::resolve_custom_gcode(file_src(missing)); }, 2,
        "G-code file not found: " + missing);
    const std::string big = write_temp(std::string(64 * 1024 + 1, 'G'));
    pin([&] { bambu_cli::resolve_custom_gcode(file_src(big)); }, 1,
        "G-code file " + big + " is larger than 64 KiB; give the text for one layer");
    // Exactly 64 KiB is read, then refused by the 1023-byte limit.
    const std::string max = write_temp(std::string(64 * 1024, 'G'));
    pin([&] { bambu_cli::resolve_custom_gcode(file_src(max)); }, 1,
        "the custom G-code is 65536 bytes; the limit is 1023, the size of Bambu "
        "Studio's custom G-code editor");
    pin([&] { bambu_cli::resolve_custom_gcode(file_src(write_temp(""))); }, 1,
        "the custom G-code is empty");
    // A directory: exit 2 on every platform (it would read as empty on POSIX).
    const std::string dir = bambu_cli_test::fresh_temp_path("_gcode_dir");
    boost::filesystem::create_directories(boost::filesystem::path(boost::nowide::widen(dir)));
    pin([&] { bambu_cli::resolve_custom_gcode(file_src(dir)); }, 2,
        "G-code file not found (a directory): " + dir);
    // UTF-16, as Windows PowerShell 5.1's Out-File writes it.
    const std::string u16le = write_temp(std::string("\xFF\xFEG\0" "1\0", 6));
    pin([&] { bambu_cli::resolve_custom_gcode(file_src(u16le)); }, 1,
        "G-code file " + u16le + " is UTF-16 text; save it as UTF-8");
    const std::string u16be = write_temp(std::string("\xFE\xFF\0G\0" "1", 6));
    pin([&] { bambu_cli::resolve_custom_gcode(file_src(u16be)); }, 1,
        "G-code file " + u16be + " is UTF-16 text; save it as UTF-8");
}

// ---------------------------------------------------------------------------
// sanitize_utf8 / summarize_gcode_text
// ---------------------------------------------------------------------------

TEST_CASE("sanitize_utf8: invalid sequences become U+FFFD", "[unit][custom_gcode]") {
    const std::string R = "\xEF\xBF\xBD";
    CHECK(bambu_cli::sanitize_utf8("G1 X1") == "G1 X1");
    CHECK(bambu_cli::sanitize_utf8("a\xC0\x80" "b") == "a" + R + R + "b");
    CHECK(bambu_cli::sanitize_utf8("a\xE2\x82") == "a" + R);           // one subpart
    CHECK(bambu_cli::sanitize_utf8("\xE2\x82x") == R + "x");
    CHECK(bambu_cli::sanitize_utf8("\xED\xA0\x80") == R + R + R);      // surrogate
    CHECK(bambu_cli::sanitize_utf8("\xEF\xBF\xBE") == "\xEF\xBF\xBE");  // valid UTF-8
    CHECK(bambu_cli::sanitize_utf8("\xF0\x9F\x99\x82") == "\xF0\x9F\x99\x82");
}

TEST_CASE("summarize_gcode_text: first line and the lines after it",
          "[unit][custom_gcode]") {
    auto sum = [](const std::string& s) {
        const auto g = bambu_cli::summarize_gcode_text(s);
        return std::make_pair(g.first_line, g.more_lines);
    };
    CHECK(sum("M117 x") == std::make_pair(std::string("M117 x"), 0));
    CHECK(sum("") == std::make_pair(std::string(), 0));
    CHECK(sum(RECIPE) == std::make_pair(RECIPE.substr(0, RECIPE.find('\n')), 10));
    CHECK(sum("a\r\nb\rc\n\n") == std::make_pair(std::string("a"), 2));
    CHECK(sum("a\r\n\r\n") == std::make_pair(std::string("a"), 0));
    CHECK(sum("\n\nx") == std::make_pair(std::string(), 2));
}

// ---------------------------------------------------------------------------
// add_custom_gcodes
// ---------------------------------------------------------------------------

TEST_CASE("add_custom_gcodes: stores {z, Custom, 1, \"\", text} at each target",
          "[unit][custom_gcode]") {
    ProjectState s;
    make_project(s);
    const auto added = bambu_cli::add_custom_gcodes(
        s, P1, {20}, {2.6}, file_src(write_temp(RECIPE)));
    REQUIRE(added.points.size() == 2);
    CHECK(added.points[0].layer == 13);
    CHECK(added.points[0].z == r6(2.6));
    CHECK(added.points[0].grid);
    CHECK(added.points[1].layer == 20);
    CHECK(added.gcode == RECIPE_STORED);
    const auto& it = items_of(s);
    REQUIRE(it.size() == 2);
    for (const auto& i : it) {
        CHECK(i.type == CG::Custom);
        CHECK(i.extruder == 1);
        CHECK(i.color.empty());
        CHECK(i.extra == RECIPE_STORED);
    }
    CHECK(it[0].print_z == r6(2.6));
    CHECK(it[1].print_z == r6(4.0));
    CHECK(s.model.plates_custom_gcodes.at(0).mode == CG::MultiAsSingle);
}

TEST_CASE("add_custom_gcodes: non-grid --z", "[unit][custom_gcode]") {
    ProjectState s;
    make_project(s);
    s.model.objects.at(0)->config.set("layer_height", 0.1);
    const auto added = bambu_cli::add_custom_gcodes(s, P1, {}, {3.05}, text_src("G4 S1"));
    REQUIRE(added.points.size() == 1);
    CHECK(added.points[0].layer == 0);
    CHECK_FALSE(added.points[0].grid);
    pin(add(s, {13}), 7,
        "cannot map --layer to a height on " + PL +
        ": object 'cube' overrides layer_height; use --z");
}

TEST_CASE("add_custom_gcodes: usage, then the text, then the plate",
          "[unit][custom_gcode]") {
    ProjectState s;
    make_project(s);
    pin(add(s, {13}, {}, text_src(""), ""), 1, "--plate must be non-empty");
    pin(add(s, {}, {}, text_src("")), 1, "give at least one --layer or --z");
    pin(add(s, {1}), 1, "layer 1 is invalid: custom G-code runs before layer N, N >= 2");
    pin(add(s, {13, 13}), 1, "layer 13 requested twice");
    pin(add(s, {}, {NaN}, CustomGCodeSource{}), 1, "z must be a finite number > 0");
    pin(add(s, {13}, {}, CustomGCodeSource{}, "Missing"), 1, "give --gcode or --gcode-file");
    // --gcode "" reaches the empty-text check, before the plate lookup.
    pin(add(s, {13}, {}, text_src(""), "Missing"), 1, "the custom G-code is empty");
    const std::string missing = bambu_cli_test::fresh_temp_path("_none.gcode");
    pin(add(s, {13}, {}, file_src(missing), "Missing"), 2,
        "G-code file not found: " + missing);
    pin(add(s, {13}, {}, text_src("G1"), "Missing"), 6, "plate 'Missing' not found");
    // Grid-dependent usage, after the lookup.
    pin(add(s, {}, {2.65}), 1,
        "z 2.65 is not a layer top of " + PL + "; nearest: 2.6 (layer 13), 2.8 (layer 14)");
    pin(add(s, {}, {0.2}), 1, "z 0.2 is the layer-1 top; custom G-code needs layer >= 2");
    pin(add(s, {13}, {2.6}), 1, "layer 13 and z 2.6 fall on the same layer");
    REQUIRE(s.model.plates_custom_gcodes.empty());
}

TEST_CASE("add_custom_gcodes: non-grid layer-1 top", "[unit][custom_gcode]") {
    ProjectState s;
    make_project(s);
    s.model.objects.at(0)->config.set("layer_height", 0.1);
    pin(add(s, {}, {0.15}), 1,
        "z 0.15 is at or below the layer-1 top (0.2); custom G-code needs layer >= 2");
}

TEST_CASE("add_custom_gcodes: state guards (exit 7), no machine_pause_gcode check",
          "[unit][custom_gcode]") {
    ProjectState s;
    make_project(s);
    SECTION("by object") {
        set_project(s, "print_sequence", "by object");
        pin(add(s, {13}), 7,
            PL + " prints by object; custom G-code needs print_sequence 'by layer'");
    }
    SECTION("spiral") {
        set_project(s, "spiral_mode", "1");
        pin(add(s, {13}), 7,
            PL + " uses spiral vase mode; custom G-code is not supported there");
    }
    SECTION("no printable instance") {
        s.model.objects.at(0)->instances[0]->printable = false;
        pin(add(s, {13}), 7, PL + " has no printable instance");
    }
    SECTION("grid guard after the state guards") {
        set_project(s, "raft_layers", "2");
        pin(add(s, {13}), 7,
            "cannot map --layer to a height on " + PL + ": raft_layers > 0; use --z");
    }
    SECTION("top layer") {
        pin(add(s, {51}), 7,
            "layer 51 (z 10.2) is above the top layer 50 (z 10) of " + PL +
            " (height 10 mm)");
    }
    SECTION("no machine_pause_gcode: add-gcode and save succeed, add-pause refuses") {
        s.project_config.erase("machine_pause_gcode");
        REQUIRE(bambu_cli::add_custom_gcodes(s, P1, {13}, {}, text_src(RECIPE, false))
                    .points.size() == 1);
        REQUIRE_THROWS_AS(bambu_cli::add_pauses(s, P1, {20}, {}),
                          bambu_cli::InvalidStateError);
        const std::string out = bambu_cli_test::fresh_temp_path("_nopause.3mf");
        const auto sr = bambu_cli::save_project(s, out);
        INFO("save_project: " << sr.error_message);
        CHECK(sr.ok);
        ProjectState back;
        REQUIRE(bambu_cli::load_project(out, back).ok);
        const auto& it = items_of(back);
        REQUIRE(it.size() == 1);
        CHECK(it[0].type == CG::Custom);
        CHECK(it[0].extra == RECIPE_STORED);
    }
    SECTION("empty machine_pause_gcode does not matter either") {
        set_project(s, "machine_pause_gcode", "");
        CHECK(bambu_cli::add_custom_gcodes(s, P1, {13}, {}, text_src("G4 S1"))
                  .points.size() == 1);
    }
}

TEST_CASE("add_custom_gcodes: conflicts with existing items", "[unit][custom_gcode]") {
    ProjectState s;
    make_project(s);
    SECTION("custom on custom -> exit 5") {
        put(s, CG::Custom, 2.6, "G4 S1");
        pin(add(s, {13}), 5, PL + " already has custom G-code at z 2.6 (layer 13)");
        pin(add(s, {}, {2.65}), 1,
            "z 2.65 is not a layer top of " + PL + "; nearest: 2.6 (layer 13), 2.8 (layer 14)");
    }
    SECTION("custom on a pause -> exit 7") {
        put(s, CG::PausePrint, 2.6);
        pin(add(s, {}, {2.6}), 7,
            PL + " already has a pause item at z 2.6 (z 2.6); one item per layer");
    }
    SECTION("a pause on custom -> exit 7") {
        put(s, CG::Custom, 2.6, "G4 S1");
        pin([&] { bambu_cli::add_pauses(s, P1, {13}, {}); }, 7,
            PL + " already has a custom item at z 2.6 (layer 13); one item per layer");
    }
    SECTION("color change, template, tool change -> exit 7") {
        for (CG::Type t : {CG::ColorChange, CG::Template, CG::ToolChange}) {
            ProjectState s2;
            make_project(s2);
            put(s2, t, 2.6);
            REQUIRE_THROWS_AS(add(s2, {13})(), bambu_cli::InvalidStateError);
        }
    }
    SECTION("all-or-nothing") {
        put(s, CG::Custom, 5.0, "G4 S1");
        REQUIRE_THROWS_AS(add(s, {13, 25})(), bambu_cli::DuplicateNameError);
        REQUIRE(items_of(s).size() == 1);
    }
    SECTION("the next layer is free") {
        put(s, CG::PausePrint, 2.6);
        REQUIRE(bambu_cli::add_custom_gcodes(s, P1, {14}, {}, text_src("G4 S1"))
                    .points.size() == 1);
        REQUIRE(items_of(s).size() == 2);
        CHECK(items_of(s)[1].type == CG::Custom);
    }
}

// ---------------------------------------------------------------------------
// remove_custom_gcodes
// ---------------------------------------------------------------------------

TEST_CASE("remove_custom_gcodes: only custom items match", "[unit][custom_gcode]") {
    ProjectState s;
    make_project(s);
    put(s, CG::Custom, 2.6, "G4 S1");
    put(s, CG::PausePrint, 2.55);   // same grid window as layer 13
    put(s, CG::PausePrint, 4.0);
    const auto removed = bambu_cli::remove_custom_gcodes(s, P1, {13}, {}, false);
    REQUIRE(removed.size() == 1);
    CHECK(removed[0].layer == 13);
    REQUIRE(items_of(s).size() == 2);
    for (const auto& i : items_of(s)) CHECK(i.type == CG::PausePrint);
    pin(rm(s, {}, {4.0}), 6, "no custom G-code at z 4 on " + PL);
    pin(rm(s, {13}), 6, "no custom G-code at layer 13 on " + PL);
}

TEST_CASE("remove_custom_gcodes: --all, the emptied entry, usage",
          "[unit][custom_gcode]") {
    ProjectState s;
    make_project(s);
    SECTION("--all with none: success no-op") {
        put(s, CG::PausePrint, 2.6);
        REQUIRE(bambu_cli::remove_custom_gcodes(s, P1, {}, {}, true).empty());
        REQUIRE(items_of(s).size() == 1);
    }
    SECTION("--all erases an entry left empty") {
        put(s, CG::Custom, 2.6, "G4 S1");
        put(s, CG::Custom, 50.0, "G4 S1");   // above the top: still removable
        REQUIRE(bambu_cli::remove_custom_gcodes(s, P1, {}, {}, true).size() == 2);
        REQUIRE(s.model.plates_custom_gcodes.empty());
    }
    SECTION("no state checks") {
        put(s, CG::Custom, 2.6, "G4 S1");
        set_project(s, "print_sequence", "by object");
        REQUIRE(bambu_cli::remove_custom_gcodes(s, P1, {}, {2.6}, false).size() == 1);
    }
    SECTION("usage") {
        pin(rm(s, {}, {}, false), 1, "give --layer, --z or --all");
        pin(rm(s, {13}, {}, true), 1, "--all is exclusive with --layer / --z");
        pin(rm(s, {1}), 1, "layer 1 is invalid: N >= 2");
    }
}

// ---------------------------------------------------------------------------
// check_layer_item_z / list_pauses
// ---------------------------------------------------------------------------

TEST_CASE("check_layer_item_z: Custom skips machine_pause_gcode, names the type",
          "[unit][custom_gcode]") {
    ProjectState s;
    make_project(s);
    set_project(s, "machine_pause_gcode", "");
    REQUIRE_NOTHROW(bambu_cli::check_layer_item_z(s, 0, 2.6, CG::Custom));
    REQUIRE_THROWS_AS(bambu_cli::check_pause_z(s, 0, 2.6), bambu_cli::InvalidStateError);
    pin([&] { bambu_cli::check_layer_item_z(s, 0, 2.65, CG::Custom); }, 7,
        "custom G-code at z 2.65 on " + PL + " is no longer on a layer top (layer >= 2)");
    set_project(s, "spiral_mode", "1");
    pin([&] { bambu_cli::check_layer_item_z(s, 0, 2.6, CG::Custom); }, 7,
        PL + " uses spiral vase mode; custom G-code is not supported there");
    CHECK(std::string(bambu_cli::layer_item_name(CG::Custom)) == "custom G-code");
    CHECK(std::string(bambu_cli::layer_item_name(CG::PausePrint)) == "pause");
}

TEST_CASE("list_pauses: custom items carry their text, made valid UTF-8",
          "[unit][custom_gcode]") {
    ProjectState s;
    make_project(s);
    put(s, CG::Custom, 1.0, "M117 a\r\nM117 b");
    put(s, CG::Custom, 2.0, "M117 \xC0\xFF");
    put(s, CG::PausePrint, 3.0);
    put(s, CG::Template, 4.0, "ignored");
    const auto items = bambu_cli::list_pauses(s, P1).at(0).items;
    REQUIRE(items.size() == 4);
    CHECK(items[0].gcode == "M117 a\r\nM117 b");
    CHECK(items[1].gcode == "M117 \xEF\xBF\xBD\xEF\xBF\xBD");
    CHECK(items[2].gcode.empty());
    CHECK(items[3].gcode.empty());
}
