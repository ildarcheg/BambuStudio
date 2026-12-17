// Per-plate pauses in project_ops (plan 2026-12-11-plate-pause-at-layer,
// sections 3-6): add_pauses / remove_pauses / list_pauses / check_pause_z /
// project_pause_count. The project is the committed reference (one plate,
// layer_height 0.2, initial_layer_print_height 0.2, four filaments,
// machine_pause_gcode "M400 U1") plus in-tree STL fixtures; existing items
// are injected straight into Model::plates_custom_gcodes.
#include <catch2/catch.hpp>
#include "unit_helpers.hpp"
#include "project_ops.hpp"
#include "exceptions.hpp"

#include <libslic3r/CustomGCode.hpp>
#include <libslic3r/Model.hpp>
#include <libslic3r/PrintConfig.hpp>

#include <cmath>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

using bambu_cli::ProjectState;
using bambu_cli::PausePoint;
namespace CG = Slic3r::CustomGCode;

namespace {

const std::string P1 = "Plate 01 test";

double r6(double z) { return std::round(z * 1e6) / 1e6; }

// Reference project with one auto-placed 10 mm cube on plate 1 (H = 10,
// grid top layer 50 at z 10.0).
void make_project(ProjectState& s) {
    bambu_cli_unit::load_reference_into(s);
    REQUIRE(bambu_cli::add_object_to_plate(
        s, P1, bambu_cli_unit::fixture_stl("cube.stl"), "cube").ok);
}

// Reference project with one box of <height> mm on plate 1.
void make_project_with_box(ProjectState& s, double height) {
    bambu_cli_unit::load_reference_into(s);
    bambu_cli::ManualTransform tf;
    tf.has_translate = true;
    tf.tx = 100; tf.ty = 100; tf.tz = height / 2.0;
    tf.has_scale = true;
    tf.sx = 1; tf.sy = 1; tf.sz = height / 10.0;
    REQUIRE(bambu_cli::add_object_to_plate(
        s, P1, bambu_cli_unit::fixture_stl("cube.stl"), "box", -1, &tf).ok);
}

void set_project(ProjectState& s, const std::string& key, const std::string& value) {
    s.project_config.set_deserialize_strict(key, value);
}

void put(ProjectState& s, int key, CG::Type type, double z) {
    auto& info = s.model.plates_custom_gcodes[key];
    info.gcodes.push_back({z, type, 1, "", ""});
    std::stable_sort(info.gcodes.begin(), info.gcodes.end());
}

const std::vector<CG::Item>& items_of(const ProjectState& s, int key) {
    auto it = s.model.plates_custom_gcodes.find(key);
    REQUIRE(it != s.model.plates_custom_gcodes.end());
    return it->second.gcodes;
}

std::vector<double> zs_of(const ProjectState& s, int key) {
    std::vector<double> out;
    for (const auto& i : items_of(s, key)) out.push_back(i.print_z);
    return out;
}

Slic3r::ModelObject& obj0(ProjectState& s) { return *s.model.objects.at(0); }

std::vector<PausePoint> add(ProjectState& s, std::vector<int> layers,
                            std::vector<double> zs = {}) {
    return bambu_cli::add_pauses(s, P1, layers, zs);
}

const double NaN = std::numeric_limits<double>::quiet_NaN();
const double Inf = std::numeric_limits<double>::infinity();

} // namespace

// ---------------------------------------------------------------------------
// Z mapping
// ---------------------------------------------------------------------------

TEST_CASE("add_pauses: --layer N stored at first + (N-1)*h",
          "[unit][pause]") {
    ProjectState s;
    make_project(s);
    auto added = add(s, {13});
    REQUIRE(added.size() == 1);
    REQUIRE(added[0].layer == 13);
    REQUIRE(added[0].z == r6(2.6));
    const auto& it = items_of(s, 0);
    REQUIRE(it.size() == 1);
    REQUIRE(it[0].print_z == r6(2.6));
    REQUIRE(it[0].type == CG::PausePrint);
    REQUIRE(it[0].extruder == 1);
    REQUIRE(it[0].color.empty());
    REQUIRE(it[0].extra.empty());
}

TEST_CASE("add_pauses: initial_layer_print_height <= 0 falls back to h",
          "[unit][pause]") {
    ProjectState s;
    make_project(s);
    set_project(s, "layer_height", "0.3");
    set_project(s, "initial_layer_print_height", "0");
    auto added = add(s, {3});
    REQUIRE(added[0].z == r6(0.9));   // first = h = 0.3 -> 0.3 + 2*0.3
}

TEST_CASE("add_pauses: a distinct first layer shifts the grid",
          "[unit][pause]") {
    ProjectState s;
    make_project(s);
    set_project(s, "initial_layer_print_height", "0.25");
    auto added = add(s, {2});
    REQUIRE(added[0].z == r6(0.45));
}

TEST_CASE("add_pauses: stored z is rounded to 1e-6", "[unit][pause]") {
    ProjectState s;
    make_project(s);
    set_project(s, "layer_height", "0.12");
    // 0.2 + 3 * 0.12 is 0.5599999999999999 in floating point.
    auto added = add(s, {4});
    REQUIRE(added[0].z == 0.56);
    REQUIRE(items_of(s, 0)[0].print_z == 0.56);

    SECTION("grid --z within 1e-4 of Z(N) is stored as canonical Z(N)") {
        auto a2 = add(s, {}, {0.20 + 9 * 0.12 + 0.00004});
        REQUIRE(a2[0].layer == 10);
        REQUIRE(a2[0].z == r6(1.28));
    }
}

TEST_CASE("add_pauses: non-grid --z is stored as given (1e-6 rounding)",
          "[unit][pause]") {
    ProjectState s;
    make_project(s);
    obj0(s).config.set("layer_height", 0.1);   // grid guard -> non-grid mode
    auto added = add(s, {}, {3.1234567});
    REQUIRE(added[0].layer == 0);
    REQUIRE(added[0].z == r6(3.1234567));
    REQUIRE(items_of(s, 0)[0].print_z == 3.123457);
}

// ---------------------------------------------------------------------------
// Validation, in check order
// ---------------------------------------------------------------------------

TEST_CASE("add_pauses: usage errors (exit 1)", "[unit][pause]") {
    ProjectState s;
    make_project(s);
    using bambu_cli::add_pauses;
    REQUIRE_THROWS_AS(add_pauses(s, "", {13}, {}), std::invalid_argument);
    REQUIRE_THROWS_AS(add_pauses(s, P1, {}, {}), std::invalid_argument);
    REQUIRE_THROWS_AS(add(s, {1}), std::invalid_argument);
    REQUIRE_THROWS_AS(add(s, {0}), std::invalid_argument);
    REQUIRE_THROWS_AS(add(s, {-3}), std::invalid_argument);
    REQUIRE_THROWS_AS(add(s, {13, 13}), std::invalid_argument);
    REQUIRE_THROWS_AS(add(s, {}, {NaN}), std::invalid_argument);
    REQUIRE_THROWS_AS(add(s, {}, {Inf}), std::invalid_argument);
    REQUIRE_THROWS_AS(add(s, {}, {-Inf}), std::invalid_argument);
    REQUIRE_THROWS_AS(add(s, {}, {0.0}), std::invalid_argument);
    REQUIRE_THROWS_AS(add(s, {}, {-2.6}), std::invalid_argument);
    // Off-grid z (grid mode), with the nearest layer tops in the message.
    REQUIRE_THROWS_WITH(add(s, {}, {2.65}),
                        Catch::Contains("not a layer top") &&
                        Catch::Contains("2.6 (layer 13)") &&
                        Catch::Contains("2.8 (layer 14)"));
    // z equal to the layer-1 top.
    REQUIRE_THROWS_AS(add(s, {}, {0.2}), std::invalid_argument);
    // Repeat: --layer 13 and --z 2.6 are the same layer.
    REQUIRE_THROWS_AS(add(s, {13}, {2.6}), std::invalid_argument);
    REQUIRE_THROWS_AS(add(s, {}, {2.6, 2.60005}), std::invalid_argument);
    REQUIRE(s.model.plates_custom_gcodes.empty());
}

TEST_CASE("add_pauses: non-grid usage (layer-1 top, repeat window)",
          "[unit][pause]") {
    ProjectState s;
    make_project(s);
    obj0(s).config.set("layer_height", 0.1);
    REQUIRE_THROWS_AS(add(s, {}, {0.2}), std::invalid_argument);
    REQUIRE_THROWS_AS(add(s, {}, {3.0, 3.001}), std::invalid_argument);
    // Just outside the 0.0011 window: two distinct pauses.
    REQUIRE(add(s, {}, {3.0, 3.0012}).size() == 2);
}

TEST_CASE("add_pauses: usage beats plate lookup", "[unit][pause]") {
    ProjectState s;
    make_project(s);
    using bambu_cli::add_pauses;
    REQUIRE_THROWS_AS(add_pauses(s, "Missing", {1}, {}), std::invalid_argument);
    REQUIRE_THROWS_AS(add_pauses(s, "Missing", {}, {NaN}), std::invalid_argument);
    REQUIRE_THROWS_AS(add_pauses(s, "Missing", {}, {}), std::invalid_argument);
    REQUIRE_THROWS_AS(add_pauses(s, "Missing", {5, 5}, {}), std::invalid_argument);
    REQUIRE_THROWS_AS(add_pauses(s, "Missing", {13}, {}), std::out_of_range);
}

TEST_CASE("add_pauses: grid-dependent usage beats the state guards",
          "[unit][pause]") {
    ProjectState s;
    make_project(s);
    set_project(s, "print_sequence", "by object");
    REQUIRE_THROWS_AS(add(s, {}, {2.65}), std::invalid_argument);   // off-grid
    REQUIRE_THROWS_AS(add(s, {13}, {2.6}), std::invalid_argument);  // repeat
    REQUIRE_THROWS_AS(add(s, {13}), bambu_cli::InvalidStateError);
}

TEST_CASE("add_pauses: state guards (exit 7)", "[unit][pause]") {
    ProjectState s;
    make_project(s);
    SECTION("project print_sequence by object") {
        set_project(s, "print_sequence", "by object");
        REQUIRE_THROWS_WITH(add(s, {13}), Catch::Contains("by object"));
    }
    SECTION("project spiral_mode") {
        set_project(s, "spiral_mode", "1");
        REQUIRE_THROWS_AS(add(s, {13}), bambu_cli::InvalidStateError);
    }
    SECTION("machine_pause_gcode missing") {
        s.project_config.erase("machine_pause_gcode");
        REQUIRE_THROWS_AS(add(s, {13}), bambu_cli::InvalidStateError);
    }
    SECTION("machine_pause_gcode empty") {
        set_project(s, "machine_pause_gcode", "");
        REQUIRE_THROWS_AS(add(s, {13}), bambu_cli::InvalidStateError);
    }
    SECTION("no printable instance") {
        obj0(s).instances[0]->printable = false;
        REQUIRE_THROWS_WITH(add(s, {13}), Catch::Contains("no printable instance"));
    }
    SECTION("sequence guard beats the grid guard") {
        set_project(s, "print_sequence", "by object");
        set_project(s, "raft_layers", "2");
        REQUIRE_THROWS_WITH(add(s, {13}), Catch::Contains("by object"));
    }
    REQUIRE(s.model.plates_custom_gcodes.empty());
}

TEST_CASE("add_pauses: empty plate -> no printable instance", "[unit][pause]") {
    ProjectState s;
    bambu_cli_unit::load_reference_into(s);
    REQUIRE_THROWS_AS(add(s, {2}), bambu_cli::InvalidStateError);
}

TEST_CASE("add_pauses: plate print_sequence / spiral_mode override the project",
          "[unit][pause]") {
    ProjectState s;
    make_project(s);
    Slic3r::DynamicPrintConfig& pc = s.plate_data[0]->config;
    SECTION("plate by object over project by layer -> refused") {
        pc.set_deserialize_strict("print_sequence", "by object");
        REQUIRE_THROWS_AS(add(s, {13}), bambu_cli::InvalidStateError);
    }
    SECTION("plate by layer over project by object -> allowed") {
        set_project(s, "print_sequence", "by object");
        pc.set_deserialize_strict("print_sequence", "by layer");
        REQUIRE(add(s, {13}).size() == 1);
    }
    SECTION("plate ByDefault -> project by object applies") {
        set_project(s, "print_sequence", "by object");
        pc.set_key_value("print_sequence",
            new Slic3r::ConfigOptionEnum<Slic3r::PrintSequence>(Slic3r::PrintSequence::ByDefault));
        REQUIRE_THROWS_AS(add(s, {13}), bambu_cli::InvalidStateError);
    }
    SECTION("plate spiral on over project off -> refused") {
        pc.set_deserialize_strict("spiral_mode", "1");
        REQUIRE_THROWS_AS(add(s, {13}), bambu_cli::InvalidStateError);
    }
    SECTION("plate spiral off over project on -> allowed") {
        set_project(s, "spiral_mode", "1");
        pc.set_deserialize_strict("spiral_mode", "0");
        REQUIRE(add(s, {13}).size() == 1);
    }
}

TEST_CASE("add_pauses: grid guards refuse --layer with 'use --z' (exit 7)",
          "[unit][pause]") {
    ProjectState s;
    make_project(s);
    SECTION("multi_nozzle_diameter_mode") {
        set_project(s, "multi_nozzle_diameter_mode", "1");
        CHECK_FALSE(bambu_cli::plate_grid_blocker(s, 0).empty());
    }
    SECTION("project precise_z_height") {
        set_project(s, "precise_z_height", "1");
        CHECK_FALSE(bambu_cli::plate_grid_blocker(s, 0).empty());
    }
    SECTION("object precise_z_height") {
        obj0(s).config.set("precise_z_height", true);
        CHECK_FALSE(bambu_cli::plate_grid_blocker(s, 0).empty());
    }
    SECTION("project raft_layers") {
        set_project(s, "raft_layers", "2");
        CHECK_FALSE(bambu_cli::plate_grid_blocker(s, 0).empty());
    }
    SECTION("object raft_layers") {
        obj0(s).config.set("raft_layers", 3);
        CHECK_FALSE(bambu_cli::plate_grid_blocker(s, 0).empty());
    }
    SECTION("object layer_height override") {
        obj0(s).config.set("layer_height", 0.12);
        CHECK_FALSE(bambu_cli::plate_grid_blocker(s, 0).empty());
    }
    SECTION("variable layer height profile") {
        obj0(s).layer_height_profile.set(std::vector<double>{0.0, 0.2, 10.0, 0.1});
        CHECK_FALSE(bambu_cli::plate_grid_blocker(s, 0).empty());
    }
    SECTION("height range setting layer_height") {
        obj0(s).layer_config_ranges[{2.0, 4.0}].set("layer_height", 0.1);
        CHECK_FALSE(bambu_cli::plate_grid_blocker(s, 0).empty());
    }
    REQUIRE_THROWS_WITH(add(s, {13}), Catch::Contains("use --z"));
    REQUIRE_THROWS_AS(add(s, {13}), bambu_cli::InvalidStateError);
    REQUIRE(s.model.plates_custom_gcodes.empty());
    // --z still works in non-grid mode.
    auto added = add(s, {}, {2.6});
    REQUIRE(added[0].layer == 0);
}

TEST_CASE("add_pauses: harmless per-object settings keep grid mode",
          "[unit][pause]") {
    ProjectState s;
    make_project(s);
    SECTION("layer_height override equal to the project within 1e-6") {
        obj0(s).config.set("layer_height", 0.2000001);
        CHECK(bambu_cli::plate_grid_blocker(s, 0).empty());
    }
    SECTION("height range without layer_height") {
        obj0(s).layer_config_ranges[{2.0, 4.0}].set("wall_loops", 3);
        CHECK(bambu_cli::plate_grid_blocker(s, 0).empty());
    }
    SECTION("raft_layers 0 on the object") {
        obj0(s).config.set("raft_layers", 0);
        CHECK(bambu_cli::plate_grid_blocker(s, 0).empty());
    }
    auto added = add(s, {13});
    REQUIRE(added[0].layer == 13);
}

TEST_CASE("add_pauses: top layer", "[unit][pause]") {
    SECTION("10 mm cube: layer 50 is the top, 51 refused") {
        ProjectState s;
        make_project(s);
        REQUIRE_THROWS_WITH(add(s, {51}), Catch::Contains("above the top layer 50"));
        REQUIRE_THROWS_AS(add(s, {}, {10.2}), bambu_cli::InvalidStateError);
        REQUIRE(add(s, {50})[0].z == r6(10.0));
    }
    SECTION("k = 1 only: a 0.25 mm part has no layer 2") {
        ProjectState s;
        make_project_with_box(s, 0.25);   // 0.2 + 0.5*0.2 = 0.3 >= 0.25
        REQUIRE_THROWS_AS(add(s, {2}), bambu_cli::InvalidStateError);
    }
    SECTION("k >= 2: a 0.31 mm part has layer 2, not 3") {
        ProjectState s;
        make_project_with_box(s, 0.31);   // 0.3 < 0.31; 0.5 >= 0.31
        REQUIRE_THROWS_AS(add(s, {3}), bambu_cli::InvalidStateError);
        REQUIRE(add(s, {2})[0].z == r6(0.4));
    }
    SECTION("tallest printable instance sets the height") {
        ProjectState s;
        make_project_with_box(s, 4.0);
        REQUIRE(bambu_cli::add_object_to_plate(
            s, P1, bambu_cli_unit::fixture_stl("cube.stl"), "cube").ok);
        REQUIRE(add(s, {50}).size() == 1);
    }
    SECTION("non-printable instances do not count") {
        ProjectState s;
        make_project_with_box(s, 4.0);
        REQUIRE(bambu_cli::add_object_to_plate(
            s, P1, bambu_cli_unit::fixture_stl("cube.stl"), "cube").ok);
        s.model.objects[1]->instances[0]->printable = false;
        REQUIRE_THROWS_AS(add(s, {50}), bambu_cli::InvalidStateError);
        REQUIRE(add(s, {20}).size() == 1);   // 4.0 mm: top 20
    }
    SECTION("non-grid: z up to H + h_max/2") {
        ProjectState s;
        make_project(s);
        set_project(s, "precise_z_height", "1");   // non-grid, h_max 0.2
        REQUIRE_THROWS_AS(add(s, {}, {10.11}), bambu_cli::InvalidStateError);
        REQUIRE(add(s, {}, {10.1}).size() == 1);
    }
    SECTION("non-grid: an unused project layer height does not count") {
        // The only object prints at 0.1, so h_max is 0.1 (limit 10.05),
        // not the project's 0.2 (limit 10.1).
        ProjectState s;
        make_project(s);
        obj0(s).config.set("layer_height", 0.1);
        REQUIRE_THROWS_AS(add(s, {}, {10.08}), bambu_cli::InvalidStateError);
        REQUIRE(add(s, {}, {10.05}).size() == 1);
    }
    SECTION("non-grid: the project height counts while an object uses it") {
        ProjectState s;
        make_project(s);
        REQUIRE(bambu_cli::add_object_to_plate(
            s, P1, bambu_cli_unit::fixture_stl("cube.stl"), "cube2").ok);
        obj0(s).config.set("layer_height", 0.1);   // cube2 keeps 0.2
        REQUIRE(add(s, {}, {10.08}).size() == 1);
    }
    SECTION("non-grid: h_max includes a larger object layer height") {
        ProjectState s;
        make_project(s);
        obj0(s).config.set("layer_height", 0.3);   // limit 10.15
        REQUIRE(add(s, {}, {10.14}).size() == 1);
        REQUIRE_THROWS_AS(add(s, {}, {10.16}), bambu_cli::InvalidStateError);
    }
}

// A raft lifts every object layer (Slicing.cpp create_from_config:
// object_print_z_min). Reference: 0.4 nozzle, 0.2 layers, so 3 raft layers
// are 0.2 + 0.3 + 0.3, plus raft_contact_distance 0.1 (not snapped to the
// layer grid: independent_support_layer_height is on): the 10 mm cube tops
// out at 10.9, and the limit is 10.9 + 0.2/2 = 11.0.
TEST_CASE("add_pauses: a raft raises the non-grid top", "[unit][pause]") {
    ProjectState s;
    make_project(s);
    SECTION("project raft_layers") {
        set_project(s, "raft_layers", "3");
        CHECK_FALSE(bambu_cli::plate_grid_blocker(s, 0).empty());
    }
    SECTION("object raft_layers") {
        obj0(s).config.set("raft_layers", 3);
        CHECK_FALSE(bambu_cli::plate_grid_blocker(s, 0).empty());
    }
    // Heights in the top millimetre, refused before the fix.
    REQUIRE(add(s, {}, {10.2, 10.6, 10.9}).size() == 3);
    REQUIRE_THROWS_WITH(add(s, {}, {11.05}),
                        Catch::Contains("above the top") &&
                        Catch::Contains("(height 10.9 mm)"));
    REQUIRE_NOTHROW(bambu_cli::check_pause_z(s, 0, 10.6));
    // Keep the list alive: ranging over list_pauses(...)[0].items directly
    // reads a destroyed vector in C++17 (the temporary dies before the loop).
    const auto listed = bambu_cli::list_pauses(s, P1);
    REQUIRE(listed.size() == 1);
    REQUIRE(listed[0].items.size() == 3);
    for (const auto& i : listed[0].items)
        CHECK(i.status == "layer_unknown");
}

TEST_CASE("add_pauses: the raft gap follows the slicer's snapping",
          "[unit][pause]") {
    // independent_support_layer_height off: the 0.1 contact gap snaps up to
    // one 0.2 layer, so the top is 11.0 (limit 11.1).
    ProjectState s;
    make_project(s);
    set_project(s, "raft_layers", "3");
    set_project(s, "independent_support_layer_height", "0");
    REQUIRE(add(s, {}, {11.05}).size() == 1);
    REQUIRE_THROWS_WITH(add(s, {}, {11.15}), Catch::Contains("(height 11 mm)"));
}

TEST_CASE("add_pauses: an object raft_layers 0 cancels the project raft's lift",
          "[unit][pause]") {
    ProjectState s;
    make_project(s);
    set_project(s, "raft_layers", "3");     // still non-grid
    obj0(s).config.set("raft_layers", 0);   // but this object has no raft
    REQUIRE_THROWS_AS(add(s, {}, {10.11}), bambu_cli::InvalidStateError);
    REQUIRE(add(s, {}, {10.1}).size() == 1);
}

TEST_CASE("add_pauses: a raft in multi-nozzle mode skips the top check",
          "[unit][pause]") {
    ProjectState s;
    make_project(s);
    set_project(s, "multi_nozzle_diameter_mode", "1");
    set_project(s, "raft_layers", "3");
    REQUIRE(add(s, {}, {50.0}).size() == 1);
    const auto items = bambu_cli::list_pauses(s, P1)[0].items;
    REQUIRE(items.size() == 1);
    CHECK(items[0].status == "layer_unknown");
}

TEST_CASE("add_pauses: top layer beats conflicts", "[unit][pause]") {
    ProjectState s;
    make_project(s);
    put(s, 0, CG::PausePrint, 10.2);
    REQUIRE_THROWS_AS(add(s, {51}), bambu_cli::InvalidStateError);
}

TEST_CASE("add_pauses: grid conflict window -h/2 - 1e-9 <= ze - Z < h/2",
          "[unit][pause]") {
    ProjectState s;
    make_project(s);
    SECTION("existing pause at Z -> exit 5") {
        put(s, 0, CG::PausePrint, 2.6);
        REQUIRE_THROWS_AS(add(s, {13}), bambu_cli::DuplicateNameError);
    }
    SECTION("existing pause inside the window -> exit 5") {
        put(s, 0, CG::PausePrint, 2.65);
        REQUIRE_THROWS_AS(add(s, {}, {2.6}), bambu_cli::DuplicateNameError);
    }
    SECTION("tie at Z - h/2 belongs to the upper layer") {
        put(s, 0, CG::PausePrint, 2.5);
        REQUIRE_THROWS_AS(add(s, {13}), bambu_cli::DuplicateNameError);
        REQUIRE(add(s, {12}).size() == 1);
    }
    SECTION("Z + h/2 belongs to the next layer") {
        put(s, 0, CG::PausePrint, 2.7);
        REQUIRE(add(s, {13}).size() == 1);
    }
    SECTION("other item types -> exit 7") {
        for (CG::Type t : {CG::ColorChange, CG::Custom, CG::Template, CG::ToolChange}) {
            ProjectState s2;
            make_project(s2);
            put(s2, 0, t, 2.6);
            REQUIRE_THROWS_AS(add(s2, {13}), bambu_cli::InvalidStateError);
        }
    }
}

TEST_CASE("add_pauses: non-grid conflict window |ze - z| <= 0.0011",
          "[unit][pause]") {
    ProjectState s;
    make_project(s);
    obj0(s).config.set("layer_height", 0.1);
    put(s, 0, CG::PausePrint, 3.0);
    REQUIRE_THROWS_AS(add(s, {}, {3.001}), bambu_cli::DuplicateNameError);
    REQUIRE_THROWS_AS(add(s, {}, {2.999}), bambu_cli::DuplicateNameError);
    put(s, 0, CG::ColorChange, 5.0);
    REQUIRE_THROWS_AS(add(s, {}, {5.0005}), bambu_cli::InvalidStateError);
    REQUIRE(add(s, {}, {3.0012}).size() == 1);
}

TEST_CASE("add_pauses: all-or-nothing", "[unit][pause]") {
    ProjectState s;
    make_project(s);
    REQUIRE_THROWS_AS(add(s, {13, 60}), bambu_cli::InvalidStateError);
    REQUIRE(s.model.plates_custom_gcodes.empty());
    put(s, 0, CG::PausePrint, 5.0);
    REQUIRE_THROWS_AS(add(s, {13, 25}), bambu_cli::DuplicateNameError);
    REQUIRE(zs_of(s, 0) == std::vector<double>{5.0});
}

TEST_CASE("add_pauses: items stay sorted by z; added list ascending",
          "[unit][pause]") {
    ProjectState s;
    make_project(s);
    put(s, 0, CG::Custom, 1.0);
    put(s, 0, CG::ColorChange, 5.0);
    auto added = add(s, {40, 13}, {3.0});
    REQUIRE(added.size() == 3);
    REQUIRE(added[0].layer == 13);
    REQUIRE(added[1].layer == 15);
    REQUIRE(added[2].layer == 40);
    REQUIRE(zs_of(s, 0) == std::vector<double>{1.0, r6(2.6), r6(3.0), 5.0, r6(8.0)});
}

TEST_CASE("add_pauses: mode of a new map entry", "[unit][pause]") {
    ProjectState s;
    make_project(s);
    SECTION("four filaments -> MultiAsSingle") {
        add(s, {13});
        REQUIRE(s.model.plates_custom_gcodes.at(0).mode == CG::MultiAsSingle);
    }
    SECTION("one filament -> SingleExtruder") {
        set_project(s, "filament_diameter", "1.75");
        add(s, {13});
        REQUIRE(s.model.plates_custom_gcodes.at(0).mode == CG::SingleExtruder);
    }
    SECTION("an existing entry keeps its mode") {
        put(s, 0, CG::Custom, 1.0);   // mode Undef
        add(s, {13});
        REQUIRE(s.model.plates_custom_gcodes.at(0).mode == CG::Undef);
    }
}

// ---------------------------------------------------------------------------
// check_pause_z (project apply's re-check)
// ---------------------------------------------------------------------------

TEST_CASE("check_pause_z: z-based checks only, all exit 7", "[unit][pause]") {
    ProjectState s;
    make_project(s);
    REQUIRE_NOTHROW(bambu_cli::check_pause_z(s, 0, 2.6));
    // No conflict check: an existing pause at the same z is fine.
    put(s, 0, CG::PausePrint, 2.6);
    REQUIRE_NOTHROW(bambu_cli::check_pause_z(s, 0, 2.6));
    REQUIRE_THROWS_AS(bambu_cli::check_pause_z(s, 0, 2.65), bambu_cli::InvalidStateError);
    REQUIRE_THROWS_AS(bambu_cli::check_pause_z(s, 0, 0.2), bambu_cli::InvalidStateError);
    REQUIRE_THROWS_AS(bambu_cli::check_pause_z(s, 0, 10.2), bambu_cli::InvalidStateError);
    REQUIRE_THROWS_AS(bambu_cli::check_pause_z(s, 1, 2.6), std::out_of_range);
    SECTION("sequence") {
        set_project(s, "print_sequence", "by object");
        REQUIRE_THROWS_AS(bambu_cli::check_pause_z(s, 0, 2.6), bambu_cli::InvalidStateError);
    }
    SECTION("spiral") {
        set_project(s, "spiral_mode", "1");
        REQUIRE_THROWS_AS(bambu_cli::check_pause_z(s, 0, 2.6), bambu_cli::InvalidStateError);
    }
    SECTION("pause gcode") {
        set_project(s, "machine_pause_gcode", "");
        REQUIRE_THROWS_AS(bambu_cli::check_pause_z(s, 0, 2.6), bambu_cli::InvalidStateError);
    }
    SECTION("non-grid: off-grid z is fine, height still checked") {
        obj0(s).config.set("layer_height", 0.1);
        REQUIRE_NOTHROW(bambu_cli::check_pause_z(s, 0, 2.65));
        REQUIRE_THROWS_AS(bambu_cli::check_pause_z(s, 0, 10.2), bambu_cli::InvalidStateError);
    }
}

// ---------------------------------------------------------------------------
// remove_pauses
// ---------------------------------------------------------------------------

TEST_CASE("remove_pauses: --layer removes every pause in the grid window, "
          "other types stay", "[unit][pause]") {
    ProjectState s;
    make_project(s);
    put(s, 0, CG::PausePrint, 2.55);
    put(s, 0, CG::PausePrint, 2.6);
    put(s, 0, CG::ColorChange, 2.6);
    put(s, 0, CG::PausePrint, 5.0);
    auto removed = bambu_cli::remove_pauses(s, P1, {13}, {}, false);
    REQUIRE(removed.size() == 2);
    REQUIRE(removed[0].z == 2.55);
    REQUIRE(removed[0].layer == 0);    // off the grid
    REQUIRE(removed[1].layer == 13);
    REQUIRE(zs_of(s, 0) == std::vector<double>{2.6, 5.0});
    REQUIRE(items_of(s, 0)[0].type == CG::ColorChange);
}

TEST_CASE("remove_pauses: --z matches within 0.0011", "[unit][pause]") {
    ProjectState s;
    make_project(s);
    put(s, 0, CG::PausePrint, 3.0);
    put(s, 0, CG::PausePrint, 4.0);
    REQUIRE_THROWS_AS(bambu_cli::remove_pauses(s, P1, {}, {3.0012}, false),
                      std::out_of_range);
    REQUIRE(bambu_cli::remove_pauses(s, P1, {}, {3.001}, false).size() == 1);
    REQUIRE(zs_of(s, 0) == std::vector<double>{4.0});
}

TEST_CASE("remove_pauses: a target matching nothing -> exit 6, nothing removed",
          "[unit][pause]") {
    ProjectState s;
    make_project(s);
    put(s, 0, CG::PausePrint, 2.6);
    REQUIRE_THROWS_AS(bambu_cli::remove_pauses(s, P1, {13, 20}, {}, false),
                      std::out_of_range);
    REQUIRE(zs_of(s, 0) == std::vector<double>{2.6});
    SECTION("only PausePrint items match") {
        put(s, 0, CG::ColorChange, 4.0);
        REQUIRE_THROWS_AS(bambu_cli::remove_pauses(s, P1, {}, {4.0}, false),
                          std::out_of_range);
    }
    SECTION("no map entry at all") {
        REQUIRE_THROWS_AS(bambu_cli::remove_pauses(s, P1, {}, {9.0}, false),
                          std::out_of_range);
    }
}

TEST_CASE("remove_pauses: the emptied map entry is erased", "[unit][pause]") {
    ProjectState s;
    make_project(s);
    put(s, 0, CG::PausePrint, 2.6);
    REQUIRE(bambu_cli::remove_pauses(s, P1, {}, {2.6}, false).size() == 1);
    REQUIRE(s.model.plates_custom_gcodes.find(0) == s.model.plates_custom_gcodes.end());
}

TEST_CASE("remove_pauses: --all", "[unit][pause]") {
    ProjectState s;
    make_project(s);
    SECTION("no pauses, no entry -> success no-op") {
        REQUIRE(bambu_cli::remove_pauses(s, P1, {}, {}, true).empty());
        REQUIRE(s.model.plates_custom_gcodes.empty());
    }
    SECTION("only other items -> success no-op, entry kept") {
        put(s, 0, CG::Custom, 1.0);
        REQUIRE(bambu_cli::remove_pauses(s, P1, {}, {}, true).empty());
        REQUIRE(zs_of(s, 0) == std::vector<double>{1.0});
    }
    SECTION("pauses and other items -> pauses go") {
        put(s, 0, CG::PausePrint, 2.6);
        put(s, 0, CG::Template, 3.0);
        put(s, 0, CG::PausePrint, 50.0);   // above the top: still removable
        REQUIRE(bambu_cli::remove_pauses(s, P1, {}, {}, true).size() == 2);
        REQUIRE(zs_of(s, 0) == std::vector<double>{3.0});
    }
    SECTION("only pauses -> entry erased") {
        put(s, 0, CG::PausePrint, 2.6);
        REQUIRE(bambu_cli::remove_pauses(s, P1, {}, {}, true).size() == 1);
        REQUIRE(s.model.plates_custom_gcodes.empty());
    }
}

TEST_CASE("remove_pauses: no state checks; --layer needs grid mode",
          "[unit][pause]") {
    ProjectState s;
    make_project(s);
    put(s, 0, CG::PausePrint, 2.63);   // off grid
    put(s, 0, CG::PausePrint, 50.0);   // above the top
    set_project(s, "print_sequence", "by object");
    set_project(s, "spiral_mode", "1");
    set_project(s, "machine_pause_gcode", "");
    REQUIRE(bambu_cli::remove_pauses(s, P1, {}, {2.63, 50.0}, false).size() == 2);

    obj0(s).config.set("layer_height", 0.1);
    put(s, 0, CG::PausePrint, 2.6);
    REQUIRE_THROWS_WITH(bambu_cli::remove_pauses(s, P1, {13}, {}, false),
                        Catch::Contains("use --z"));
}

TEST_CASE("remove_pauses: usage and lookup", "[unit][pause]") {
    ProjectState s;
    make_project(s);
    using bambu_cli::remove_pauses;
    REQUIRE_THROWS_AS(remove_pauses(s, "", {13}, {}, false), std::invalid_argument);
    REQUIRE_THROWS_AS(remove_pauses(s, P1, {}, {}, false), std::invalid_argument);
    REQUIRE_THROWS_AS(remove_pauses(s, P1, {13}, {}, true), std::invalid_argument);
    REQUIRE_THROWS_AS(remove_pauses(s, P1, {}, {2.6}, true), std::invalid_argument);
    REQUIRE_THROWS_AS(remove_pauses(s, P1, {1}, {}, false), std::invalid_argument);
    REQUIRE_THROWS_AS(remove_pauses(s, P1, {}, {NaN}, false), std::invalid_argument);
    REQUIRE_THROWS_AS(remove_pauses(s, P1, {}, {Inf}, false), std::invalid_argument);
    REQUIRE_THROWS_AS(remove_pauses(s, "Missing", {}, {NaN}, false), std::invalid_argument);
    REQUIRE_THROWS_AS(remove_pauses(s, "Missing", {}, {}, true), std::out_of_range);
}

// ---------------------------------------------------------------------------
// list_pauses / project_pause_count
// ---------------------------------------------------------------------------

TEST_CASE("list_pauses: types, layers and statuses (grid mode)", "[unit][pause]") {
    ProjectState s;
    make_project(s);
    put(s, 0, CG::PausePrint, 2.6);      // ok, layer 13
    put(s, 0, CG::PausePrint, 2.63);     // off_grid
    put(s, 0, CG::PausePrint, 10.2);     // above_top (layer 51, on grid)
    put(s, 0, CG::PausePrint, 30.0);     // above_top
    put(s, 0, CG::ColorChange, 1.0);     // ok, layer 5
    put(s, 0, CG::Custom, 1.2);
    put(s, 0, CG::Template, 1.4);
    put(s, 0, CG::ToolChange, 1.6);
    put(s, 0, CG::Unknown, 1.8);
    put(s, 0, CG::PausePrint, 0.05);     // below layer 1 top: first_layer
    put(s, 3, CG::PausePrint, 2.0);      // orphan key: not listed

    auto plates = bambu_cli::list_pauses(s);
    REQUIRE(plates.size() == 1);
    const auto& p = plates[0];
    REQUIRE(p.plate == P1);
    REQUIRE(p.index == 1);
    REQUIRE(p.pause_count == 5);
    REQUIRE(p.items.size() == 10);

    auto find = [&](double z) {
        for (const auto& i : p.items) if (std::abs(i.z - z) < 1e-9) return i;
        FAIL("no item at z " << z);
        return p.items[0];
    };
    CHECK(find(0.05).status == "first_layer");
    CHECK(find(0.05).layer == 0);
    CHECK(find(1.0).type == "color_change");
    CHECK(find(1.0).layer == 5);
    CHECK(find(1.0).status == "ok");
    CHECK(find(1.2).type == "custom");
    CHECK(find(1.4).type == "template");
    CHECK(find(1.6).type == "tool_change");
    CHECK(find(1.8).type == "unknown");
    CHECK(find(2.6).type == "pause");
    CHECK(find(2.6).layer == 13);
    CHECK(find(2.6).status == "ok");
    CHECK(find(2.63).status == "off_grid");
    CHECK(find(2.63).layer == 0);
    CHECK(find(10.2).status == "above_top");
    CHECK(find(10.2).layer == 51);
    CHECK(find(30.0).status == "above_top");
    // Items come out by z.
    for (size_t i = 1; i < p.items.size(); ++i)
        CHECK(p.items[i - 1].z <= p.items[i].z);

    // above_top beats off_grid.
    put(s, 0, CG::PausePrint, 10.33);
    auto again = bambu_cli::list_pauses(s, P1);
    bool seen = false;
    for (const auto& i : again[0].items)
        if (std::abs(i.z - 10.33) < 1e-9) { CHECK(i.status == "above_top"); seen = true; }
    CHECK(seen);
}

TEST_CASE("list_pauses: an item at the layer-1 top is first_layer, layer 1",
          "[unit][pause]") {
    ProjectState s;
    make_project(s);
    put(s, 0, CG::PausePrint, 0.2);      // the layer-1 top: fires before layer 1
    put(s, 0, CG::PausePrint, 0.20005);  // within 1e-4 of it
    put(s, 0, CG::PausePrint, 0.25);     // off grid, still in layer 1's window
    put(s, 0, CG::PausePrint, 0.3);      // window edge: the tie goes to layer 2
    put(s, 0, CG::PausePrint, 0.4);      // layer 2: ok
    auto p = bambu_cli::list_pauses(s, P1).at(0);
    REQUIRE(p.items.size() == 5);
    CHECK(p.items[0].status == "first_layer");
    CHECK(p.items[0].layer == 1);
    CHECK(p.items[1].status == "first_layer");
    CHECK(p.items[1].layer == 1);
    CHECK(p.items[2].status == "first_layer");
    CHECK(p.items[2].layer == 0);
    CHECK(p.items[3].status == "off_grid");
    CHECK(p.items[4].status == "ok");
    CHECK(p.items[4].layer == 2);

    SECTION("non-grid mode: at or below the first layer's top") {
        obj0(s).config.set("layer_height", 0.1);
        auto q = bambu_cli::list_pauses(s, P1).at(0);
        CHECK(q.items[0].status == "first_layer");
        CHECK(q.items[0].layer == 0);
        CHECK(q.items[1].status == "first_layer");
        CHECK(q.items[2].status == "layer_unknown");
        CHECK(q.items[3].status == "layer_unknown");
        CHECK(q.items[4].status == "layer_unknown");
    }
    SECTION("above_top still wins") {
        put(s, 0, CG::PausePrint, 30.0);
        auto q = bambu_cli::list_pauses(s, P1).at(0);
        CHECK(q.items.back().status == "above_top");
    }
}

TEST_CASE("format_z: fixed 6 decimals, trailing zeros trimmed",
          "[unit][pause]") {
    CHECK(bambu_cli::format_z(100.1375) == "100.1375");
    CHECK(bambu_cli::format_z(2.6) == "2.6");
    CHECK(bambu_cli::format_z(3.0) == "3");
    CHECK(bambu_cli::format_z(0.2 + 3 * 0.12) == "0.56");
    CHECK(bambu_cli::format_z(123456.123456) == "123456.123456");
    CHECK(bambu_cli::format_z(1234.5678904) == "1234.56789");
    CHECK(bambu_cli::format_z(0.0000004) == "0");
    CHECK(bambu_cli::format_z(-0.0000004) == "0");
    CHECK(bambu_cli::format_z(10.0) == "10");
}

TEST_CASE("add_pauses: PausePoint::grid says whether the add ran in grid mode",
          "[unit][pause]") {
    ProjectState s;
    make_project(s);
    auto g = add(s, {}, {3.0});
    REQUIRE(g.size() == 1);
    CHECK(g[0].grid);
    CHECK(g[0].layer == 15);
    CHECK(bambu_cli::plate_grid_blocker(s, 0).empty());

    obj0(s).config.set("layer_height", 0.1);
    CHECK(bambu_cli::plate_grid_blocker(s, 0).find("overrides layer_height") !=
          std::string::npos);
    auto n = add(s, {}, {5.05});
    REQUIRE(n.size() == 1);
    CHECK_FALSE(n[0].grid);
    CHECK(n[0].layer == 0);
    REQUIRE_THROWS_AS(bambu_cli::plate_grid_blocker(s, 1), std::out_of_range);
}

TEST_CASE("list_pauses: non-grid mode -> layer_unknown / above_top",
          "[unit][pause]") {
    ProjectState s;
    make_project(s);
    obj0(s).config.set("layer_height", 0.1);
    put(s, 0, CG::PausePrint, 3.0);
    put(s, 0, CG::PausePrint, 30.0);
    auto p = bambu_cli::list_pauses(s, P1).at(0);
    REQUIRE(p.items.size() == 2);
    CHECK(p.items[0].status == "layer_unknown");
    CHECK(p.items[0].layer == 0);
    CHECK(p.items[1].status == "above_top");
}

TEST_CASE("list_pauses: plates, filter and unknown plate", "[unit][pause]") {
    ProjectState s;
    make_project(s);
    REQUIRE(bambu_cli::add_plate(s, "Second").ok);
    put(s, 1, CG::PausePrint, 1.0);
    auto all = bambu_cli::list_pauses(s);
    REQUIRE(all.size() == 2);
    CHECK(all[0].pause_count == 0);
    CHECK(all[0].items.empty());
    CHECK(all[1].plate == "Second");
    CHECK(all[1].index == 2);
    CHECK(all[1].pause_count == 1);
    CHECK(all[1].items[0].status == "above_top");   // empty plate: nothing printable
    auto one = bambu_cli::list_pauses(s, "Second");
    REQUIRE(one.size() == 1);
    REQUIRE_THROWS_AS(bambu_cli::list_pauses(s, "Missing"), std::out_of_range);
}

TEST_CASE("project_pause_count: PausePrint items under keys < plate count",
          "[unit][pause]") {
    ProjectState s;
    make_project(s);
    REQUIRE(bambu_cli::project_pause_count(s) == 0);
    put(s, 0, CG::PausePrint, 2.6);
    put(s, 0, CG::PausePrint, 3.0);
    put(s, 0, CG::ColorChange, 4.0);
    put(s, 2, CG::PausePrint, 2.0);   // orphan key
    REQUIRE(bambu_cli::project_pause_count(s) == 2);
}

// ---------------------------------------------------------------------------
// Review fixes: top-layer EPSILON, non-grid first layer, sorting, guard order
// ---------------------------------------------------------------------------

TEST_CASE("list_pauses: the upper half of the top layer's window is above_top",
          "[unit][pause]") {
    ProjectState s;
    make_project(s);                    // top 50, Z(50) = 10.0
    put(s, 0, CG::PausePrint, 10.05);   // window of layer 50, but > Z(50) + 1e-4
    put(s, 0, CG::PausePrint, 10.00009);
    put(s, 0, CG::PausePrint, 9.95);    // lower half of layer 50's window
    auto p = bambu_cli::list_pauses(s, P1).at(0);
    REQUIRE(p.items.size() == 3);
    CHECK(p.items[0].z == 9.95);
    CHECK(p.items[0].status == "off_grid");
    CHECK(p.items[1].z == 10.00009);
    CHECK(p.items[1].status == "ok");
    CHECK(p.items[1].layer == 50);
    CHECK(p.items[2].z == 10.05);
    CHECK(p.items[2].status == "above_top");
    CHECK(p.items[2].layer == 0);
    REQUIRE_THROWS_AS(bambu_cli::check_pause_z(s, 0, 10.05), bambu_cli::InvalidStateError);
    REQUIRE_NOTHROW(bambu_cli::check_pause_z(s, 0, 10.0));
}

TEST_CASE("add_pauses: non-grid z at or below the first layer top -> exit 1",
          "[unit][pause]") {
    ProjectState s;
    make_project(s);
    obj0(s).config.set("layer_height", 0.1);   // non-grid; first = 0.2
    REQUIRE_THROWS_AS(add(s, {}, {0.15}), std::invalid_argument);
    REQUIRE_THROWS_AS(add(s, {}, {0.05}), std::invalid_argument);
    REQUIRE_THROWS_AS(add(s, {}, {0.20005}), std::invalid_argument);
    REQUIRE(s.model.plates_custom_gcodes.empty());
    REQUIRE(add(s, {}, {0.21}).size() == 1);

    SECTION("initial_layer_print_height <= 0 -> first = h") {
        set_project(s, "initial_layer_print_height", "0");
        set_project(s, "layer_height", "0.3");
        REQUIRE_THROWS_AS(add(s, {}, {0.25}), std::invalid_argument);
        REQUIRE(add(s, {}, {0.35}).size() == 1);
    }
}

TEST_CASE("check_pause_z: non-grid z at or below the first layer top -> exit 7",
          "[unit][pause]") {
    ProjectState s;
    make_project(s);
    obj0(s).config.set("layer_height", 0.1);
    REQUIRE_THROWS_AS(bambu_cli::check_pause_z(s, 0, 0.15), bambu_cli::InvalidStateError);
    REQUIRE_THROWS_AS(bambu_cli::check_pause_z(s, 0, 0.2), bambu_cli::InvalidStateError);
    REQUIRE_NOTHROW(bambu_cli::check_pause_z(s, 0, 0.21));
}

TEST_CASE("add_pauses: an unsorted existing vector comes out sorted by z",
          "[unit][pause]") {
    ProjectState s;
    make_project(s);
    auto& info = s.model.plates_custom_gcodes[0];
    info.mode = CG::MultiAsSingle;
    // As a hand-edited file could load it: not in z order.
    info.gcodes.push_back({5.0, CG::Custom, 1, "", ""});
    info.gcodes.push_back({1.0, CG::ColorChange, 1, "", ""});
    info.gcodes.push_back({8.0, CG::Template, 1, "", ""});
    info.gcodes.push_back({3.0, CG::Custom, 1, "", ""});
    add(s, {13});
    REQUIRE(zs_of(s, 0) == std::vector<double>{1.0, r6(2.6), 3.0, 5.0, 8.0});
    REQUIRE(items_of(s, 0)[1].type == CG::PausePrint);
}

TEST_CASE("add_pauses: state guard order sequence > spiral > pause gcode > printable",
          "[unit][pause]") {
    ProjectState s;
    make_project(s);
    SECTION("sequence and spiral -> sequence") {
        set_project(s, "print_sequence", "by object");
        set_project(s, "spiral_mode", "1");
        REQUIRE_THROWS_WITH(add(s, {13}), Catch::Contains("prints by object"));
    }
    SECTION("spiral and missing pause gcode -> spiral") {
        set_project(s, "spiral_mode", "1");
        s.project_config.erase("machine_pause_gcode");
        REQUIRE_THROWS_WITH(add(s, {13}), Catch::Contains("spiral vase"));
    }
    SECTION("empty pause gcode and no printable instance -> pause gcode") {
        set_project(s, "machine_pause_gcode", "");
        obj0(s).instances[0]->printable = false;
        REQUIRE_THROWS_WITH(add(s, {13}), Catch::Contains("machine_pause_gcode"));
    }
    SECTION("missing pause gcode and no printable instance -> pause gcode") {
        s.project_config.erase("machine_pause_gcode");
        obj0(s).instances[0]->printable = false;
        REQUIRE_THROWS_WITH(add(s, {13}), Catch::Contains("machine_pause_gcode missing"));
    }
    SECTION("all four -> sequence") {
        set_project(s, "print_sequence", "by object");
        set_project(s, "spiral_mode", "1");
        set_project(s, "machine_pause_gcode", "");
        obj0(s).instances[0]->printable = false;
        REQUIRE_THROWS_WITH(add(s, {13}), Catch::Contains("prints by object"));
    }
    SECTION("check_pause_z uses the same order") {
        set_project(s, "spiral_mode", "1");
        set_project(s, "machine_pause_gcode", "");
        REQUIRE_THROWS_WITH(bambu_cli::check_pause_z(s, 0, 2.6),
                            Catch::Contains("spiral vase"));
    }
}
