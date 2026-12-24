// Slopes on the objects of a project: what is stored and reported, what is
// refused, and when stored heights stop fitting.
#include <catch2/catch.hpp>

#include "exceptions.hpp"
#include "io.hpp"
#include "layer_taper.hpp"
#include "project_ops.hpp"
#include "project_state.hpp"
#include "unit_helpers.hpp"
#include "../test_helpers.hpp"

#include "libslic3r/Model.hpp"

#include <cmath>
#include <functional>
#include <stdexcept>
#include <string>
#include <vector>

using namespace bambu_cli;
using bambu_cli_unit::write_box_stl;
using bambu_cli_unit::write_cone_stl;
using Catch::Matchers::Contains;

namespace {

const std::string PLATE = "Plate 01 test";

// A1, 0.4 mm nozzle, 0.2 mm layers, limits 0.08 to 0.28, four filament slots.
void load_project_into(ProjectState& state) {
    const std::string path = bambu_cli_test::local_reference_3mf_or_skip();
    REQUIRE_FALSE(path.empty());
    REQUIRE(load_project(path, state).ok);
}

Slic3r::ModelObject* add_tower(ProjectState& state, float height = 30, const std::string& name = "tower") {
    REQUIRE(add_object_to_plate(state, PLATE, write_box_stl(name, 0, 0, 0, 20, 20, height), name).ok);
    return state.model.objects.back();
}

// Radius 10, height 30, turned 30 degrees and dropped: real top 30.98, slicer height 35.98.
Slic3r::ModelObject* add_tilted_cone(ProjectState& state) {
    ManualTransform tf;
    tf.has_translate = tf.has_rotate = true;
    tf.tx = tf.ty = 128;
    tf.rx = 30;
    REQUIRE(add_object_to_plate(state, PLATE, write_cone_stl("cone", 10, 30), "cone", -1, &tf).ok);
    REQUIRE(plate_drop_to_bed(state, PLATE).ok);
    return state.model.objects.back();
}

void set_project(ProjectState& state, const std::string& key, const std::string& value) {
    state.project_config.set_deserialize_strict(key, value);
}

TaperParams from(double z) {
    TaperParams p;
    p.from = z;
    return p;
}

TaperParams to_24_by_002() {
    TaperParams p = from(20);
    p.to   = 24;
    p.step = 0.002;
    return p;
}

std::vector<double> heights(const Slic3r::ModelObject* object) { return object->layer_height_profile.get(); }

} // namespace

TEST_CASE("set-taper: report and stored heights", "[unit][taper]") {
    ProjectState state;
    load_project_into(state);
    Slic3r::ModelObject* tower = add_tower(state);

    SECTION("fitted") {
        const auto reports = set_object_taper(state, "tower", from(20));
        REQUIRE(reports.size() == 1);
        CHECK(reports[0].name == "tower");
        CHECK(reports[0].from == Approx(20.));
        CHECK(reports[0].to == Approx(30.));
        CHECK(reports[0].layer_height == Approx(0.2));
        CHECK(reports[0].end_height == Approx(0.08).margin(1e-4));
        CHECK(reports[0].step == Approx(0.001659).margin(1e-6));
        CHECK(reports[0].layers == 172);
        CHECK(reports[0].top == Approx(30.).margin(1e-4));
        REQUIRE(state.set_tapers.size() == 1);
        CHECK(state.set_tapers[0].facts.heights == heights(tower));
        CHECK(state.set_tapers[0].facts.applies == true);
        CHECK(state.set_tapers[0].step_index == 0);
        CHECK(state.notes.empty());
    }
    SECTION("given step") {
        const auto report = set_object_taper(state, "tower", to_24_by_002()).at(0);
        CHECK(report.layers == 162);
        CHECK(report.to == Approx(24.048).margin(1e-4));
        CHECK(report.end_height == Approx(0.154).margin(1e-4));
        CHECK(report.top == Approx(30.054).margin(1e-4));
    }
    SECTION("the last thinner layer is above the top, so it isn't printed") {
        TaperParams p = from(20);
        p.step = 0.0015;
        const auto report = set_object_taper(state, "tower", p).at(0);
        CHECK(report.layers == 167);
        CHECK(report.top == Approx(29.983).margin(1e-4));
        CHECK(report.to == Approx(29.983).margin(1e-4));
        CHECK(report.end_height == Approx(0.0995).margin(1e-4));
    }
    SECTION("precise_z_height stretches the last five layers") {
        set_project(state, "precise_z_height", "1");
        const auto stretched = set_object_taper(state, "tower", to_24_by_002()).at(0);
        CHECK(stretched.layers == 162);
        CHECK(stretched.end_height == Approx(0.1432).margin(1e-3));
        CHECK(stretched.top == Approx(30.).margin(1e-3));
        tower->config.set("precise_z_height", false);   // the object's own setting wins
        CHECK(set_object_taper(state, "tower", to_24_by_002()).at(0).end_height == Approx(0.154).margin(1e-4));
    }
    SECTION("an object's own layer height counts") {
        tower->config.set("layer_height", 0.12);
        const auto report = set_object_taper(state, "tower", from(20)).at(0);
        CHECK(report.layer_height == Approx(0.12));
        CHECK(report.layers == 266);
    }
}

TEST_CASE("set-taper: every object with that name", "[unit][taper]") {
    ProjectState state;
    load_project_into(state);
    add_tower(state, 30);
    const Slic3r::ModelObject* other = add_tower(state, 25, "other");
    add_tower(state, 40);
    const auto reports = set_object_taper(state, "tower", from(20));
    REQUIRE(reports.size() == 2);
    CHECK(reports[0].top == Approx(30.).margin(1e-4));
    CHECK(reports[1].top == Approx(40.).margin(1e-4));
    CHECK(other->layer_height_profile.empty());
    CHECK(state.set_tapers.size() == 2);
}

TEST_CASE("set-taper: twice gives the same", "[unit][taper]") {
    ProjectState state;
    load_project_into(state);
    const Slic3r::ModelObject* tower = add_tower(state);
    set_object_taper(state, "tower", from(20));
    const std::vector<double> first = heights(tower);
    set_object_taper(state, "tower", from(20));
    CHECK(heights(tower) == first);
    CHECK(state.set_tapers.size() == 1);
    REQUIRE(state.notes.size() == 1);
    CHECK(state.notes[0] == "object 'tower': replaced the variable layer heights it had");
}

TEST_CASE("set-taper: a tilted cone reaches the minimum at its real top", "[unit][taper]") {
    ProjectState state;
    load_project_into(state);
    const Slic3r::ModelObject* cone = add_tilted_cone(state);
    const auto report = set_object_taper(state, "cone", from(20)).at(0);
    CHECK(report.layers == 179);
    CHECK(report.end_height == Approx(0.08).margin(1e-4));
    CHECK(report.top == Approx(30.9808).margin(1e-3));
    const auto facts = layer_height_facts(*cone, state.project_config);
    REQUIRE(facts);
    CHECK(facts->applies == true);
    CHECK(facts->geometry.slicer_height == Approx(35.9808).margin(1e-3));
    CHECK(facts->geometry.real_top == Approx(30.9808).margin(1e-3));
}

TEST_CASE("set-taper: a text stays a text", "[unit][taper]") {
    ProjectState state;
    load_project_into(state);
    AddTextParams p;
    p.plate              = PLATE;
    p.text               = "John & Mary";
    p.font_file          = std::string(BAMBU_CLI_FONT_DIR) + "/HarmonyOS_Sans_SC_Regular.ttf";
    p.name               = "Name";
    p.style.thickness_mm = 0.8;
    p.rotate_deg         = 45.;
    p.mirror             = true;
    add_text_object(state, p);
    const auto report = set_object_taper(state, "Name", from(0.4)).at(0);
    CHECK(report.layers == 5);
    CHECK(report.top == Approx(0.8).margin(1e-4));
    CHECK(state.model.objects.back()->volumes.front()->is_text());
}

TEST_CASE("set-taper: a low modifier isn't the object's bottom", "[unit][taper]") {
    ProjectState state;
    load_project_into(state);
    bambu_cli_unit::add_box_with_low_modifier(state, PLATE);
    CHECK(set_object_taper(state, "tower", from(20)).at(0).layers == 172);
}

TEST_CASE("set-taper: refused objects", "[unit][taper]") {
    ProjectState state;
    load_project_into(state);
    Slic3r::ModelObject* tower = add_tower(state);
    const auto refused = [&](const std::string& text) {
        CAPTURE(text);
        CHECK_THROWS_AS(set_object_taper(state, "tower", from(20)), InvalidStateError);
        CHECK_THROWS_WITH(set_object_taper(state, "tower", from(20)), Contains(text));
        CHECK(tower->layer_height_profile.empty());
        CHECK(state.set_tapers.empty());
    };
    SECTION("unknown name") {
        CHECK_THROWS_AS(set_object_taper(state, "nobody", from(20)), std::out_of_range);
    }
    SECTION("values that need no object come first") {
        CHECK_THROWS_AS(set_object_taper(state, "tower", from(-1)), std::invalid_argument);
    }
    SECTION("one of two is half sunk") {
        ManualTransform tf;
        tf.has_translate = true;
        tf.tx = tf.ty = 60;
        REQUIRE(add_object_to_plate(state, PLATE, write_box_stl("sunk", 0, 0, 0, 20, 20, 30), "tower", -1, &tf).ok);
        refused("drop-to-bed");
        refused("set-taper");
        refused("-15");
    }
    SECTION("floating") {
        tower->instances.front()->set_offset(tower->instances.front()->get_offset() + Slic3r::Vec3d(0, 0, 5));
        tower->invalidate_bounding_box();
        refused("drop-to-bed");
    }
    SECTION("raft") {
        tower->config.set("raft_layers", 1);
        refused("raft");
    }
    SECTION("several nozzle diameters") {
        set_project(state, "multi_nozzle_diameter_mode", "1");
        refused("multi_nozzle_diameter_mode");
    }
    SECTION("already at the minimum") {
        set_project(state, "layer_height", "0.08");
        refused("minimum");
    }
    SECTION("first layer outside the limits") {
        set_project(state, "initial_layer_print_height", "0.3");
        refused("the first layer height 0.3 is outside 0.08 to 0.28");
    }
}

TEST_CASE("remove-taper", "[unit][taper]") {
    ProjectState state;
    load_project_into(state);
    const Slic3r::ModelObject* tower = add_tower(state);
    set_object_taper(state, "tower", from(20));
    CHECK(remove_object_taper(state, "tower") == 1);
    CHECK(tower->layer_height_profile.empty());
    CHECK(state.set_tapers.empty());
    CHECK(remove_object_taper(state, "tower") == 0);
    CHECK_THROWS_AS(remove_object_taper(state, "nobody"), std::out_of_range);
}

TEST_CASE("set-taper: height ranges give a note", "[unit][taper]") {
    ProjectState state;
    load_project_into(state);
    Slic3r::ModelObject* tower = add_tower(state);
    tower->layer_config_ranges[{2.0, 4.0}].set("layer_height", 0.1);
    set_object_taper(state, "tower", from(20));
    REQUIRE(state.notes.size() == 1);
    CHECK(state.notes[0] == "object 'tower': its height ranges no longer set the layer height");
    CHECK(tower->layer_config_ranges.size() == 1);
}

TEST_CASE("object list: layer heights", "[unit][taper]") {
    ProjectState state;
    load_project_into(state);
    add_tower(state);
    const auto listed = [&] { return list_objects(state).back().layer_heights; };
    CHECK_FALSE(listed().has_value());
    set_object_taper(state, "tower", from(20));
    REQUIRE(listed().has_value());
    CHECK(listed()->min == Approx(0.08).margin(1e-6));
    CHECK(listed()->max == Approx(0.2).margin(1e-6));
    CHECK(listed()->layers == 172);
    CHECK(listed()->applies == true);

    set_project(state, "initial_layer_print_height", "0.24");
    REQUIRE(listed().has_value());
    CHECK(listed()->applies == false);
    CHECK_FALSE(listed()->layers.has_value());

    set_project(state, "multi_nozzle_diameter_mode", "1");
    CHECK_FALSE(listed()->applies.has_value());
    CHECK_FALSE(listed()->layers.has_value());
}

TEST_CASE("notes when layer heights stop fitting", "[unit][taper]") {
    ProjectState state;
    load_project_into(state);
    const auto notes_after = [&](const std::function<void()>& change) {
        const auto before = snapshot_layer_heights(state);
        change();
        return layer_height_notes(before, state);
    };
    const auto one_note = [&](const std::function<void()>& change, const std::string& name, const std::string& text) {
        CAPTURE(text);
        const auto notes = notes_after(change);
        REQUIRE(notes.size() == 1);
        CHECK_THAT(notes[0], Contains("object '" + name + "': ") && Contains(text) &&
                                 Contains("; run object set-taper again"));
    };

    SECTION("a box") {
        Slic3r::ModelObject* tower = add_tower(state);
        SECTION("limits of another filament's nozzle") {
            set_project(state, "min_layer_height", "0.08,0.16,0.16,0.16");
            set_object_taper(state, "tower", from(20));
            state.set_tapers.clear();   // as after a reload
            one_note([&] { set_object_filament(state, "tower", 3); }, "tower",
                     "Bambu Studio will ignore its layer heights (the printer's layer height limits changed)");
        }
        SECTION("a layer height above the printer's maximum, lowered") {
            set_project(state, "layer_height", "0.3");
            set_object_taper(state, "tower", from(20));
            state.set_tapers.clear();
            one_note([&] { set_project(state, "layer_height", "0.2"); }, "tower",
                     "Bambu Studio will ignore its layer heights (its layer height changed)");
        }
        SECTION("settings and moves") {
            set_object_taper(state, "tower", from(20));
            state.set_tapers.clear();
            SECTION("first layer") {
                one_note([&] { set_project(state, "initial_layer_print_height", "0.24"); }, "tower",
                         "Bambu Studio will ignore its layer heights (the first layer height changed)");
            }
            SECTION("layer height") {
                one_note([&] { set_project(state, "layer_height", "0.16"); }, "tower",
                         "its layer heights still use the old layer height");
            }
            SECTION("limits") {
                one_note([&] { set_project(state, "min_layer_height", "0.1"); }, "tower",
                         "(the printer's layer height limits changed)");
            }
            SECTION("a lower minimum") {
                one_note([&] { set_project(state, "min_layer_height", "0.06"); }, "tower",
                         "made for another minimum layer height");
            }
            SECTION("several nozzle diameters: nothing to advise, set-taper refuses too") {
                const auto notes = notes_after([&] { set_project(state, "multi_nozzle_diameter_mode", "1"); });
                CHECK(notes == std::vector<std::string>{
                                   "object 'tower': the CLI can't tell whether Bambu Studio will use its layer heights "
                                   "while multi_nozzle_diameter_mode is on"});
            }
            SECTION("heights that didn't apply before either") {
                Slic3r::ModelInstance* inst = tower->instances.front();
                inst->set_offset(inst->get_offset() - Slic3r::Vec3d(0, 0, 5));
                tower->invalidate_bounding_box();
                CHECK(notes_after([&] { plate_drop_to_bed(state, PLATE); }).empty());
                CHECK(list_objects(state).back().layer_heights->applies == true);
            }
            SECTION("changes that don't matter") {
                CHECK(notes_after([&] { plate_center(state, PLATE); }).empty());
                CHECK(notes_after([&] { plate_arrange(state, PLATE); }).empty());
                CHECK(notes_after([&] { plate_drop_to_bed(state, PLATE); }).empty());
                CHECK(notes_after([&] { set_object_filament(state, "tower", 3); }).empty());
                CHECK(notes_after([&] { set_project(state, "wall_loops", "3"); }).empty());
            }
            SECTION("heights replaced or removed on purpose") {
                CHECK(notes_after([&] { set_object_taper(state, "tower", from(10)); }).empty());
                state.set_tapers.clear();
                CHECK(notes_after([&] { remove_object_taper(state, "tower"); }).empty());
                set_object_taper(state, "tower", from(10));
                state.set_tapers.clear();
                CHECK(notes_after([&] { remove_object(state, "tower"); }).empty());
            }
        }
    }
    SECTION("a tilted cone, turned") {
        add_tilted_cone(state);
        set_object_taper(state, "cone", from(20));
        state.set_tapers.clear();
        one_note([&] { object_auto_orient(state, "cone"); }, "cone",
                 "Bambu Studio will ignore its layer heights (the object's height changed)");
    }
}
