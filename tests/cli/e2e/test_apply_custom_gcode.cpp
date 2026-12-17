// E2E: project apply with plate.add-gcode / plate.remove-gcode (plan
// 2026-12-16-plate-custom-gcode-at-layer, sections 2 and 6): 'gcode' taken
// verbatim, 'gcode_file' relative to the manifest's directory, and the
// post-loop re-check naming plate.add-gcode. Input projects are built
// in-process (committed reference + the in-tree cube STL); no binary
// fixture.
#include "test_helpers.hpp"

#include "io.hpp"
#include "project_ops.hpp"

#include <libslic3r/CustomGCode.hpp>

#include <catch2/catch.hpp>
#include <boost/filesystem.hpp>
#include <boost/nowide/fstream.hpp>
#include <nlohmann/json.hpp>

#include <initializer_list>
#include <iterator>
#include <string>
#include <vector>

using namespace bambu_cli_test;
namespace fs = boost::filesystem;
namespace CG = Slic3r::CustomGCode;
using nlohmann::json;

namespace {

const std::string P1 = "Plate 01 test";

std::string make_input(const std::string& suffix) {
    const std::string path = fresh_temp_path(suffix);
    bambu_cli::ProjectState s;
    REQUIRE(bambu_cli::load_project(canonical_committed_3mf(), s).ok);
    REQUIRE(bambu_cli::add_object_to_plate(
        s, P1, canonical_committed_stl_dir() + "/cube.stl", "cube").ok);
    auto sr = bambu_cli::save_project(s, path);
    INFO("save_project: " << sr.error_message);
    REQUIRE(sr.ok);
    return path;
}

void write_bytes(const std::string& path, const std::string& bytes) {
    boost::nowide::ofstream out(path, std::ios::out | std::ios::binary);
    out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    REQUIRE(out.good());
}

std::string file_bytes(const std::string& path) {
    boost::nowide::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

json manifest(std::initializer_list<json> steps) {
    json ops = json::array();
    for (const json& s : steps) ops.push_back(s);
    return json{{"version", 1}, {"operations", ops}};
}

// The --json error envelope: the last non-empty stderr line.
json parse_err(const std::string& err) {
    std::string s = err;
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
    const auto nl = s.find_last_of('\n');
    return json::parse(nl == std::string::npos ? s : s.substr(nl + 1));
}

std::vector<CG::Item> stored_items(const std::string& path) {
    bambu_cli::ProjectState s;
    REQUIRE(bambu_cli::load_project(path, s).ok);
    auto it = s.model.plates_custom_gcodes.find(0);
    if (it == s.model.plates_custom_gcodes.end()) return {};
    return it->second.gcodes;
}

json add_gcode(const json& extra) {
    json step = {{"op", "plate.add-gcode"}, {"plate", P1}};
    step.update(extra);
    return step;
}

} // namespace

TEST_CASE("project apply plate.add-gcode: 'gcode' verbatim, 'gcode_file' relative "
          "to the manifest", "[project_apply][e2e][custom_gcode]") {
    // A manifest directory with a non-ASCII name, holding the G-code file.
    const fs::path dir = fs::path(boost::nowide::widen(
        fresh_temp_path("_\xD0\xBC\xD0\xB0\xD0\xBD\xD0\xB8\xD1\x84\xD0\xB5\xD1\x81\xD1\x82")));
    fs::create_directories(dir);
    const std::string dir_u8 = boost::nowide::narrow(dir.wstring());
    write_bytes(dir_u8 + "/bed-drop.gcode", "G91\r\nG1 F600\r\nG1 Z100\r\nG90\r\n");
    const std::string mf = dir_u8 + "/m.json";
    boost::nowide::ofstream(mf) << manifest({
        add_gcode({{"layers", {13}}, {"gcode", "M117 a\\nb\nG4 S1"}}),
        add_gcode({{"z", {4.0}}, {"gcode_file", "bed-drop.gcode"}}),
    }).dump();

    const std::string in  = make_input("_acg_in.3mf");
    const std::string out = fresh_temp_path("_acg_out.3mf");
    auto r = spawn_cli({"--json", "project", "apply", in, "--manifest", mf, "--output", out});
    INFO("stderr: " << r.stderr_text);
    REQUIRE(r.exit_code == 0);
    const auto items = stored_items(out);
    REQUIRE(items.size() == 2);
    CHECK(items[0].type == CG::Custom);
    CHECK(items[0].extra == "M117 a\\nb\nG4 S1");
    CHECK(items[1].type == CG::Custom);
    CHECK(items[1].print_z == Approx(4.0).margin(1e-9));
    CHECK(items[1].extra == "G91\nG1 F600\nG1 Z100\nG90");

    // remove-gcode takes it away again.
    const std::string mf2 = fresh_temp_path("_acg_rm.json");
    boost::nowide::ofstream(mf2) << manifest({
        {{"op", "plate.remove-gcode"}, {"plate", P1}, {"all", true}},
    }).dump();
    auto r2 = spawn_cli({"--json", "project", "apply", out, "--manifest", mf2});
    INFO("stderr: " << r2.stderr_text);
    REQUIRE(r2.exit_code == 0);
    CHECK(stored_items(out).empty());
}

TEST_CASE("project apply plate.add-gcode: errors carry the step and op",
          "[project_apply][e2e][custom_gcode]") {
    const std::string in = make_input("_acg_err_in.3mf");
    const std::string before = file_bytes(in);
    struct Case { json step; int exit_code; std::string code; };
    const std::vector<Case> cases = {
        {add_gcode({{"layers", {13}}}), 1, "usage_error"},
        {add_gcode({{"layers", {13}}, {"gcode", "G1"}, {"gcode_file", "x"}}), 1, "usage_error"},
        {add_gcode({{"layers", {13}}, {"gcode", 1}}), 1, "usage_error"},
        {add_gcode({{"layers", {13}}, {"gcode", "; CHANGE_LAYER"}}), 1, "usage_error"},
        {add_gcode({{"layers", {13}}, {"gcode", "G91\nG1 Z1 F600\nG90"}}), 1, "usage_error"},
        {add_gcode({{"layers", {13}}, {"gcode_file", "no-such-file.gcode"}}), 2,
         "file_not_found"},
        {add_gcode({{"layers", {51}}, {"gcode", "G1"}}), 7, "invalid_state"},
    };
    int i = 0;
    for (const Case& c : cases) {
        INFO("step: " << c.step.dump());
        const std::string mf = fresh_temp_path("_acg_err_" + std::to_string(i++) + ".json");
        boost::nowide::ofstream(mf) << manifest({{{"op", "plate.add"}, {"name", "X"}},
                                                 c.step}).dump();
        auto r = spawn_cli({"--json", "project", "apply", in, "--manifest", mf});
        INFO("stderr: " << r.stderr_text);
        REQUIRE(r.exit_code == c.exit_code);
        json e = parse_err(r.stderr_text);
        CHECK(e.at("code") == c.code);
        CHECK(e.at("step") == 2);
        CHECK(e.at("op") == "plate.add-gcode");
    }
    REQUIRE(file_bytes(in) == before);
}

TEST_CASE("project apply: print_sequence by object after add-gcode exits 7 "
          "and names plate.add-gcode", "[project_apply][e2e][custom_gcode][recheck]") {
    const bool dry = GENERATE(false, true);
    INFO("dry-run: " << dry);
    const std::string in  = make_input(dry ? "_acg_seq_dry_in.3mf" : "_acg_seq_in.3mf");
    const std::string before = file_bytes(in);
    const std::string mf = fresh_temp_path("_acg_seq.json");
    boost::nowide::ofstream(mf) << manifest({
        {{"op", "plate.add"}, {"name", "X"}},
        add_gcode({{"layers", {13}}, {"gcode", "G4 S1"}}),
        {{"op", "config.set"}, {"key", "print_sequence"}, {"value", "by object"}},
    }).dump();
    std::vector<std::string> args = {"--json", "project", "apply", in, "--manifest", mf};
    if (dry) args.push_back("--dry-run");
    auto r = spawn_cli(args);
    INFO("stderr: " << r.stderr_text);
    REQUIRE(r.exit_code == 7);
    json e = parse_err(r.stderr_text);
    CHECK(e.at("code") == "invalid_state");
    CHECK(e.at("step") == 2);
    CHECK(e.at("op") == "plate.add-gcode");
    CHECK(e.at("message").get<std::string>().find("step 2 (op 'plate.add-gcode'): ") == 0);
    CHECK(e.at("message").get<std::string>().find(
              "custom G-code needs print_sequence 'by layer' (re-checked after the last "
              "step)") != std::string::npos);
    REQUIRE(file_bytes(in) == before);
}
