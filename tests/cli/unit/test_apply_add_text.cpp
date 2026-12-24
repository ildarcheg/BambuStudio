// The manifest op object.add-text: the same object as the verb makes.
#include <catch2/catch.hpp>

#include "commands/project_apply_internal.hpp"
#include "exceptions.hpp"
#include "io.hpp"
#include "project_ops.hpp"
#include "project_state.hpp"
#include "../test_helpers.hpp"

#include "libslic3r/Model.hpp"

#include <nlohmann/json.hpp>

#include <functional>
#include <string>

using namespace bambu_cli;
using nlohmann::json;

namespace {

const std::string PLATE = "Plate 01 test";
const std::string FONT  = std::string(BAMBU_CLI_FONT_DIR) + "/HarmonyOS_Sans_SC_Regular.ttf";

void load_project_into(ProjectState& state) {
    const std::string path = bambu_cli_test::local_reference_3mf_or_skip();
    REQUIRE_FALSE(path.empty());
    REQUIRE(load_project(path, state).ok);
}

json full_step() {
    return {{"op", "object.add-text"}, {"plate", PLATE}, {"text", "John &\nMary"}, {"font_file", FONT},
            {"size", 11}, {"thickness", 0.8}, {"at", {120, 130.5}}, {"rotate", 45}, {"mirror", true},
            {"align", "left"}, {"valign", "top"}, {"char_gap", 0.5}, {"line_gap", 1}, {"bold", true},
            {"italic", true}, {"name", "Name"}, {"filament", 2}};
}

void run(ProjectState& state, const json& step) {
    static const HandlerRegistry registry;
    registry.lookup("object.add-text").fn(state, step);
}

} // namespace

TEST_CASE("object.add-text: every field reaches the object", "[unit][add_text][project_apply]") {
    ProjectState by_op, direct;
    load_project_into(by_op);
    load_project_into(direct);
    run(by_op, full_step());

    AddTextParams p;
    p.plate              = PLATE;
    p.text               = "John &\nMary";
    p.font_file          = FONT;
    p.name               = "Name";
    p.style.size_mm      = 11.;
    p.style.thickness_mm = 0.8;
    p.style.char_gap_mm  = 0.5;
    p.style.line_gap_mm  = 1.;
    p.style.bold = p.style.italic = true;
    p.style.halign = TextHAlign::Left;
    p.style.valign = TextVAlign::Top;
    p.has_at = true;
    p.at_x   = 120.;
    p.at_y   = 130.5;
    p.rotate_deg = 45.;
    p.mirror     = true;
    p.filament   = 2;
    add_text_object(direct, p);

    const auto* a = by_op.model.objects.back();
    const auto* b = direct.model.objects.back();
    CHECK(a->name == b->name);
    CHECK(a->volumes.front()->get_text_info().m_text == b->volumes.front()->get_text_info().m_text);
    CHECK(a->volumes.front()->mesh().its.vertices == b->volumes.front()->mesh().its.vertices);
    CHECK(a->instances.front()->get_matrix().isApprox(b->instances.front()->get_matrix(), 1e-12));
    CHECK(a->volumes.front()->extruder_id() == 2);
}

TEST_CASE("object.add-text: fit and cap_height", "[unit][add_text][project_apply]") {
    ProjectState state;
    load_project_into(state);
    json step = full_step();
    step.erase("size");
    step["fit"] = {60, 20};
    run(state, step);
    const auto box = state.model.objects.back()->volumes.front()->mesh().bounding_box().size();
    CHECK(box.x() <= 60.);
    CHECK(box.y() <= 20.);
    step.erase("fit");
    step["cap_height"] = 9;
    REQUIRE_NOTHROW(run(state, step));
}

// JSON has its own escapes; a backslash that is still there is meant.
TEST_CASE("object.add-text: a backslash in the text is not translated again", "[unit][add_text][project_apply]") {
    ProjectState state;
    load_project_into(state);
    json step    = full_step();
    step["text"] = "a\\nb";
    run(state, step);
    CHECK(state.model.objects.back()->volumes.front()->get_text_info().m_text == "a\\nb");
}

TEST_CASE("object.add-text: schema errors", "[unit][add_text][project_apply]") {
    ProjectState state;
    load_project_into(state);
    const size_t objects = state.model.objects.size();
    const auto   refused = [&](const char* what, const std::function<void(json&)>& change) {
        INFO(what);
        json step = full_step();
        change(step);
        REQUIRE_THROWS_AS(run(state, step), ManifestFieldError);
        CHECK(state.model.objects.size() == objects);
    };
    refused("unknown field", [](json& s) { s["colour"] = "red"; });
    refused("no plate", [](json& s) { s.erase("plate"); });
    refused("no text", [](json& s) { s.erase("text"); });
    refused("no thickness", [](json& s) { s.erase("thickness"); });
    refused("no size", [](json& s) { s.erase("size"); });
    refused("two sizes", [](json& s) { s["cap_height"] = 9; });
    refused("size as text", [](json& s) { s["size"] = "11"; });
    refused("no font", [](json& s) { s.erase("font_file"); });
    refused("two fonts", [](json& s) { s["font"] = "Arial"; });
    refused("at with one number", [](json& s) { s["at"] = {1}; });
    refused("at with three numbers", [](json& s) { s["at"] = {1, 2, 3}; });
    refused("at as object", [](json& s) { s["at"] = {{"x", 1}, {"y", 2}}; });
    refused("fit with one number", [](json& s) { s.erase("size"); s["fit"] = {60}; });
    refused("mirror as number", [](json& s) { s["mirror"] = 1; });
    refused("align", [](json& s) { s["align"] = "middle"; });
    refused("valign", [](json& s) { s["valign"] = 1; });
    refused("filament", [](json& s) { s["filament"] = 0; });
}
