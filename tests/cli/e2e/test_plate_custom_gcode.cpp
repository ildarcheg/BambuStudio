// E2E: plate add-gcode / remove-gcode and the list-pauses gcode field (plan
// 2026-12-16-plate-custom-gcode-at-layer): exit codes, --json shapes, the
// --gcode escapes as they arrive from a command line, and --gcode-file.
// Input projects are built in-process (committed reference + the in-tree
// cube STL, saved via save_project); no binary fixture.
#include "test_helpers.hpp"

#include "io.hpp"
#include "project_ops.hpp"

#include <libslic3r/CustomGCode.hpp>

#include <catch2/catch.hpp>
#include <boost/filesystem.hpp>
#include <boost/nowide/fstream.hpp>
#include <nlohmann/json.hpp>

#include <functional>
#include <string>
#include <vector>

using namespace bambu_cli_test;
namespace fs = boost::filesystem;
namespace CG = Slic3r::CustomGCode;
using nlohmann::json;

namespace {

const std::string P1 = "Plate 01 test";

const std::string RECIPE =
    "; bed-drop.gcode: lower the bed 100 mm, pause, raise it back\n"
    "G91\nG1 F600\nG1 Z100\nG90\nM83\nM400 U1\nG91\nG1 Z-100\nG90\nM83\n";

// Reference + a 10 mm cube on plate 1 (layer 0.2: top layer 50), after
// <tweak>, saved to a fresh temp path.
std::string make_input(const std::string& suffix,
                       const std::function<void(bambu_cli::ProjectState&)>& tweak = {}) {
    const std::string path = fresh_temp_path(suffix);
    bambu_cli::ProjectState s;
    auto lr = bambu_cli::load_project(canonical_committed_3mf(), s);
    REQUIRE(lr.ok);
    REQUIRE(bambu_cli::add_object_to_plate(
        s, P1, canonical_committed_stl_dir() + "/cube.stl", "cube").ok);
    if (tweak) tweak(s);
    auto sr = bambu_cli::save_project(s, path);
    INFO("save_project: " << sr.error_message);
    REQUIRE(sr.ok);
    return path;
}

std::string write_file(const std::string& bytes, const std::string& suffix) {
    const std::string path = fresh_temp_path(suffix);
    boost::nowide::ofstream out(path, std::ios::out | std::ios::binary);
    out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    REQUIRE(out.good());
    return path;
}

json parse_ok(const CliResult& r) {
    INFO("stdout: " << r.stdout_text);
    INFO("stderr: " << r.stderr_text);
    REQUIRE(r.exit_code == 0);
    json j = json::parse(r.stdout_text);
    REQUIRE(j.at("status") == "ok");
    return j;
}

int run_code(const std::vector<std::string>& args) {
    auto r = spawn_cli(args);
    INFO("args: " << args.size() << " stderr: " << r.stderr_text);
    return r.exit_code;
}

std::vector<CG::Item> stored_items(const std::string& path) {
    bambu_cli::ProjectState s;
    REQUIRE(bambu_cli::load_project(path, s).ok);
    auto it = s.model.plates_custom_gcodes.find(0);
    if (it == s.model.plates_custom_gcodes.end()) return {};
    return it->second.gcodes;
}

} // namespace

TEST_CASE("plate add-gcode / remove-gcode: --json shapes and the stored text",
          "[e2e][plate][custom_gcode][json]") {
    const std::string p = make_input("_cg_shapes.3mf");
    const std::string g = write_file(RECIPE, "_bed_drop.gcode");

    json a = parse_ok(spawn_cli({"--json", "plate", "add-gcode", p, "--plate", P1,
                                 "--layer", "20", "--z", "2.6", "--gcode-file", g}));
    const json& ad = a.at("data");
    CHECK(ad.at("plate") == P1);
    CHECK(ad.at("line_count") == 11);
    REQUIRE(ad.at("custom_gcodes").size() == 2);
    CHECK(ad["custom_gcodes"][0].at("layer") == 13);
    CHECK(ad["custom_gcodes"][0].at("z").get<double>() == Approx(2.6).margin(1e-9));
    CHECK(ad["custom_gcodes"][1].at("layer") == 20);
    CHECK_FALSE(ad.contains("pauses"));

    const auto items = stored_items(p);
    REQUIRE(items.size() == 2);
    for (const auto& i : items) {
        CHECK(i.type == CG::Custom);
        CHECK(i.extra == RECIPE.substr(0, RECIPE.size() - 1));
    }

    json l = parse_ok(spawn_cli({"--json", "plate", "list-pauses", p}));
    const json& lp = l["data"]["plates"][0];
    CHECK(lp.at("pause_count") == 0);
    REQUIRE(lp.at("items").size() == 2);
    CHECK(lp["items"][0].at("type") == "custom");
    CHECK(lp["items"][0].at("status") == "ok");
    CHECK(lp["items"][0].at("gcode") == RECIPE.substr(0, RECIPE.size() - 1));

    json r = parse_ok(spawn_cli({"--json", "plate", "remove-gcode", p, "--plate", P1,
                                 "--layer", "13"}));
    CHECK(r["data"].at("plate") == P1);
    REQUIRE(r["data"].at("removed").size() == 1);
    CHECK(r["data"]["removed"][0].at("layer") == 13);
    CHECK(stored_items(p).size() == 1);

    json r2 = parse_ok(spawn_cli({"--json", "plate", "remove-gcode", p, "--plate", P1,
                                  "--all"}));
    CHECK(r2["data"].at("removed").size() == 1);
    json r3 = parse_ok(spawn_cli({"--json", "plate", "remove-gcode", p, "--plate", P1,
                                  "--all"}));
    CHECK(r3["data"].at("removed").empty());
    CHECK(stored_items(p).empty());
}

TEST_CASE("plate add-gcode: --gcode escapes from the command line",
          "[e2e][plate][custom_gcode]") {
    const std::string p = make_input("_cg_escapes.3mf");
    json a = parse_ok(spawn_cli({"--json", "plate", "add-gcode", p, "--plate", P1,
                                 "--layer", "13", "--gcode",
                                 "G91\\nG1 Z5\\nM117 a\\\\b\\tc\nG90"}));
    CHECK(a["data"].at("line_count") == 4);
    const auto items = stored_items(p);
    REQUIRE(items.size() == 1);
    CHECK(items[0].extra == "G91\nG1 Z5\nM117 a\\btc\nG90");
}

TEST_CASE("plate add-gcode / remove-gcode: text output", "[e2e][plate][custom_gcode]") {
    const std::string p = make_input("_cg_text.3mf");
    auto a = spawn_cli({"plate", "add-gcode", p, "--plate", P1, "--layer", "50",
                        "--gcode", "M117 top"});
    INFO("stdout: " << a.stdout_text << " stderr: " << a.stderr_text);
    REQUIRE(a.exit_code == 0);
    CHECK(a.stdout_text.find("custom G-code added to plate 'Plate 01 test': layer 50 (z 10) -> " +
                             p) != std::string::npos);
    auto r = spawn_cli({"plate", "remove-gcode", p, "--plate", P1, "--z", "10"});
    REQUIRE(r.exit_code == 0);
    CHECK(r.stdout_text.find("custom G-code removed from plate 'Plate 01 test': layer 50 (z 10)") !=
          std::string::npos);
    auto r2 = spawn_cli({"plate", "remove-gcode", p, "--plate", P1, "--all"});
    REQUIRE(r2.exit_code == 0);
    CHECK(r2.stdout_text.find("no custom G-code on plate 'Plate 01 test'") !=
          std::string::npos);
}

TEST_CASE("plate add-gcode: exit codes; the file is untouched on failure",
          "[e2e][plate][custom_gcode]") {
    const std::string p = make_input("_cg_codes.3mf", [](bambu_cli::ProjectState& s) {
        auto& info = s.model.plates_custom_gcodes[0];
        info.mode = CG::MultiAsSingle;
        info.gcodes.push_back({4.0, CG::PausePrint, 1, "", ""});
    });
    const std::string g = write_file("G4 S1\n", "_cg.gcode");
    const auto size_before = fs::file_size(p);
    auto add = [&](std::vector<std::string> extra) {
        std::vector<std::string> args = {"plate", "add-gcode", p, "--plate", P1};
        args.insert(args.end(), extra.begin(), extra.end());
        return run_code(args);
    };
    // Usage and text (exit 1).
    CHECK(add({"--layer", "13"}) == 1);                                    // neither
    CHECK(add({"--layer", "13", "--gcode", "G1", "--gcode-file", g}) == 1);  // both
    CHECK(add({"--layer", "13", "--gcode", ""}) == 1);                      // empty
    CHECK(add({"--layer", "13", "--gcode", "G1\\"}) == 1);   // lone backslash (no space:
    // Boost.Process would quote the arg, and the CRT reads \" as a quote)
    CHECK(add({"--layer", "13", "--gcode", "; CHANGE_LAYER"}) == 1);        // reserved tag
    CHECK(add({"--layer", "13", "--gcode", "G91\\nG1 Z1 F600\\nG90"}) == 1); // relative F
    CHECK(add({"--layer", "13", "--gcode", std::string(1024, 'G')}) == 1);
    CHECK(add({"--layer", "1", "--gcode", "G1"}) == 1);
    CHECK(add({"--gcode", "G1"}) == 1);                                     // no target
    CHECK(add({"--z", "2.65", "--gcode", "G1"}) == 1);                      // off grid
    // A missing file (exit 2).
    CHECK(add({"--layer", "13", "--gcode-file", fresh_temp_path("_none.gcode")}) == 2);
    // Plate lookup (exit 6).
    CHECK(run_code({"plate", "add-gcode", p, "--plate", "Missing", "--layer", "13",
                    "--gcode", "G1"}) == 6);
    // Top layer, and a pause on the layer (exit 7).
    CHECK(add({"--layer", "51", "--gcode", "G1"}) == 7);
    CHECK(add({"--layer", "20", "--gcode", "G1"}) == 7);
    CHECK(fs::file_size(p) == size_before);

    // Duplicate (exit 5) after a first add.
    CHECK(add({"--layer", "13", "--gcode", "G1"}) == 0);
    const auto size_after_add = fs::file_size(p);
    auto r = spawn_cli({"--json", "plate", "add-gcode", p, "--plate", P1, "--z", "2.6",
                        "--gcode", "G2"});
    CHECK(r.exit_code == 5);
    CHECK(r.stderr_text.find("duplicate_name") != std::string::npos);
    CHECK(fs::file_size(p) == size_after_add);
    // add-pause on the custom layer (exit 7).
    CHECK(run_code({"plate", "add-pause", p, "--plate", P1, "--layer", "13"}) == 7);
}

TEST_CASE("plate add-gcode: the empty-text error comes before the plate lookup",
          "[e2e][plate][custom_gcode][json]") {
    const std::string p = make_input("_cg_order.3mf");
    auto r = spawn_cli({"--json", "plate", "add-gcode", p, "--plate", "Missing",
                        "--layer", "13", "--gcode", ""});
    INFO("stderr: " << r.stderr_text);
    CHECK(r.exit_code == 1);
    CHECK(r.stderr_text.find("the custom G-code is empty") != std::string::npos);
}

TEST_CASE("plate add-gcode: --gcode-file with a non-ASCII path",
          "[e2e][plate][custom_gcode]") {
    const std::string p = make_input("_cg_utf8.3mf");
    const std::string g = write_file("M117 \xD0\xBF\xD1\x80\xD0\xB8\xD0\xB2\xD0\xB5\xD1\x82\r\n",
                                     "_\xD0\xBF\xD1\x83\xD1\x82\xD1\x8C.gcode");
    CHECK(run_code({"plate", "add-gcode", p, "--plate", P1, "--layer", "13",
                    "--gcode-file", g}) == 0);
    const auto items = stored_items(p);
    REQUIRE(items.size() == 1);
    CHECK(items[0].extra == "M117 \xD0\xBF\xD1\x80\xD0\xB8\xD0\xB2\xD0\xB5\xD1\x82");
}

TEST_CASE("plate remove-gcode: exit codes", "[e2e][plate][custom_gcode]") {
    const std::string p = make_input("_cg_rm.3mf", [](bambu_cli::ProjectState& s) {
        auto& info = s.model.plates_custom_gcodes[0];
        info.mode = CG::MultiAsSingle;
        info.gcodes.push_back({2.6, CG::Custom, 1, "", "G4 S1"});
        info.gcodes.push_back({4.0, CG::PausePrint, 1, "", ""});
    });
    auto rm = [&](std::vector<std::string> extra) {
        std::vector<std::string> args = {"plate", "remove-gcode", p};
        args.insert(args.end(), extra.begin(), extra.end());
        return run_code(args);
    };
    CHECK(rm({"--plate", P1}) == 1);
    CHECK(rm({"--plate", P1, "--all", "--layer", "13"}) == 1);
    CHECK(rm({"--plate", "", "--all"}) == 1);
    CHECK(rm({"--plate", "Missing", "--all"}) == 6);
    CHECK(rm({"--plate", P1, "--layer", "20"}) == 6);   // a pause, not custom G-code
    CHECK(stored_items(p).size() == 2);
}

TEST_CASE("plate list-pauses: the gcode field and the text-mode summary",
          "[e2e][plate][custom_gcode][json]") {
    const std::string p = make_input("_cg_list.3mf", [](bambu_cli::ProjectState& s) {
        auto& info = s.model.plates_custom_gcodes[0];
        info.mode = CG::MultiAsSingle;
        // GUI-style items: CRLF line ends, a single line, invalid UTF-8.
        info.gcodes.push_back({1.0, CG::Custom, 1, "", "M117 \"one\"\r\nG4 S1\r\nM117 two\r\n"});
        info.gcodes.push_back({2.0, CG::Custom, 1, "", "M117 single"});
        info.gcodes.push_back({3.0, CG::Custom, 1, "", "M117 \xC0\xFF\nG4"});
        info.gcodes.push_back({4.0, CG::PausePrint, 1, "", ""});
    });
    json j = parse_ok(spawn_cli({"--json", "plate", "list-pauses", p}));
    const json& items = j["data"]["plates"][0]["items"];
    REQUIRE(items.size() == 4);
    CHECK(items[0].at("gcode") == "M117 \"one\"\r\nG4 S1\r\nM117 two\r\n");
    CHECK(items[1].at("gcode") == "M117 single");
    CHECK(items[2].at("gcode") == "M117 \xEF\xBF\xBD\xEF\xBF\xBD\nG4");
    CHECK_FALSE(items[3].contains("gcode"));

    auto t = spawn_cli({"plate", "list-pauses", p});
    INFO("stdout: " << t.stdout_text);
    REQUIRE(t.exit_code == 0);
    CHECK(t.stdout_text.find("custom  z=1  layer=5  ok  \"M117 \\\"one\\\"\" (+2 more lines)") !=
          std::string::npos);
    CHECK(t.stdout_text.find("custom  z=2  layer=10  ok  \"M117 single\"") !=
          std::string::npos);
    CHECK(t.stdout_text.find("custom  z=3  layer=15  ok  \"M117 \xEF\xBF\xBD\xEF\xBF\xBD\" "
                             "(+1 more line)") != std::string::npos);
    CHECK(t.stdout_text.find("pause  z=4  layer=20  ok") != std::string::npos);
}
