// project apply: plate.add-pause / plate.remove-pause handlers, added-pause
// tracking and recheck_added_pauses (plan 2026-12-11-plate-pause-at-layer,
// sections 3 and 6). The project is the committed reference (one plate
// "Plate 01 test", layer_height 0.2, first layer 0.2, machine_pause_gcode
// set) plus in-tree STL fixtures.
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
#include <string>
#include <vector>

using nlohmann::json;
using bambu_cli::HandlerRegistry;
using bambu_cli::ProjectState;
using bambu_cli::ManifestFieldError;
using bambu_cli::AddedPauseRecheckError;
namespace CG = Slic3r::CustomGCode;

namespace {

const std::string P1 = "Plate 01 test";

double r6(double z) { return std::round(z * 1e6) / 1e6; }

void add_box(ProjectState& s, const std::string& plate, const std::string& name,
             double x, double height) {
    bambu_cli::ManualTransform tf;
    tf.has_translate = true;
    tf.tx = x; tf.ty = 100; tf.tz = height / 2.0;
    tf.has_scale = true;
    tf.sx = 1; tf.sy = 1; tf.sz = height / 10.0;
    REQUIRE(bambu_cli::add_object_to_plate(
        s, plate, bambu_cli_unit::fixture_stl("cube.stl"), name, -1, &tf).ok);
}

// Reference + a 5 mm box "short" and a 10 mm box "tall" on plate 1.
void make_two_heights(ProjectState& s) {
    bambu_cli_unit::load_reference_into(s);
    add_box(s, P1, "short", 80, 5.0);
    add_box(s, P1, "tall", 120, 10.0);
}

// Run <step> through the registry and stamp step_index on the entries it
// added, as run_apply does.
void run_step(ProjectState& s, int step_index, const json& step) {
    static const HandlerRegistry reg;
    const auto before = s.added_pauses.size();
    reg.lookup(step.at("op").get<std::string>()).fn(s, step);
    for (auto i = before; i < s.added_pauses.size(); ++i)
        s.added_pauses[i].step_index = step_index;
}

void add_pause_step(ProjectState& s, const json& extra) {
    json step = {{"op", "plate.add-pause"}, {"plate", P1}};
    step.update(extra);
    run_step(s, 1, step);
}

std::vector<double> pause_zs(const ProjectState& s, int key) {
    std::vector<double> out;
    auto it = s.model.plates_custom_gcodes.find(key);
    if (it == s.model.plates_custom_gcodes.end()) return out;
    for (const auto& i : it->second.gcodes)
        if (i.type == CG::PausePrint) out.push_back(i.print_z);
    return out;
}

} // namespace

// ---------------------------------------------------------------------------
// Shapes (ManifestFieldError, exit 1)
// ---------------------------------------------------------------------------

TEST_CASE("plate.add-pause: shape errors throw ManifestFieldError",
          "[project_apply][plate.add-pause]") {
    ProjectState s;
    make_two_heights(s);
    HandlerRegistry reg;
    const auto& fn = reg.lookup("plate.add-pause").fn;
    auto bad = [&](json step) {
        step["op"] = "plate.add-pause";
        INFO("step: " << step.dump());
        REQUIRE_THROWS_AS(fn(s, step), ManifestFieldError);
    };
    bad({{"layers", {13}}});                                  // missing plate
    bad({{"plate", ""}, {"layers", {13}}});                   // empty plate
    bad({{"plate", 1}, {"layers", {13}}});                    // non-string plate
    bad({{"plate", P1}});                                     // neither layers nor z
    bad({{"plate", P1}, {"layers", 13}});                     // layers not an array
    bad({{"plate", P1}, {"layers", json::array()}});          // empty layers
    bad({{"plate", P1}, {"layers", {13.0}}});                 // float layer
    bad({{"plate", P1}, {"layers", {13.5}}});
    bad({{"plate", P1}, {"layers", {true}}});                 // bool layer
    bad({{"plate", P1}, {"layers", {"13"}}});                 // string layer
    bad({{"plate", P1}, {"layers", {1}}});                    // below 2
    bad({{"plate", P1}, {"layers", {0}}});
    bad({{"plate", P1}, {"layers", {-5}}});
    bad({{"plate", P1}, {"layers", {3000000000LL}}});         // above INT_MAX
    bad({{"plate", P1}, {"layers", {3000000000ULL}}});
    bad({{"plate", P1}, {"layers", {18446744073709551615ULL}}});
    bad({{"plate", P1}, {"z", 2.6}});                         // z not an array
    bad({{"plate", P1}, {"z", json::array()}});
    bad({{"plate", P1}, {"z", {"2.6"}}});                     // non-number z
    bad({{"plate", P1}, {"z", {true}}});
    bad({{"plate", P1}, {"z", {nullptr}}});
    bad({{"plate", P1}, {"layers", {13}}, {"all", true}});    // all is remove-only
    bad({{"plate", P1}, {"layers", {13}}, {"layer", 13}});    // unknown field
    REQUIRE(pause_zs(s, 0).empty());
    REQUIRE(s.added_pauses.empty());
}

TEST_CASE("plate.add-pause: ManifestFieldError dispatches to exit 1",
          "[project_apply][plate.add-pause]") {
    ProjectState s;
    make_two_heights(s);
    HandlerRegistry reg;
    try {
        reg.lookup("plate.add-pause").fn(
            s, {{"op", "plate.add-pause"}, {"plate", P1}, {"layers", {1}}});
        FAIL("no throw");
    } catch (const std::exception& e) {
        REQUIRE(bambu_cli::exception_dispatch::dispatch(e).exit_code == 1);
    }
}

TEST_CASE("plate.remove-pause: shape errors throw ManifestFieldError",
          "[project_apply][plate.remove-pause]") {
    ProjectState s;
    make_two_heights(s);
    add_pause_step(s, {{"layers", {13}}});
    HandlerRegistry reg;
    const auto& fn = reg.lookup("plate.remove-pause").fn;
    auto bad = [&](json step) {
        step["op"] = "plate.remove-pause";
        INFO("step: " << step.dump());
        REQUIRE_THROWS_AS(fn(s, step), ManifestFieldError);
    };
    bad({{"all", true}});                                     // missing plate
    bad({{"plate", ""}, {"all", true}});                      // empty plate
    bad({{"plate", P1}});                                     // no target
    bad({{"plate", P1}, {"all", false}});                     // no target
    bad({{"plate", P1}, {"all", 1}});                         // non-bool all
    bad({{"plate", P1}, {"all", "true"}});
    bad({{"plate", P1}, {"all", true}, {"layers", {13}}});    // all + layers
    bad({{"plate", P1}, {"all", true}, {"z", {2.6}}});        // all + z
    bad({{"plate", P1}, {"layers", {2.5}}});
    bad({{"plate", P1}, {"layers", {1}}});
    bad({{"plate", P1}, {"z", {"x"}}});
    bad({{"plate", P1}, {"layers", {13}}, {"bogus", 1}});
    REQUIRE(pause_zs(s, 0) == std::vector<double>{r6(2.6)});
}

// ---------------------------------------------------------------------------
// Semantics and tracking
// ---------------------------------------------------------------------------

TEST_CASE("plate.add-pause: union of layers and z, one tracked entry each",
          "[project_apply][plate.add-pause]") {
    ProjectState s;
    make_two_heights(s);
    run_step(s, 4, {{"op", "plate.add-pause"}, {"plate", P1},
                    {"layers", {20, 13}}, {"z", {3}}});
    REQUIRE(pause_zs(s, 0) == std::vector<double>{r6(2.6), r6(3.0), r6(4.0)});
    REQUIRE(s.added_pauses.size() == 3);
    for (const auto& a : s.added_pauses) {
        CHECK(a.plate == s.plate_data[0]);
        CHECK(a.step_index == 4);
    }
    CHECK(s.added_pauses[0].z == r6(2.6));
    CHECK(s.added_pauses[1].z == r6(3.0));
    CHECK(s.added_pauses[2].z == r6(4.0));
    REQUIRE_NOTHROW(bambu_cli::recheck_added_pauses(s));
}

TEST_CASE("plate.add-pause: semantic errors come from add_pauses unchanged",
          "[project_apply][plate.add-pause]") {
    ProjectState s;
    make_two_heights(s);
    HandlerRegistry reg;
    const auto& fn = reg.lookup("plate.add-pause").fn;
    // Unknown plate -> out_of_range (exit 6).
    REQUIRE_THROWS_AS(fn(s, {{"op", "plate.add-pause"}, {"plate", "nope"},
                             {"layers", {13}}}),
                      std::out_of_range);
    // Above the top layer (tall box: 10 mm, top layer 50) -> exit 7.
    REQUIRE_THROWS_AS(fn(s, {{"op", "plate.add-pause"}, {"plate", P1},
                             {"layers", {60}}}),
                      bambu_cli::InvalidStateError);
    // Off-grid z -> invalid_argument (exit 1), not a ManifestFieldError.
    try {
        fn(s, {{"op", "plate.add-pause"}, {"plate", P1}, {"z", {2.65}}});
        FAIL("no throw");
    } catch (const ManifestFieldError&) {
        FAIL("off-grid z must come from add_pauses");
    } catch (const std::invalid_argument&) {
    }
    // Repeat -> DuplicateNameError (exit 5).
    fn(s, {{"op", "plate.add-pause"}, {"plate", P1}, {"layers", {13}}});
    REQUIRE_THROWS_AS(fn(s, {{"op", "plate.add-pause"}, {"plate", P1},
                             {"layers", {13}}}),
                      bambu_cli::DuplicateNameError);
    REQUIRE(s.added_pauses.size() == 1);
}

TEST_CASE("plate.remove-pause: layers, z and all; tracking follows",
          "[project_apply][plate.remove-pause]") {
    ProjectState s;
    make_two_heights(s);
    run_step(s, 1, {{"op", "plate.add-pause"}, {"plate", P1},
                    {"layers", {10, 13, 20, 30}}});
    REQUIRE(s.added_pauses.size() == 4);

    run_step(s, 2, {{"op", "plate.remove-pause"}, {"plate", P1},
                    {"layers", {13}}, {"z", {4.0}}});
    REQUIRE(pause_zs(s, 0) == std::vector<double>{r6(2.0), r6(6.0)});
    REQUIRE(s.added_pauses.size() == 2);

    // A target that matches nothing -> out_of_range (exit 6).
    HandlerRegistry reg;
    REQUIRE_THROWS_AS(reg.lookup("plate.remove-pause").fn(
                          s, {{"op", "plate.remove-pause"}, {"plate", P1},
                              {"layers", {13}}}),
                      std::out_of_range);

    run_step(s, 3, {{"op", "plate.remove-pause"}, {"plate", P1}, {"all", true}});
    REQUIRE(pause_zs(s, 0).empty());
    REQUIRE(s.added_pauses.empty());
    // all on a plate with no pauses: no-op.
    REQUIRE_NOTHROW(run_step(s, 4, {{"op", "plate.remove-pause"}, {"plate", P1},
                                    {"all", true}}));
}

// ---------------------------------------------------------------------------
// recheck_added_pauses
// ---------------------------------------------------------------------------

TEST_CASE("recheck_added_pauses: removing the tall object fails the add step",
          "[project_apply][recheck]") {
    ProjectState s;
    make_two_heights(s);
    run_step(s, 1, {{"op", "plate.add"}, {"name", "P2"}});
    run_step(s, 2, {{"op", "plate.add-pause"}, {"plate", P1}, {"layers", {40}}});
    REQUIRE(pause_zs(s, 0) == std::vector<double>{r6(8.0)});
    REQUIRE_NOTHROW(bambu_cli::recheck_added_pauses(s));

    run_step(s, 3, {{"op", "object.remove"}, {"name", "tall"}});
    try {
        bambu_cli::recheck_added_pauses(s);
        FAIL("no throw");
    } catch (const AddedPauseRecheckError& e) {
        CHECK(e.step_index() == 2);
        CHECK(std::string(e.op()) == "plate.add-pause");
        const auto d = bambu_cli::exception_dispatch::dispatch(e);
        CHECK(d.exit_code == 7);
        CHECK(d.code == "invalid_state");
    }
}

TEST_CASE("recheck_added_pauses: print_sequence by object fails the add step",
          "[project_apply][recheck]") {
    ProjectState s;
    make_two_heights(s);
    run_step(s, 1, {{"op", "plate.add-pause"}, {"plate", P1}, {"layers", {13}}});
    run_step(s, 2, {{"op", "config.set"}, {"key", "print_sequence"},
                    {"value", "by object"}});
    try {
        bambu_cli::recheck_added_pauses(s);
        FAIL("no throw");
    } catch (const AddedPauseRecheckError& e) {
        CHECK(e.step_index() == 1);
        CHECK_THAT(std::string(e.what()), Catch::Contains("by object"));
    }
}

TEST_CASE("recheck_added_pauses: reports the earliest failing add step",
          "[project_apply][recheck]") {
    ProjectState s;
    make_two_heights(s);
    run_step(s, 1, {{"op", "plate.add-pause"}, {"plate", P1}, {"layers", {13}}});
    run_step(s, 2, {{"op", "plate.add-pause"}, {"plate", P1}, {"layers", {40}}});
    run_step(s, 3, {{"op", "config.set"}, {"key", "print_sequence"},
                    {"value", "by object"}});
    try {
        bambu_cli::recheck_added_pauses(s);
        FAIL("no throw");
    } catch (const AddedPauseRecheckError& e) {
        CHECK(e.step_index() == 1);
    }
}

TEST_CASE("recheck_added_pauses: a pause removed by a later step is dropped",
          "[project_apply][recheck]") {
    ProjectState s;
    make_two_heights(s);
    run_step(s, 1, {{"op", "plate.add-pause"}, {"plate", P1}, {"layers", {40}}});
    run_step(s, 2, {{"op", "plate.remove-pause"}, {"plate", P1}, {"z", {8.0}}});
    run_step(s, 3, {{"op", "object.remove"}, {"name", "tall"}});
    REQUIRE_NOTHROW(bambu_cli::recheck_added_pauses(s));
    REQUIRE(s.added_pauses.empty());

    SECTION("entry left behind (e.g. map edited directly) is dropped too") {
        s.added_pauses.push_back({s.plate_data[0], r6(8.0), 1});
        REQUIRE_NOTHROW(bambu_cli::recheck_added_pauses(s));
        REQUIRE(s.added_pauses.empty());
    }
}

TEST_CASE("recheck_added_pauses: re-added pause is attributed to its own step",
          "[project_apply][recheck]") {
    ProjectState s;
    make_two_heights(s);
    run_step(s, 1, {{"op", "plate.add-pause"}, {"plate", P1}, {"layers", {40}}});
    run_step(s, 2, {{"op", "plate.remove-pause"}, {"plate", P1}, {"layers", {40}}});
    run_step(s, 3, {{"op", "plate.add-pause"}, {"plate", P1}, {"layers", {40}}});
    run_step(s, 4, {{"op", "object.remove"}, {"name", "tall"}});
    try {
        bambu_cli::recheck_added_pauses(s);
        FAIL("no throw");
    } catch (const AddedPauseRecheckError& e) {
        CHECK(e.step_index() == 3);
    }
}

TEST_CASE("recheck_added_pauses: removed plate, and remove then add plate",
          "[project_apply][recheck]") {
    ProjectState s;
    bambu_cli_unit::load_reference_into(s);
    add_box(s, P1, "keep", 100, 10.0);
    run_step(s, 1, {{"op", "plate.add"}, {"name", "P2"}});
    add_box(s, "P2", "gone", 100, 10.0);
    run_step(s, 2, {{"op", "plate.add-pause"}, {"plate", "P2"}, {"layers", {13}}});
    REQUIRE(s.added_pauses.size() == 1);
    Slic3r::PlateData* const p2 = s.plate_data[1];
    REQUIRE(s.added_pauses[0].plate == p2);

    // Removing the object would fail the re-check (no printable instance) ...
    run_step(s, 3, {{"op", "object.remove"}, {"name", "gone"}});
    REQUIRE_THROWS_AS(bambu_cli::recheck_added_pauses(s), AddedPauseRecheckError);

    // ... but removing the plate drops the entry before the plate is freed.
    run_step(s, 4, {{"op", "plate.remove"}, {"name", "P2"}});
    REQUIRE(s.added_pauses.empty());
    REQUIRE_NOTHROW(bambu_cli::recheck_added_pauses(s));

    SECTION("a plate added afterwards (address may be reused) is not confused") {
        run_step(s, 5, {{"op", "plate.add"}, {"name", "P3"}});
        INFO("address reused: " << (s.plate_data[1] == p2));
        REQUIRE(s.added_pauses.empty());
        REQUIRE_NOTHROW(bambu_cli::recheck_added_pauses(s));
    }
}

TEST_CASE("recheck_added_pauses: an entry whose plate is gone is dropped",
          "[project_apply][recheck]") {
    ProjectState s;
    make_two_heights(s);
    // A pointer that is not in plate_data (stands for a plate removed
    // behind remove_plate's back).
    Slic3r::PlateData stranger;
    s.added_pauses.push_back({&stranger, r6(2.6), 1});
    s.added_pauses.push_back({nullptr, r6(2.6), 1});
    REQUIRE_NOTHROW(bambu_cli::recheck_added_pauses(s));
    REQUIRE(s.added_pauses.empty());
}

TEST_CASE("recheck_added_pauses: tracks the plate across re-indexing",
          "[project_apply][recheck]") {
    ProjectState s;
    bambu_cli_unit::load_reference_into(s);
    run_step(s, 1, {{"op", "plate.add"}, {"name", "P2"}});
    run_step(s, 2, {{"op", "plate.add"}, {"name", "P3"}});
    add_box(s, "P3", "short", 100, 5.0);
    add_box(s, "P3", "tall", 140, 10.0);
    run_step(s, 3, {{"op", "plate.add-pause"}, {"plate", "P3"}, {"layers", {40}}});
    run_step(s, 4, {{"op", "plate.remove"}, {"name", "P2"}});
    // P3 is now index 1 and its pause followed it.
    REQUIRE(pause_zs(s, 1) == std::vector<double>{r6(8.0)});
    REQUIRE_NOTHROW(bambu_cli::recheck_added_pauses(s));
    run_step(s, 5, {{"op", "object.remove"}, {"name", "tall"}});
    try {
        bambu_cli::recheck_added_pauses(s);
        FAIL("no throw");
    } catch (const AddedPauseRecheckError& e) {
        CHECK(e.step_index() == 3);
    }
}

TEST_CASE("recheck_added_pauses: pre-existing pauses are not re-checked",
          "[project_apply][recheck]") {
    ProjectState s;
    make_two_heights(s);
    // A GUI-style pause far above the top.
    s.model.plates_custom_gcodes[0].gcodes.push_back({50.0, CG::PausePrint, 1, "", ""});
    run_step(s, 1, {{"op", "plate.add-pause"}, {"plate", P1}, {"layers", {13}}});
    REQUIRE(s.added_pauses.size() == 1);
    REQUIRE_NOTHROW(bambu_cli::recheck_added_pauses(s));
}

TEST_CASE("recheck_added_pauses: a plate that left grid mode fails a grid add",
          "[project_apply][recheck]") {
    ProjectState s;
    make_two_heights(s);

    SECTION("--layer add, then raft_layers") {
        run_step(s, 1, {{"op", "plate.add-pause"}, {"plate", P1}, {"layers", {13}}});
        REQUIRE(s.added_pauses.at(0).added_in_grid);
        run_step(s, 2, {{"op", "config.set"}, {"key", "raft_layers"}, {"value", "3"}});
        try {
            bambu_cli::recheck_added_pauses(s);
            FAIL("no throw");
        } catch (const AddedPauseRecheckError& e) {
            CHECK(e.step_index() == 1);
            CHECK_THAT(std::string(e.what()),
                       Catch::Contains("layer mapping changed since the pause was added: "
                                       "raft_layers > 0; re-add it with --z"));
            CHECK(bambu_cli::exception_dispatch::dispatch(e).exit_code == 7);
        }
    }
    SECTION("--z add in grid mode, then an object layer_height override") {
        run_step(s, 1, {{"op", "plate.add-pause"}, {"plate", P1}, {"z", {2.6}}});
        REQUIRE(s.added_pauses.at(0).added_in_grid);
        run_step(s, 2, {{"op", "config.set"}, {"object", "tall"},
                        {"key", "layer_height"}, {"value", "0.1"}});
        try {
            bambu_cli::recheck_added_pauses(s);
            FAIL("no throw");
        } catch (const AddedPauseRecheckError& e) {
            CHECK(e.step_index() == 1);
            CHECK_THAT(std::string(e.what()),
                       Catch::Contains("object 'tall' overrides layer_height"));
        }
    }
    SECTION("--z add in non-grid mode is not grid-checked") {
        run_step(s, 1, {{"op", "config.set"}, {"object", "tall"},
                        {"key", "layer_height"}, {"value", "0.1"}});
        run_step(s, 2, {{"op", "plate.add-pause"}, {"plate", P1}, {"z", {3.05}}});
        REQUIRE_FALSE(s.added_pauses.at(0).added_in_grid);
        run_step(s, 3, {{"op", "config.set"}, {"key", "raft_layers"}, {"value", "3"}});
        REQUIRE_NOTHROW(bambu_cli::recheck_added_pauses(s));
    }
    SECTION("back in grid mode by the end: no failure") {
        run_step(s, 1, {{"op", "plate.add-pause"}, {"plate", P1}, {"layers", {13}}});
        run_step(s, 2, {{"op", "config.set"}, {"key", "raft_layers"}, {"value", "3"}});
        run_step(s, 3, {{"op", "config.set"}, {"key", "raft_layers"}, {"value", "0"}});
        REQUIRE_NOTHROW(bambu_cli::recheck_added_pauses(s));
    }
}
