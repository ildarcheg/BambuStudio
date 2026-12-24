// Slopes in `project apply`: the fields, and the re-check after the last step.
#include <catch2/catch.hpp>

#include "apply_helpers.hpp"
#include "commands/project_apply_internal.hpp"
#include "exceptions.hpp"
#include "io.hpp"
#include "project_ops.hpp"
#include "project_state.hpp"
#include "unit_helpers.hpp"
#include "../test_helpers.hpp"

#include "libslic3r/Model.hpp"

#include <nlohmann/json.hpp>

#include <string>
#include <vector>

using namespace bambu_cli;
using Catch::Matchers::Contains;
using nlohmann::json;

namespace {

const std::string PLATE = "Plate 01 test";

void load_project_into(ProjectState& state) {
    const std::string path = bambu_cli_test::local_reference_3mf_or_skip();
    REQUIRE_FALSE(path.empty());
    REQUIRE(load_project(path, state).ok);
}

// Runs one step as run_apply does, with the step number stamped on its slopes.
void run(ProjectState& state, int number, const json& step) {
    static const HandlerRegistry registry;
    const std::string op = step["op"];
    registry.lookup(op).fn(state, step);
    for (SetTaper& t : state.set_tapers)
        if (t.step_index == 0) {
            t.step_index = number;
            t.op         = op;
        }
}

json add_box(const json& taper) {
    static const std::string stl = bambu_cli_unit::write_box_stl("tower", 0, 0, 0, 20, 20, 30);
    json step = {{"op", "object.add"}, {"plate", PLATE}, {"stl", stl}, {"name", "tower"}};
    if (!taper.is_null()) step["taper"] = taper;
    return step;
}

const json FROM_20 = {{"from", 20}};

} // namespace

TEST_CASE("taper: shape errors throw ManifestFieldError", "[unit][taper][project_apply]") {
    ProjectState state;
    load_project_into(state);
    for (const json& taper : {json(20), json::array(), json("20"), json::object(), json({{"from", "20"}}),
                              json({{"from", 20}, {"foo", 1}}), json({{"from", 20}, {"to", true}}),
                              json({{"from", 20}, {"step", nullptr}})}) {
        CAPTURE(taper.dump());
        CHECK_THROWS_AS(run(state, 1, add_box(taper)), ManifestFieldError);
        CHECK_THROWS_AS(run(state, 1, {{"op", "object.set-taper"}, {"name", "tower"}, {"taper", taper}}),
                        ManifestFieldError);
    }
    for (const json& step : {json({{"op", "object.set-taper"}, {"name", "tower"}}),
                             json({{"op", "object.set-taper"}, {"taper", FROM_20}}),
                             json({{"op", "object.set-taper"}, {"name", "tower"}, {"from", 20}}),
                             json({{"op", "object.remove-taper"}}),
                             json({{"op", "object.remove-taper"}, {"name", "tower"}, {"taper", FROM_20}})}) {
        CAPTURE(step.dump());
        CHECK_THROWS_AS(run(state, 1, step), ManifestFieldError);
    }
    CHECK(state.model.objects.empty());
}

TEST_CASE("object.add with a taper stores what set-taper stores", "[unit][taper][project_apply]") {
    const json taper = {{"from", 20}, {"to", 24}, {"step", 0.002}, {"min", 0.1}};
    ProjectState by_op, direct;
    load_project_into(by_op);
    load_project_into(direct);
    json step     = add_box(taper);
    step["count"] = 2;
    run(by_op, 1, step);

    run(direct, 1, add_box(nullptr));
    TaperParams p;
    p.from = 20;
    p.to   = 24;
    p.step = 0.002;
    p.min  = 0.1;
    set_object_taper(direct, "tower", p);

    REQUIRE(by_op.model.objects.size() == 2);
    CHECK(by_op.set_tapers.size() == 2);
    const std::vector<double> want = direct.model.objects.back()->layer_height_profile.get();
    REQUIRE_FALSE(want.empty());
    for (const auto* object : by_op.model.objects) CHECK(object->layer_height_profile.get() == want);
}

TEST_CASE("recheck_tapers", "[unit][taper][project_apply]") {
    ProjectState state;
    load_project_into(state);
    const auto fails = [&](int step, const std::string& op, const std::string& text) {
        CAPTURE(text);
        try {
            recheck_tapers(state);
            FAIL("not refused");
        } catch (const TaperRecheckError& e) {
            CHECK(e.step_index() == step);
            CHECK(e.op() == op);
            CHECK_THAT(e.what(), Contains(text) && Contains("re-checked after the last step"));
        }
    };
    const json set    = {{"op", "object.set-taper"}, {"name", "tower"}, {"taper", FROM_20}};
    const auto config = [](const std::string& key, const std::string& value) {
        return json({{"op", "config.set"}, {"key", key}, {"value", value}});
    };

    SECTION("a tilted cone, turned: the height is read afresh") {
        const std::string cone = bambu_cli_unit::write_cone_stl("cone", 10, 30);
        run(state, 1, {{"op", "object.add"}, {"plate", PLATE}, {"stl", cone}, {"name", "cone"},
                       {"translate", {{"x", 128}, {"y", 128}}}, {"rotate", {{"x", 30}}}});
        run(state, 2, {{"op", "plate.drop-to-bed"}, {"plate", PLATE}});
        run(state, 3, {{"op", "object.set-taper"}, {"name", "cone"}, {"taper", FROM_20}});
        CHECK_NOTHROW(recheck_tapers(state));
        run(state, 4, {{"op", "object.auto-orient"}, {"name", "cone"}});
        fails(3, "object.set-taper", "object 'cone': Bambu Studio will ignore its layer heights (the object's height changed)");
    }
    SECTION("settings changed after the slope") {
        run(state, 1, add_box(FROM_20));
        SECTION("first layer") {
            run(state, 2, config("initial_layer_print_height", "0.24"));
            fails(1, "object.add", "the first layer height changed");
            run(state, 3, set);   // set again after the change: fine
            CHECK_NOTHROW(recheck_tapers(state));
            REQUIRE(state.set_tapers.size() == 1);
            CHECK(state.set_tapers[0].step_index == 3);
        }
        SECTION("layer height") {
            run(state, 2, config("layer_height", "0.16"));
            fails(1, "object.add", "old layer height");
        }
        SECTION("several nozzle diameters") {
            run(state, 2, config("multi_nozzle_diameter_mode", "1"));
            fails(1, "object.add", "the CLI can't tell whether Bambu Studio will use its layer heights");
        }
    }
    SECTION("the earliest step is reported") {
        run(state, 1, add_box(FROM_20));
        run(state, 2, add_box(FROM_20));
        run(state, 3, config("layer_height", "0.16"));
        fails(1, "object.add", "old layer height");
    }
    SECTION("the slope or its object is gone") {
        run(state, 1, add_box(FROM_20));
        const bool object = GENERATE(false, true);
        run(state, 2, {{"op", object ? "object.remove" : "object.remove-taper"}, {"name", "tower"}});
        run(state, 3, config("layer_height", "0.16"));
        CHECK_NOTHROW(recheck_tapers(state));
        CHECK(state.set_tapers.empty());
    }
    SECTION("steps that don't matter") {
        run(state, 1, add_box(FROM_20));
        run(state, 2, {{"op", "plate.center"}, {"plate", PLATE}});
        run(state, 3, {{"op", "plate.arrange"}, {"plate", PLATE}});
        run(state, 4, {{"op", "plate.drop-to-bed"}, {"plate", PLATE}});
        run(state, 5, {{"op", "plate.lock"}, {"plate", PLATE}});
        run(state, 6, config("wall_loops", "3"));
        CHECK_NOTHROW(recheck_tapers(state));
        CHECK(state.set_tapers.size() == 1);
    }
}
