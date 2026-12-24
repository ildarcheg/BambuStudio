// The plate lock, and the verbs that must leave a text object a text.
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
#include <stdexcept>
#include <string>
#include <vector>

using namespace bambu_cli;
using Catch::Matchers::Contains;

namespace {

const std::string PLATE = "Plate 01 test";
const std::string CUBE  = std::string(BAMBU_CLI_FIXTURE_STL_DIR) + "/cube.stl";

void load_project_into(ProjectState& state) {
    const std::string path = bambu_cli_test::local_reference_3mf_or_skip();
    REQUIRE_FALSE(path.empty());
    REQUIRE(load_project(path, state).ok);
}

void add_name(ProjectState& state, const std::string& plate = PLATE) {
    AddTextParams p;
    p.plate              = plate;
    p.text               = "John & Mary";
    p.font_file          = std::string(BAMBU_CLI_FONT_DIR) + "/HarmonyOS_Sans_SC_Regular.ttf";
    p.name               = "Name";
    p.style.thickness_mm = 0.8;
    p.rotate_deg         = 45.;
    p.mirror             = true;
    add_text_object(state, p);
}

std::vector<Slic3r::Transform3d> poses(const ProjectState& state) {
    std::vector<Slic3r::Transform3d> out;
    for (const auto* object : state.model.objects)
        for (const auto* instance : object->instances) out.push_back(instance->get_matrix());
    return out;
}

} // namespace

TEST_CASE("split and merge refuse a text and leave it one", "[unit][plate_lock]") {
    ProjectState state;
    load_project_into(state);
    add_name(state);
    REQUIRE_THROWS_AS(split_object_to_parts(state, "Name"), InvalidStateError);
    REQUIRE_THROWS_WITH(split_object_to_parts(state, "Name"), Contains("text"));
    MergePartsParams merge;
    merge.parts = {"Name"};
    merge.into  = "Merged";
    REQUIRE_THROWS_AS(merge_object_parts(state, "Name", merge), InvalidStateError);
    REQUIRE_THROWS_WITH(merge_object_parts(state, "Name", merge), Contains("text"));
    REQUIRE(state.model.objects.back()->volumes.size() == 1);
    CHECK(state.model.objects.back()->volumes.front()->is_text());
    CHECK(state.model.objects.back()->volumes.front()->name == "Name");
}

TEST_CASE("plate lock: nothing rearranges a locked plate", "[unit][plate_lock]") {
    ProjectState state;
    load_project_into(state);
    REQUIRE(add_object_to_plate(state, PLATE, CUBE, "cube").ok);
    add_name(state);
    REQUIRE(plate_set_locked(state, PLATE, true).ok);
    CHECK(list_locked_plate_names(state) == std::vector<std::string>{PLATE});

    const auto before  = poses(state);
    const auto refused = [&](const char* what, const std::function<void()>& verb) {
        INFO(what);
        REQUIRE_THROWS_AS(verb(), InvalidStateError);
        REQUIRE_THROWS_WITH(verb(), Contains(PLATE) && Contains("plate unlock"));
        const auto after = poses(state);
        REQUIRE(after.size() == before.size());
        for (size_t i = 0; i < after.size(); ++i) CHECK(after[i].isApprox(before[i], 1e-12));
    };
    refused("center", [&] { plate_center(state, PLATE); });
    refused("arrange", [&] { plate_arrange(state, PLATE); });
    refused("auto-orient", [&] { plate_auto_orient(state, PLATE); });
    refused("object auto-orient", [&] { object_auto_orient(state, "cube"); });

    // Adding and dropping are deliberate and stay possible.
    CHECK(plate_drop_to_bed(state, PLATE).ok);
    CHECK(add_object_to_plate(state, PLATE, CUBE, "second").ok);
    REQUIRE_NOTHROW(add_name(state));

    REQUIRE(plate_set_locked(state, PLATE, false).ok);
    CHECK(list_locked_plate_names(state).empty());
    CHECK(plate_center(state, PLATE).ok);
    CHECK(object_auto_orient(state, "cube").ok);
}

TEST_CASE("plate lock: other plates are unaffected", "[unit][plate_lock]") {
    ProjectState state;
    load_project_into(state);
    REQUIRE(add_plate(state, "Second").ok);
    REQUIRE(add_object_to_plate(state, "Second", CUBE, "free").ok);
    REQUIRE(add_object_to_plate(state, PLATE, CUBE, "both").ok);
    REQUIRE(add_object_to_plate(state, "Second", CUBE, "both").ok);
    REQUIRE(plate_set_locked(state, PLATE, true).ok);
    CHECK(plate_center(state, "Second").ok);
    CHECK(object_auto_orient(state, "free").ok);
    // One copy on the locked plate is enough to refuse, before any is turned.
    const auto before = poses(state);
    REQUIRE_THROWS_AS(object_auto_orient(state, "both"), InvalidStateError);
    const auto after = poses(state);
    for (size_t i = 0; i < after.size(); ++i) CHECK(after[i].isApprox(before[i], 1e-12));
}

TEST_CASE("plate lock: unknown plate", "[unit][plate_lock]") {
    ProjectState state;
    load_project_into(state);
    REQUIRE_THROWS_AS(plate_set_locked(state, "No such plate", true), std::out_of_range);
}

TEST_CASE("plate lock: survives a save, for the right plate", "[roundtrip][plate_lock]") {
    ProjectState state;
    load_project_into(state);
    REQUIRE(add_plate(state, "Second").ok);
    REQUIRE(plate_set_locked(state, "Second", true).ok);
    const std::string path = bambu_cli_test::fresh_temp_path("_locked.3mf");
    REQUIRE(save_project(state, path).ok);
    ProjectState again;
    REQUIRE(load_project(path, again).ok);
    CHECK(list_locked_plate_names(again) == std::vector<std::string>{"Second"});
}

TEST_CASE("plate.lock and plate.unlock manifest ops", "[unit][plate_lock][project_apply]") {
    ProjectState state;
    load_project_into(state);
    const HandlerRegistry registry;
    registry.lookup("plate.lock").fn(state, {{"op", "plate.lock"}, {"plate", PLATE}});
    CHECK(list_locked_plate_names(state).size() == 1);
    registry.lookup("plate.unlock").fn(state, {{"op", "plate.unlock"}, {"plate", PLATE}});
    CHECK(list_locked_plate_names(state).empty());
    REQUIRE_THROWS_AS(registry.lookup("plate.lock").fn(state, {{"op", "plate.lock"}}), ManifestFieldError);
    REQUIRE_THROWS_AS(registry.lookup("plate.lock").fn(state, {{"op", "plate.lock"}, {"plate", PLATE}, {"x", 1}}),
                      ManifestFieldError);
}
