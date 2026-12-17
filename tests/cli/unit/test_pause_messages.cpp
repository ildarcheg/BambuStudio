// Characterization pins for the pause error messages (plan
// 2026-12-16-plate-custom-gcode-at-layer, step 1): the exact text and exit
// code of every message add_pauses, remove_pauses, check_pause_z,
// plate_grid_blocker, the manifest pause handlers and recheck_added_pauses
// produce. The custom G-code refactor shares this code; these pins prove it
// leaves the pause behaviour unchanged.
//
// The project is the committed reference (one plate "Plate 01 test",
// layer_height 0.2, first layer 0.2, machine_pause_gcode set) plus a 10 mm
// cube: grid top layer 50 at z 10.
#include <catch2/catch.hpp>
#include "unit_helpers.hpp"

#include "commands/project_apply_internal.hpp"
#include "exception_dispatch.hpp"
#include "exceptions.hpp"
#include "project_ops.hpp"
#include "project_state.hpp"

#include <libslic3r/CustomGCode.hpp>
#include <libslic3r/Model.hpp>

#include <nlohmann/json.hpp>

#include <cmath>
#include <functional>
#include <limits>
#include <string>
#include <vector>

using nlohmann::json;
using bambu_cli::ProjectState;
namespace CG = Slic3r::CustomGCode;

namespace {

const std::string P1 = "Plate 01 test";
const std::string PL = "plate 'Plate 01 test'";
const double NaN = std::numeric_limits<double>::quiet_NaN();

void make_project(ProjectState& s) {
    bambu_cli_unit::load_reference_into(s);
    REQUIRE(bambu_cli::add_object_to_plate(
        s, P1, bambu_cli_unit::fixture_stl("cube.stl"), "cube").ok);
}

void set_project(ProjectState& s, const std::string& key, const std::string& value) {
    s.project_config.set_deserialize_strict(key, value);
}

void put(ProjectState& s, CG::Type type, double z) {
    auto& info = s.model.plates_custom_gcodes[0];
    info.gcodes.push_back({z, type, 1, "", ""});
    std::stable_sort(info.gcodes.begin(), info.gcodes.end());
}

void nongrid(ProjectState& s) { s.model.objects.at(0)->config.set("layer_height", 0.1); }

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

std::function<void()> add(ProjectState& s, std::vector<int> layers,
                          std::vector<double> zs = {}, std::string plate = P1) {
    return [&s, layers, zs, plate] { bambu_cli::add_pauses(s, plate, layers, zs); };
}

std::function<void()> rm(ProjectState& s, std::vector<int> layers,
                         std::vector<double> zs = {}, bool all = false,
                         std::string plate = P1) {
    return [&s, layers, zs, all, plate] {
        bambu_cli::remove_pauses(s, plate, layers, zs, all);
    };
}

std::function<void()> check_z(ProjectState& s, int index, double z) {
    return [&s, index, z] { bambu_cli::check_pause_z(s, index, z); };
}

void run_step(ProjectState& s, int step_index, const json& step) {
    static const bambu_cli::HandlerRegistry reg;
    const auto before = s.added_pauses.size();
    reg.lookup(step.at("op").get<std::string>()).fn(s, step);
    for (auto i = before; i < s.added_pauses.size(); ++i)
        s.added_pauses[i].step_index = step_index;
}

std::function<void()> step(ProjectState& s, json st) {
    return [&s, st] { run_step(s, 1, st); };
}

} // namespace

TEST_CASE("pause messages: add_pauses usage (exit 1)", "[unit][pause][pin]") {
    ProjectState s;
    make_project(s);
    pin(add(s, {13}, {}, ""), 1, "--plate must be non-empty");
    pin(add(s, {}, {}), 1, "give at least one --layer or --z");
    pin(add(s, {1}), 1, "layer 1 is invalid: a pause fires before layer N, N >= 2");
    pin(add(s, {13, 13}), 1, "layer 13 requested twice");
    pin(add(s, {}, {NaN}), 1, "z must be a finite number > 0");
    pin(add(s, {}, {0.0}), 1, "z must be a finite number > 0");
    pin(add(s, {13}, {}, "Missing"), 6, "plate 'Missing' not found");
    pin(add(s, {}, {2.65}), 1,
        "z 2.65 is not a layer top of " + PL + "; nearest: 2.6 (layer 13), 2.8 (layer 14)");
    pin(add(s, {}, {0.3}), 1,
        "z 0.3 is not a layer top of " + PL + "; nearest: 0.4 (layer 2)");
    pin(add(s, {}, {0.2}), 1, "z 0.2 is the layer-1 top; a pause needs layer >= 2");
    pin(add(s, {13}, {2.6}), 1, "layer 13 and z 2.6 fall on the same layer");
    REQUIRE(s.model.plates_custom_gcodes.empty());
}

TEST_CASE("pause messages: add_pauses non-grid usage (exit 1)", "[unit][pause][pin]") {
    ProjectState s;
    make_project(s);
    nongrid(s);
    pin(add(s, {}, {0.15}), 1,
        "z 0.15 is at or below the layer-1 top (0.2); a pause needs layer >= 2");
    pin(add(s, {}, {3.0, 3.001}), 1, "z 3 and z 3.001 fall on the same layer");
}

TEST_CASE("pause messages: add_pauses state guards (exit 7)", "[unit][pause][pin]") {
    ProjectState s;
    make_project(s);
    SECTION("by object") {
        set_project(s, "print_sequence", "by object");
        pin(add(s, {13}), 7, PL + " prints by object; pauses need print_sequence 'by layer'");
    }
    SECTION("spiral") {
        set_project(s, "spiral_mode", "1");
        pin(add(s, {13}), 7, PL + " uses spiral vase mode; pauses are not supported there");
    }
    SECTION("pause gcode missing") {
        s.project_config.erase("machine_pause_gcode");
        pin(add(s, {13}), 7, "machine_pause_gcode missing from the project config");
    }
    SECTION("pause gcode empty") {
        set_project(s, "machine_pause_gcode", "");
        pin(add(s, {13}), 7, "machine_pause_gcode is empty; a pause would do nothing");
    }
    SECTION("no printable instance") {
        s.model.objects.at(0)->instances[0]->printable = false;
        pin(add(s, {13}), 7, PL + " has no printable instance");
    }
}

TEST_CASE("pause messages: add_pauses grid guard, top layer, conflicts",
          "[unit][pause][pin]") {
    ProjectState s;
    make_project(s);
    SECTION("grid guard") {
        set_project(s, "raft_layers", "2");
        pin(add(s, {13}), 7,
            "cannot map --layer to a height on " + PL + ": raft_layers > 0; use --z");
    }
    SECTION("grid top, by layer and by z") {
        pin(add(s, {51}), 7,
            "layer 51 (z 10.2) is above the top layer 50 (z 10) of " + PL +
            " (height 10 mm)");
        pin(add(s, {}, {10.2}), 7,
            "layer 51 (z 10.2) is above the top layer 50 (z 10) of " + PL +
            " (height 10 mm)");
    }
    SECTION("non-grid top") {
        set_project(s, "precise_z_height", "1");
        pin(add(s, {}, {10.11}), 7, "z 10.11 is above the top of " + PL + " (height 10 mm)");
    }
    SECTION("an existing pause (exit 5)") {
        put(s, CG::PausePrint, 2.6);
        pin(add(s, {13}), 5, PL + " already has a pause at z 2.6 (layer 13)");
        pin(add(s, {}, {2.6}), 5, PL + " already has a pause at z 2.6 (z 2.6)");
    }
    SECTION("another item type (exit 7)") {
        put(s, CG::ColorChange, 2.6);
        put(s, CG::Custom, 3.0);
        pin(add(s, {13}), 7,
            PL + " already has a color_change item at z 2.6 (layer 13); one item per layer");
        pin(add(s, {}, {3.0}), 7,
            PL + " already has a custom item at z 3 (z 3); one item per layer");
    }
}

TEST_CASE("pause messages: check_pause_z and plate_grid_blocker", "[unit][pause][pin]") {
    ProjectState s;
    make_project(s);
    pin(check_z(s, 1, 2.6), 6, "plate index 2 not found");
    pin([&] { bambu_cli::plate_grid_blocker(s, 1); }, 6, "plate index 2 not found");
    pin(check_z(s, 0, 2.65), 7,
        "pause at z 2.65 on " + PL + " is no longer on a layer top (layer >= 2)");
    pin(check_z(s, 0, 0.2), 7,
        "pause at z 0.2 on " + PL + " is no longer on a layer top (layer >= 2)");
    pin(check_z(s, 0, 10.2), 7,
        "layer 51 (z 10.2) is above the top layer 50 (z 10) of " + PL + " (height 10 mm)");
    SECTION("state guard") {
        set_project(s, "machine_pause_gcode", "");
        pin(check_z(s, 0, 2.6), 7, "machine_pause_gcode is empty; a pause would do nothing");
    }
    SECTION("non-grid") {
        nongrid(s);
        pin(check_z(s, 0, 0.15), 7,
            "pause at z 0.15 on " + PL + " is at or below the first layer top (0.2)");
        pin(check_z(s, 0, 10.2), 7, "z 10.2 is above the top of " + PL + " (height 10 mm)");
        CHECK(bambu_cli::plate_grid_blocker(s, 0) == "object 'cube' overrides layer_height");
    }
}

TEST_CASE("pause messages: remove_pauses", "[unit][pause][pin]") {
    ProjectState s;
    make_project(s);
    put(s, CG::PausePrint, 2.6);
    put(s, CG::ColorChange, 4.0);
    pin(rm(s, {13}, {}, false, ""), 1, "--plate must be non-empty");
    pin(rm(s, {13}, {}, true), 1, "--all is exclusive with --layer / --z");
    pin(rm(s, {}, {}, false), 1, "give --layer, --z or --all");
    pin(rm(s, {1}), 1, "layer 1 is invalid: N >= 2");
    pin(rm(s, {}, {NaN}), 1, "z must be a finite number > 0");
    pin(rm(s, {}, {}, true, "Missing"), 6, "plate 'Missing' not found");
    pin(rm(s, {20}), 6, "no pause at layer 20 on " + PL);
    pin(rm(s, {13}, {9.0}), 6, "no pause at z 9 on " + PL);
    pin(rm(s, {}, {4.0}), 6, "no pause at z 4 on " + PL);   // a color change
    nongrid(s);
    pin(rm(s, {13}), 7,
        "cannot map --layer to a height on " + PL +
        ": object 'cube' overrides layer_height; use --z");
    REQUIRE(s.model.plates_custom_gcodes.at(0).gcodes.size() == 2);
}

TEST_CASE("pause messages: manifest pause handlers (exit 1)", "[unit][pause][pin]") {
    ProjectState s;
    make_project(s);
    const std::string A = "plate.add-pause";
    const std::string R = "plate.remove-pause";
    pin(step(s, {{"op", A}, {"layers", {13}}}), 1,
        A + ": missing or non-string 'plate'");
    pin(step(s, {{"op", A}, {"plate", ""}, {"layers", {13}}}), 1,
        A + ": 'plate' must be non-empty");
    pin(step(s, {{"op", A}, {"plate", P1}}), 1, A + ": give 'layers', 'z' or both");
    pin(step(s, {{"op", A}, {"plate", P1}, {"layers", 13}}), 1,
        A + ": 'layers' must be a non-empty array of integers");
    pin(step(s, {{"op", A}, {"plate", P1}, {"layers", {13.5}}}), 1,
        A + ": 'layers' entry 13.5 is not an integer");
    pin(step(s, {{"op", A}, {"plate", P1}, {"layers", {1}}}), 1,
        A + ": 'layers' entry 1 is out of range (2..2147483647; the pause fires before "
            "layer N)");
    pin(step(s, {{"op", A}, {"plate", P1}, {"z", 2.6}}), 1,
        A + ": 'z' must be a non-empty array of numbers");
    pin(step(s, {{"op", A}, {"plate", P1}, {"z", {"2.6"}}}), 1,
        A + ": 'z' entry \"2.6\" is not a number");
    pin(step(s, {{"op", A}, {"plate", P1}, {"z", {NaN}}}), 1,
        A + ": 'z' entry null is not finite");
    pin(step(s, {{"op", A}, {"plate", P1}, {"layers", {13}}, {"all", true}}), 1,
        "unknown field: 'all'");
    pin(step(s, {{"op", R}, {"plate", P1}}), 1,
        R + ": give 'layers', 'z' or \"all\": true");
    pin(step(s, {{"op", R}, {"plate", P1}, {"all", 1}}), 1,
        R + ": 'all' must be a boolean");
    pin(step(s, {{"op", R}, {"plate", P1}, {"all", true}, {"z", {2.6}}}), 1,
        R + ": 'all' is exclusive with 'layers' / 'z'");
    pin(step(s, {{"op", R}, {"plate", P1}, {"layers", {1}}}), 1,
        R + ": 'layers' entry 1 is out of range (2..2147483647; the pause fires before "
            "layer N)");
    // Semantic errors pass through unchanged.
    pin(step(s, {{"op", A}, {"plate", P1}, {"z", {2.65}}}), 1,
        "z 2.65 is not a layer top of " + PL + "; nearest: 2.6 (layer 13), 2.8 (layer 14)");
    pin(step(s, {{"op", R}, {"plate", P1}, {"layers", {13}}}), 6,
        "no pause at layer 13 on " + PL);
    REQUIRE(s.model.plates_custom_gcodes.empty());
}

TEST_CASE("pause messages: recheck_added_pauses", "[unit][pause][pin]") {
    ProjectState s;
    make_project(s);
    auto recheck = [&] {
        try {
            bambu_cli::recheck_added_pauses(s);
            FAIL("no throw");
        } catch (const bambu_cli::AddedPauseRecheckError& e) {
            CHECK(e.step_index() == 1);
            CHECK(std::string(e.op()) == "plate.add-pause");
            CHECK(bambu_cli::exception_dispatch::dispatch(e).exit_code == 7);
            return std::string(e.what());
        }
        return std::string();
    };
    SECTION("left grid mode") {
        run_step(s, 1, {{"op", "plate.add-pause"}, {"plate", P1}, {"layers", {13}}});
        set_project(s, "raft_layers", "3");
        CHECK(recheck() ==
              "pause at z 2.6 on " + PL + ": layer mapping changed since the pause was "
              "added: raft_layers > 0; re-add it with --z (re-checked after the last step)");
    }
    SECTION("a z check fails") {
        run_step(s, 1, {{"op", "plate.add-pause"}, {"plate", P1}, {"layers", {13}}});
        set_project(s, "print_sequence", "by object");
        CHECK(recheck() ==
              PL + " prints by object; pauses need print_sequence 'by layer' "
              "(re-checked after the last step)");
    }
}
