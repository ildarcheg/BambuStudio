// add_text_object: a native text object on a plate.
#include <catch2/catch.hpp>

#include "exceptions.hpp"
#include "project_ops.hpp"
#include "project_state.hpp"
#include "text_layout.hpp"
#include "unit_helpers.hpp"
#include "../test_helpers.hpp"
#include "io.hpp"

#include "libslic3r/Model.hpp"

#include <boost/nowide/fstream.hpp>

#include <functional>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

using namespace bambu_cli;
using Slic3r::Vec3d;

namespace {

const std::string PLATE = "Plate 01 test";

// 256 x 256 mm bed, one empty plate, four filaments.
void load_project_into(ProjectState& state) {
    const std::string path = bambu_cli_test::local_reference_3mf_or_skip();
    REQUIRE_FALSE(path.empty());
    REQUIRE(load_project(path, state).ok);
}

AddTextParams name_params() {
    AddTextParams p;
    p.plate              = PLATE;
    p.text               = "John & Mary";
    p.font_file          = std::string(BAMBU_CLI_FONT_DIR) + "/HarmonyOS_Sans_SC_Regular.ttf";
    p.name               = "Name";
    p.style.size_mm      = 11.;
    p.style.thickness_mm = 0.8;
    return p;
}

} // namespace

TEST_CASE("add_text_object: one object with one editable part, placed by its anchor", "[unit][add_text]") {
    ProjectState state;
    load_project_into(state);
    const size_t before = state.model.objects.size();

    AddTextParams p = name_params();
    p.rotate_deg    = 45.;
    p.mirror        = true;
    const AddedText added = add_text_object(state, p);

    REQUIRE(state.model.objects.size() == before + 1);
    const auto* object = state.model.objects.back();
    CHECK(object->name == "Name");
    REQUIRE(object->volumes.size() == 1);
    REQUIRE(object->instances.size() == 1);
    const auto* part = object->volumes.front();
    CHECK(part->name == "Name");
    CHECK(part->is_text());
    CHECK(part->is_model_part());
    CHECK(part->get_text_info().m_text == "John & Mary");
    CHECK(part->get_text_info().m_rotate_angle == Approx(45.f));

    // The mesh keeps the anchor as its origin and is not mirrored; all of the
    // placing is in the instance.
    CHECK(part->get_matrix().isApprox(Slic3r::Transform3d::Identity(), 1e-12));
    CHECK(part->mesh().bounding_box().min.z() == Approx(-0.015).margin(1e-5));
    CHECK(Slic3r::TriangleMesh(part->mesh()).volume() > 0.f);
    const auto want = text_instance_transformation(Vec3d(128., 128., 0.015), 45., true);
    const auto got = object->instances.front()->get_matrix();
    CHECK((got.matrix() - want.get_matrix().matrix()).cwiseAbs().maxCoeff() < 1e-6);
    // Not an exact mirror, or Bambu Studio damages the text at the first edit
    // (test_text_edit_replay.cpp).
    CHECK(got.linear().col(0).norm() - 1. == Approx(TEXT_MIRROR_SCALE - 1.).epsilon(0.01));
    CHECK(got.linear().determinant() < 0.);
    CHECK(object->instance_bounding_box(0).min.z() == Approx(0.).margin(1e-6));

    CHECK(added.name == "Name");
    CHECK(added.face == "HarmonyOS Sans SC");
    CHECK(added.size_mm == Approx(11.));
    CHECK(added.anchor.x() == Approx(128.));
    CHECK(added.anchor.y() == Approx(128.));
    CHECK(added.width_mm == Approx(part->mesh().bounding_box().size().x()));
    CHECK(added.height_mm == Approx(part->mesh().bounding_box().size().y()));
    CHECK(added.cap_height_mm > 5.);
    CHECK(added.bbox.min.z() == Approx(0.).margin(1e-6));
    CHECK(added.bbox.max.z() == Approx(0.8).margin(1e-5));
    CHECK(added.bbox.min.x() == Approx(object->instance_bounding_box(0).min.x()).margin(1e-6));

    const auto listed = list_objects(state, PLATE);
    REQUIRE(listed.size() == before + 1);
}

TEST_CASE("add_text_object: --at is where the anchor goes, on any plate", "[unit][add_text]") {
    ProjectState state;
    load_project_into(state);
    REQUIRE(add_plate(state, "Second").ok);

    AddTextParams p = name_params();
    p.plate  = "Second";
    p.has_at = true;
    p.at_x   = 100.;
    p.at_y   = 60.;
    const AddedText added  = add_text_object(state, p);
    const Vec3d     origin = plate_world_origin(2, 2, 256., 256.);
    const Vec3d     offset = state.model.objects.back()->instances.front()->get_offset();
    CHECK(offset.x() == Approx(origin.x() + 100.));
    CHECK(offset.y() == Approx(origin.y() + 60.));
    CHECK(added.anchor.x() == Approx(100.));
    CHECK(added.anchor.y() == Approx(60.));
    CHECK(added.bbox.min.x() > 0.);
    CHECK(added.bbox.max.x() < 256.);
    CHECK(list_objects(state, "Second").size() == 1);
    CHECK(list_objects(state, PLATE).empty());
}

// A part's filament beats its object's. The tool stamps one on the part, which
// would make `object set-filament` do nothing.
TEST_CASE("add_text_object: the filament belongs to the object", "[unit][add_text]") {
    ProjectState state;
    load_project_into(state);
    add_text_object(state, name_params());
    auto* object = state.model.objects.back();
    CHECK_FALSE(object->config.has("extruder"));
    CHECK_FALSE(object->volumes.front()->config.has("extruder"));
    REQUIRE(set_object_filament(state, "Name", 2).ok);
    CHECK(object->volumes.front()->extruder_id() == 2);

    AddTextParams p = name_params();
    p.name     = "Other";
    p.filament = 3;
    add_text_object(state, p);
    CHECK(state.model.objects.back()->volumes.front()->extruder_id() == 3);
}

TEST_CASE("add_text_object: size from the capital height or from a box", "[unit][add_text]") {
    ProjectState state;
    load_project_into(state);
    AddTextParams p = name_params();
    p.size_by       = AddTextParams::SizeBy::CapHeight;
    p.cap_height_mm = 9.;
    const AddedText by_cap = add_text_object(state, p);
    CHECK(by_cap.cap_height_mm <= 9.);
    CHECK(by_cap.cap_height_mm > 8.9);

    p.size_by  = AddTextParams::SizeBy::Box;
    p.box_w_mm = 60.;
    p.box_h_mm = 20.;
    p.rotate_deg = 45.;   // the box is measured along the text, not the plate
    const AddedText by_box = add_text_object(state, p);
    CHECK(by_box.width_mm <= 60.);
    CHECK(by_box.width_mm > 59.5);
    CHECK(by_box.height_mm <= 20.);
    CHECK(state.model.objects.back()->volumes.front()->get_text_info().m_font_size == Approx(by_box.size_mm));
}

TEST_CASE("add_text_object: line ends from Windows are one line break", "[unit][add_text]") {
    ProjectState state;
    load_project_into(state);
    AddTextParams p = name_params();
    p.text          = "John &\r\nMary";
    CHECK(add_text_object(state, p).text == "John &\nMary");
}

// Both make a file that looks right and changes at the first edit.
TEST_CASE("add_text_object: a note for bold", "[unit][add_text]") {
    ProjectState state;
    load_project_into(state);
    AddTextParams p       = name_params();
    const size_t  regular = add_text_object(state, p).notes.size();
    p.style.bold = true;
    const AddedText bold = add_text_object(state, p);
    REQUIRE(bold.notes.size() == regular + 1);
    CHECK_THAT(bold.notes.back(), Catch::Matchers::Contains("bold"));
}

TEST_CASE("add_text_object: a note for a font this computer lacks", "[unit][add_text]") {
    // A real font under a family name nobody has installed.
    boost::nowide::ifstream in(std::string(BAMBU_CLI_FONT_DIR) + "/NotoSansThai-Regular.ttf", std::ios::binary);
    std::string data{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    const auto  utf16 = [](const std::string& s) {
        std::string out;
        for (char c : s) { out += '\0'; out += c; }
        return out;
    };
    const std::string old_name = utf16("Noto Sans Thai"), new_name = utf16("Qzxv Sans Thai");
    size_t            renamed  = 0;
    for (size_t pos = 0; (pos = data.find(old_name, pos)) != std::string::npos; ++renamed)
        data.replace(pos, old_name.size(), new_name);
    REQUIRE(renamed > 0);
    const std::string path = bambu_cli_test::fresh_temp_path("_unknown.ttf");
    boost::nowide::ofstream(path, std::ios::binary) << data;

    ProjectState state;
    load_project_into(state);
    AddTextParams p = name_params();
    p.font_file     = path;
    p.text          = "\xE0\xB8\x81";
    const AddedText added = add_text_object(state, p);
    REQUIRE(added.face == "Qzxv Sans Thai");
#ifdef _WIN32
    CHECK(added.font_installed == false);
    REQUIRE(added.notes.size() == 1);
    CHECK_THAT(added.notes.front(), Catch::Matchers::Contains("Qzxv Sans Thai"));
#else
    CHECK_FALSE(added.font_installed.has_value());
    CHECK(added.notes.empty());
#endif
}

TEST_CASE("add_text_object: an empty name falls back to Text", "[unit][add_text]") {
    ProjectState state;
    load_project_into(state);
    AddTextParams p = name_params();
    p.name          = "";
    CHECK(add_text_object(state, p).name == "Text");
    CHECK(state.model.objects.back()->name == "Text");
}

TEST_CASE("add_text_object: a font without a capital H", "[unit][add_text]") {
    ProjectState state;
    load_project_into(state);
    AddTextParams p = name_params();
    p.font_file     = std::string(BAMBU_CLI_FONT_DIR) + "/NotoSansThai-Regular.ttf";
    p.text          = "\xE0\xB8\x81";
    CHECK_FALSE(add_text_object(state, p).cap_height_mm.has_value());
    p.size_by       = AddTextParams::SizeBy::CapHeight;
    p.cap_height_mm = 9.;
    REQUIRE_THROWS_AS(add_text_object(state, p), BadConfigError);
    REQUIRE_THROWS_WITH(add_text_object(state, p), Catch::Matchers::Contains("U+0048"));
}

TEST_CASE("add_text_object: a refusal leaves the project as it was", "[unit][add_text]") {
    ProjectState state;
    load_project_into(state);
    const size_t objects = state.model.objects.size();
    const size_t on_plate = list_objects(state, PLATE).size();

    const auto refused = [&](const char* what, const std::function<void(AddTextParams&)>& change) {
        INFO(what);
        AddTextParams p = name_params();
        change(p);
        REQUIRE_THROWS_AS(add_text_object(state, p), std::invalid_argument);
        CHECK(state.model.objects.size() == objects);
        CHECK(list_objects(state, PLATE).size() == on_plate);
    };
    refused("empty text", [](AddTextParams& p) { p.text = ""; });
    refused("blank text", [](AddTextParams& p) { p.text = " \r\n  "; });
    refused("no font", [](AddTextParams& p) { p.font_file = ""; });
    refused("two fonts", [](AddTextParams& p) { p.font = "Arial"; });
    refused("size too small", [](AddTextParams& p) { p.style.size_mm = 0.5; });
    refused("size too large", [](AddTextParams& p) { p.style.size_mm = 1001.; });
    refused("no thickness", [](AddTextParams& p) { p.style.thickness_mm = 0.; });
    refused("angle", [](AddTextParams& p) { p.rotate_deg = 181.; });
    refused("letters too close", [](AddTextParams& p) { p.style.char_gap_mm = -21.; });
    refused("letters too far apart", [](AddTextParams& p) { p.style.char_gap_mm = 201.; });
    refused("lines in reverse order", [](AddTextParams& p) { p.style.line_gap_mm = -20.; });
    refused("filament", [](AddTextParams& p) { p.filament = 99; });
    refused("box", [](AddTextParams& p) { p.size_by = AddTextParams::SizeBy::Box; p.box_w_mm = 60.; });
    refused("capital height", [](AddTextParams& p) { p.size_by = AddTextParams::SizeBy::CapHeight; });

    AddTextParams p = name_params();
    p.plate         = "No such plate";
    REQUIRE_THROWS_AS(add_text_object(state, p), std::out_of_range);
    p               = name_params();
    p.text          = "John \xE0\xB8\x81";
    REQUIRE_THROWS_AS(add_text_object(state, p), BadConfigError);
    p               = name_params();
    p.style.size_mm = 200.;
    REQUIRE_THROWS_AS(add_text_object(state, p), PlacementFailure);
    CHECK(state.model.objects.size() == objects);
    CHECK(list_objects(state, PLATE).size() == on_plate);
}

// The real, turned letters count: a long text that is off the plate along X
// can be on it when it runs along the diagonal.
TEST_CASE("add_text_object: the off-plate check uses the turned letters", "[unit][add_text]") {
    ProjectState state;
    load_project_into(state);
    AddTextParams p = name_params();
    p.size_by       = AddTextParams::SizeBy::Box;
    p.box_w_mm      = 290.;
    p.box_h_mm      = 60.;
    REQUIRE_THROWS_AS(add_text_object(state, p), PlacementFailure);
    p.rotate_deg = 45.;
    REQUIRE_NOTHROW(add_text_object(state, p));
}
