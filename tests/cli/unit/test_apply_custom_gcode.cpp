// project apply: plate.add-gcode / plate.remove-gcode handlers, typed
// tracking and the re-check of added custom G-code (plan
// 2026-12-16-plate-custom-gcode-at-layer, sections 2 and 6). The project is
// the committed reference (one plate "Plate 01 test", layer_height 0.2,
// first layer 0.2) plus a 10 mm cube: grid top layer 50 at z 10.
#include <catch2/catch.hpp>
#include "unit_helpers.hpp"
#include "test_helpers.hpp"

#include "commands/project_apply_internal.hpp"
#include "exception_dispatch.hpp"
#include "exceptions.hpp"
#include "project_ops.hpp"
#include "project_state.hpp"

#include <libslic3r/CustomGCode.hpp>
#include <libslic3r/Model.hpp>

#include <boost/nowide/fstream.hpp>
#include <nlohmann/json.hpp>

#include <cmath>
#include <functional>
#include <string>
#include <vector>

using nlohmann::json;
using bambu_cli::AddedPauseRecheckError;
using bambu_cli::HandlerRegistry;
using bambu_cli::ManifestFieldError;
using bambu_cli::ProjectState;
namespace CG = Slic3r::CustomGCode;

namespace {

const std::string P1 = "Plate 01 test";
const std::string PL = "plate 'Plate 01 test'";
const std::string A  = "plate.add-gcode";
const std::string R  = "plate.remove-gcode";

double r6(double z) { return std::round(z * 1e6) / 1e6; }

void make_project(ProjectState& s) {
    bambu_cli_unit::load_reference_into(s);
    REQUIRE(bambu_cli::add_object_to_plate(
        s, P1, bambu_cli_unit::fixture_stl("cube.stl"), "cube").ok);
}

void run_step(ProjectState& s, int step_index, const json& step) {
    static const HandlerRegistry reg;
    const auto before = s.added_pauses.size();
    reg.lookup(step.at("op").get<std::string>()).fn(s, step);
    for (auto i = before; i < s.added_pauses.size(); ++i)
        s.added_pauses[i].step_index = step_index;
}

json add_gcode(const json& extra) {
    json step = {{"op", A}, {"plate", P1}};
    step.update(extra);
    return step;
}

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

std::function<void()> step(ProjectState& s, json st) {
    return [&s, st] { run_step(s, 1, st); };
}

const std::vector<CG::Item>& items_of(const ProjectState& s) {
    auto it = s.model.plates_custom_gcodes.find(0);
    REQUIRE(it != s.model.plates_custom_gcodes.end());
    return it->second.gcodes;
}

} // namespace

TEST_CASE("plate.add-gcode: shape errors (ManifestFieldError, exit 1)",
          "[project_apply][plate.add-gcode]") {
    ProjectState s;
    make_project(s);
    pin(step(s, {{"op", A}, {"layers", {13}}, {"gcode", "G1"}}), 1,
        A + ": missing or non-string 'plate'");
    pin(step(s, add_gcode({{"gcode", "G1"}})), 1, A + ": give 'layers', 'z' or both");
    pin(step(s, add_gcode({{"layers", {1}}, {"gcode", "G1"}})), 1,
        A + ": 'layers' entry 1 is out of range (2..2147483647; the custom G-code runs "
            "before layer N)");
    pin(step(s, add_gcode({{"layers", {13}}})), 1, A + ": give 'gcode' or 'gcode_file'");
    pin(step(s, add_gcode({{"layers", {13}}, {"gcode", "G1"}, {"gcode_file", "x"}})), 1,
        A + ": give 'gcode' or 'gcode_file', not both");
    pin(step(s, add_gcode({{"layers", {13}}, {"gcode", 5}})), 1,
        A + ": 'gcode' must be a string");
    pin(step(s, add_gcode({{"layers", {13}}, {"gcode", nullptr}})), 1,
        A + ": 'gcode' must be a string");
    pin(step(s, add_gcode({{"layers", {13}}, {"gcode_file", json::array()}})), 1,
        A + ": 'gcode_file' must be a string");
    pin(step(s, add_gcode({{"layers", {13}}, {"gcode", "G1"}, {"all", true}})), 1,
        "unknown field: 'all'");
    pin(step(s, {{"op", R}, {"plate", P1}}), 1, R + ": give 'layers', 'z' or \"all\": true");
    pin(step(s, {{"op", R}, {"plate", P1}, {"all", true}, {"layers", {13}}}), 1,
        R + ": 'all' is exclusive with 'layers' / 'z'");
    pin(step(s, {{"op", R}, {"plate", P1}, {"layers", {13}}, {"gcode", "G1"}}), 1,
        "unknown field: 'gcode'");
    REQUIRE(s.model.plates_custom_gcodes.empty());
    REQUIRE(s.added_pauses.empty());
}

TEST_CASE("plate.add-gcode: 'gcode' is taken verbatim", "[project_apply][plate.add-gcode]") {
    ProjectState s;
    make_project(s);
    // JSON "G91\\nM117 a\\tb" is the text G91\nM117 a\tb with literal
    // backslashes; JSON's own \n is a real newline.
    run_step(s, 1, add_gcode({{"layers", {13}}, {"gcode", "G91\\nM117 a\\tb\nG90\r\n"}}));
    REQUIRE(items_of(s).size() == 1);
    CHECK(items_of(s)[0].type == CG::Custom);
    CHECK(items_of(s)[0].extra == "G91\\nM117 a\\tb\nG90");
    // A trailing backslash is fine here: nothing is unescaped.
    run_step(s, 2, add_gcode({{"layers", {14}}, {"gcode", "M117 x\\"}}));
    CHECK(items_of(s)[1].extra == "M117 x\\");
    // Text errors come from resolve_custom_gcode.
    pin(step(s, add_gcode({{"layers", {20}}, {"gcode", ""}})), 1,
        "the custom G-code is empty");
}

TEST_CASE("plate.add-gcode: 'gcode_file'", "[project_apply][plate.add-gcode]") {
    ProjectState s;
    make_project(s);
    const std::string path = bambu_cli_test::fresh_temp_path("_apply_cg.gcode");
    boost::nowide::ofstream(path, std::ios::binary) << "G4 S1\r\nM117 \\n\r\n";
    run_step(s, 1, add_gcode({{"z", {2.6}}, {"gcode_file", path}}));
    CHECK(items_of(s)[0].extra == "G4 S1\nM117 \\n");
    const std::string missing = bambu_cli_test::fresh_temp_path("_apply_none.gcode");
    pin(step(s, add_gcode({{"layers", {20}}, {"gcode_file", missing}})), 2,
        "G-code file not found: " + missing);
}

TEST_CASE("plate.add-gcode: tracking carries the type; remove-gcode untracks",
          "[project_apply][plate.add-gcode]") {
    ProjectState s;
    make_project(s);
    run_step(s, 1, add_gcode({{"layers", {13, 20}}, {"gcode", "G4 S1"}}));
    run_step(s, 2, {{"op", "plate.add-pause"}, {"plate", P1}, {"layers", {30}}});
    REQUIRE(s.added_pauses.size() == 3);
    CHECK(s.added_pauses[0].type == CG::Custom);
    CHECK(s.added_pauses[0].step_index == 1);
    CHECK(s.added_pauses[0].z == r6(2.6));
    CHECK(s.added_pauses[1].type == CG::Custom);
    CHECK(s.added_pauses[2].type == CG::PausePrint);
    REQUIRE_NOTHROW(bambu_cli::recheck_added_pauses(s));

    // remove-pause --all untracks the pause only.
    run_step(s, 3, {{"op", "plate.remove-pause"}, {"plate", P1}, {"all", true}});
    REQUIRE(s.added_pauses.size() == 2);
    for (const auto& a : s.added_pauses) CHECK(a.type == CG::Custom);

    // Untracking matches the type, not only the height. A pause can't be
    // added on a custom item's layer, but a file can hold one there: put
    // one beside the tracked custom item at z 2.6, then remove it.
    s.model.plates_custom_gcodes[0].gcodes.push_back({r6(2.6), CG::PausePrint, 1, "", ""});
    run_step(s, 31, {{"op", "plate.remove-pause"}, {"plate", P1}, {"z", {2.6}}});
    REQUIRE(s.added_pauses.size() == 2);   // without the type match: 1
    CHECK(s.added_pauses[0].z == r6(2.6));
    CHECK(s.added_pauses[0].type == CG::Custom);
    REQUIRE(items_of(s).size() == 2);      // the custom items remain
    REQUIRE_NOTHROW(bambu_cli::recheck_added_pauses(s));

    run_step(s, 4, {{"op", R}, {"plate", P1}, {"layers", {13}}});
    REQUIRE(s.added_pauses.size() == 1);
    CHECK(s.added_pauses[0].z == r6(4.0));
    run_step(s, 5, {{"op", R}, {"plate", P1}, {"all", true}});
    CHECK(s.added_pauses.empty());
    CHECK(s.model.plates_custom_gcodes.empty());
    // No custom G-code left: --all is a no-op, a target is exit 6.
    REQUIRE_NOTHROW(run_step(s, 6, {{"op", R}, {"plate", P1}, {"all", true}}));
    pin(step(s, {{"op", R}, {"plate", P1}, {"z", {2.6}}}), 6,
        "no custom G-code at z 2.6 on " + PL);
}

TEST_CASE("recheck_added_pauses: custom G-code failures name plate.add-gcode",
          "[project_apply][recheck][plate.add-gcode]") {
    ProjectState s;
    make_project(s);
    auto recheck = [&](int step_index) {
        try {
            bambu_cli::recheck_added_pauses(s);
            FAIL("no throw");
        } catch (const AddedPauseRecheckError& e) {
            CHECK(e.step_index() == step_index);
            CHECK(std::string(e.op()) == A);
            CHECK(bambu_cli::exception_dispatch::dispatch(e).exit_code == 7);
            return std::string(e.what());
        }
        return std::string();
    };
    SECTION("print_sequence by object") {
        run_step(s, 1, {{"op", "plate.add-pause"}, {"plate", P1}, {"layers", {20}}});
        run_step(s, 2, add_gcode({{"layers", {13}}, {"gcode", "G4 S1"}}));
        run_step(s, 3, {{"op", "config.set"}, {"key", "print_sequence"},
                        {"value", "by object"}});
        // Entries are checked in step order: the pause at step 1 fails
        // first and names plate.add-pause.
        try {
            bambu_cli::recheck_added_pauses(s);
            FAIL("no throw");
        } catch (const AddedPauseRecheckError& e) {
            CHECK(e.step_index() == 1);
            CHECK(std::string(e.op()) == "plate.add-pause");
        }
        run_step(s, 4, {{"op", "plate.remove-pause"}, {"plate", P1}, {"all", true}});
        CHECK(recheck(2) ==
              PL + " prints by object; custom G-code needs print_sequence 'by layer' "
              "(re-checked after the last step)");
    }
    SECTION("left grid mode") {
        run_step(s, 1, add_gcode({{"layers", {13}}, {"gcode", "G4 S1"}}));
        run_step(s, 2, {{"op", "config.set"}, {"key", "raft_layers"}, {"value", "3"}});
        CHECK(recheck(1) ==
              "custom G-code at z 2.6 on " + PL + ": layer mapping changed since the "
              "custom G-code was added: raft_layers > 0; re-add it with --z (re-checked "
              "after the last step)");
    }
    SECTION("the object is removed") {
        run_step(s, 1, add_gcode({{"layers", {40}}, {"gcode", "G4 S1"}}));
        run_step(s, 2, {{"op", "object.remove"}, {"name", "cube"}});
        CHECK(recheck(1) == PL + " has no printable instance (re-checked after the last step)");
    }
    SECTION("machine_pause_gcode is not needed") {
        run_step(s, 1, add_gcode({{"layers", {13}}, {"gcode", "G4 S1"}}));
        s.project_config.erase("machine_pause_gcode");
        REQUIRE_NOTHROW(bambu_cli::recheck_added_pauses(s));
        REQUIRE(s.added_pauses.size() == 1);
    }
}
