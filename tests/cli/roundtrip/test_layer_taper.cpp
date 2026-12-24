// Variable layer heights through save and load.
#include <catch2/catch.hpp>

#include "io.hpp"
#include "layer_taper.hpp"
#include "project_ops.hpp"
#include "project_state.hpp"
#include "../test_helpers.hpp"
#include "../unit/unit_helpers.hpp"

#include "libslic3r/Model.hpp"

#include <map>
#include <string>
#include <vector>

using namespace bambu_cli;

namespace {

std::map<std::string, const Slic3r::ModelObject*> by_name(const ProjectState& state) {
    std::map<std::string, const Slic3r::ModelObject*> out;
    for (const auto* object : state.model.objects) out[object->name] = object;
    return out;
}

} // namespace

TEST_CASE("taper: heights survive save and load", "[roundtrip][taper]") {
    const std::string plate = "Plate 01 test";
    const std::string first = bambu_cli_test::fresh_temp_path("_taper1.3mf");
    const std::string second = bambu_cli_test::fresh_temp_path("_taper2.3mf");
    std::vector<double> want;
    {
        ProjectState state;
        REQUIRE(load_project(bambu_cli_test::local_reference_3mf_or_skip(), state).ok);
        const std::string stl = bambu_cli_unit::write_box_stl("box", 0, 0, 0, 20, 20, 30);
        for (const char* name : {"a", "tower", "b"}) REQUIRE(add_object_to_plate(state, plate, stl, name).ok);
        TaperParams p;
        p.from = 20;
        set_object_taper(state, "tower", p);
        want = by_name(state)["tower"]->layer_height_profile.get();
        REQUIRE(want.size() > 4);
        REQUIRE(save_project(state, first).ok);
    }
    const auto check = [&](const ProjectState& state) {
        auto objects = by_name(state);
        REQUIRE(objects.count("tower") == 1);
        CHECK(objects["tower"]->layer_height_profile.get() == want);   // exactly: they are stored with 6 decimals
        const auto facts = layer_height_facts(*objects["tower"], state.project_config);
        REQUIRE(facts);
        CHECK(facts->applies == true);
        for (const auto& [name, object] : objects)
            if (name != "tower") CHECK(object->layer_height_profile.empty());
    };
    {
        ProjectState state;
        REQUIRE(load_project(first, state).ok);
        check(state);
        REQUIRE(remove_object(state, "a").ok);   // the file numbers heights by the object's place in the project
        REQUIRE(save_project(state, second).ok);
    }
    ProjectState state;
    REQUIRE(load_project(second, state).ok);
    REQUIRE(state.model.objects.size() == 2);
    check(state);
}
