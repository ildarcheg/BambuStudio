// A text object must stay an editable text through every save, whatever other
// verbs do to the project in between.
#include <catch2/catch.hpp>

#include "io.hpp"
#include "project_ops.hpp"
#include "project_state.hpp"
#include "../test_helpers.hpp"

#include "libslic3r/Model.hpp"

#include <functional>
#include <string>

using namespace bambu_cli;

namespace {

const std::string PLATE = "Plate 01 test";
const std::string TEXT  = "Zo\xC3\xAB \"Z\" & <J>\nJos\xC3\xA9";
const std::string NAME  = "Zo\xC3\xAB \"Z\" & <J>";

const Slic3r::ModelObject* find_text(const ProjectState& state) {
    for (const auto* object : state.model.objects)
        if (object->volumes.size() == 1 && object->volumes.front()->is_text()) return object;
    return nullptr;
}

void check_same_text(const Slic3r::ModelObject* got, const Slic3r::ModelObject* want) {
    REQUIRE(got != nullptr);
    REQUIRE(want != nullptr);
    CHECK(got->name == want->name);
    const auto* a = got->volumes.front();
    const auto* b = want->volumes.front();
    CHECK(a->name == b->name);
    const auto& x = a->get_text_info();
    const auto& y = b->get_text_info();
    CHECK(x.m_text == y.m_text);
    CHECK(x.m_font_name == y.m_font_name);
    CHECK(x.m_font_version == y.m_font_version);
    CHECK(x.m_font_size == Approx(y.m_font_size));
    CHECK(x.m_thickness == Approx(y.m_thickness));
    CHECK(x.m_rotate_angle == Approx(y.m_rotate_angle));
    CHECK(x.m_text_gap == Approx(y.m_text_gap));
    CHECK(x.m_surface_type == y.m_surface_type);
    CHECK(x.text_configuration.style.prop.align == y.text_configuration.style.prop.align);
    CHECK(x.text_configuration.style.prop.line_gap.value_or(0) == y.text_configuration.style.prop.line_gap.value_or(0));
    CHECK(a->mesh().its.vertices.size() == b->mesh().its.vertices.size());
    // A re-centred mesh would jump at the first edit.
    CHECK((a->mesh().bounding_box().min - b->mesh().bounding_box().min).norm() < 1e-4);
    CHECK(a->get_matrix().isApprox(b->get_matrix(), 1e-9));
    const auto m = got->instances.front()->get_matrix(), n = want->instances.front()->get_matrix();
    CHECK((m.matrix() - n.matrix()).cwiseAbs().maxCoeff() < 1e-6);
    // The mirror as Bambu Studio will read it from this file. If the saved
    // matrix were an exact mirror, the axis or the scale would come out wrong.
    CHECK(m.linear().col(0).norm() - 1. == Approx(TEXT_MIRROR_SCALE - 1.).epsilon(0.01));
    const Slic3r::Geometry::Transformation read(m);
    CHECK(read.get_mirror().isApprox(Slic3r::Vec3d(-1., 1., 1.), 1e-9));
    CHECK(read.get_scaling_factor().isApprox(Slic3r::Vec3d(TEXT_MIRROR_SCALE, 1., 1.), 1e-7));
}

} // namespace

// The loader fills in filament 1 on the object; nothing may end up on the part,
// where it would beat the object's.
TEST_CASE("text object: a filament set after a reload is the one that prints", "[roundtrip][add_text]") {
    ProjectState made;
    REQUIRE(load_project(bambu_cli_test::local_reference_3mf_or_skip(), made).ok);
    AddTextParams p;
    p.plate     = PLATE;
    p.text      = "Mary";
    p.font_file = std::string(BAMBU_CLI_FONT_DIR) + "/HarmonyOS_Sans_SC_Regular.ttf";
    add_text_object(made, p);
    const std::string path = bambu_cli_test::fresh_temp_path("_filament.3mf");
    REQUIRE(save_project(made, path).ok);
    {
        ProjectState loaded;
        REQUIRE(load_project(path, loaded).ok);
        CHECK(find_text(loaded)->volumes.front()->extruder_id() == 1);
        REQUIRE(set_object_filament(loaded, "Text", 2).ok);
        REQUIRE(save_project(loaded, path).ok);
    }
    ProjectState again;
    REQUIRE(load_project(path, again).ok);
    CHECK(find_text(again)->volumes.front()->extruder_id() == 2);
}

TEST_CASE("text object: stays the same text through saves and other changes", "[roundtrip][add_text]") {
    const std::string reference = bambu_cli_test::local_reference_3mf_or_skip();
    REQUIRE_FALSE(reference.empty());

    ProjectState made;
    REQUIRE(load_project(reference, made).ok);
    AddTextParams p;
    p.plate              = PLATE;
    p.text               = TEXT;
    p.name               = NAME;
    p.font_file          = std::string(BAMBU_CLI_FONT_DIR) + "/HarmonyOS_Sans_SC_Regular.ttf";
    p.style.size_mm      = 10.83;
    p.style.thickness_mm = 0.8;
    p.style.char_gap_mm  = 0.5;
    p.style.line_gap_mm  = 1.;
    p.style.halign       = TextHAlign::Left;
    p.style.valign       = TextVAlign::Top;
    p.rotate_deg         = 45.;
    p.mirror             = true;
    add_text_object(made, p);
    const std::string first = bambu_cli_test::fresh_temp_path("_text1.3mf");
    REQUIRE(save_project(made, first).ok);

    const auto resave = [&](const std::function<void(ProjectState&)>& change) {
        ProjectState loaded;
        REQUIRE(load_project(first, loaded).ok);
        check_same_text(find_text(loaded), find_text(made));
        change(loaded);
        const std::string next = bambu_cli_test::fresh_temp_path("_text2.3mf");
        REQUIRE(save_project(loaded, next).ok);
        ProjectState again;
        REQUIRE(load_project(next, again).ok);
        check_same_text(find_text(again), find_text(made));
    };
    SECTION("nothing changed") { resave([](ProjectState&) {}); }
    SECTION("object settings") {
        resave([](ProjectState& s) {
            REQUIRE(config_set(s, NAME, "wall_loops", "3").ok);
            REQUIRE(config_set(s, NAME, "brim_type", "no_brim").ok);
        });
    }
    SECTION("filament") { resave([](ProjectState& s) { REQUIRE(set_object_filament(s, NAME, 2).ok); }); }
    SECTION("drop to bed") { resave([](ProjectState& s) { REQUIRE(plate_drop_to_bed(s, PLATE).ok); }); }
    SECTION("plate renamed") { resave([](ProjectState& s) { REQUIRE(rename_plate(s, PLATE, "Envelope").ok); }); }
    SECTION("another object added") {
        resave([](ProjectState& s) {
            REQUIRE(add_object_to_plate(s, PLATE, std::string(BAMBU_CLI_FIXTURE_STL_DIR) + "/cube.stl", "cube").ok);
        });
    }
}
