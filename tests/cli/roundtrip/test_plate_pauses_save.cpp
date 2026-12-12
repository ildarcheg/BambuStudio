// Plate pauses through save_project / load_project (plan
// 2026-12-11-plate-pause-at-layer): pauses added by add_pauses survive a
// save + reload next to injected custom / template / color-change items,
// with their z, type and the plate entry's mode intact.
#include "../test_helpers.hpp"

#include "io.hpp"
#include "project_ops.hpp"

#include <libslic3r/CustomGCode.hpp>

#include <catch2/catch.hpp>
#include <boost/filesystem.hpp>

#include <string>
#include <vector>

namespace fs = boost::filesystem;
using namespace bambu_cli_test;
namespace CG = Slic3r::CustomGCode;

namespace {

const std::string P1 = "Plate 01 test";

std::string cube_stl() { return canonical_committed_stl_dir() + "/cube.stl"; }

void load_with_cube(bambu_cli::ProjectState& s) {
    auto lr = bambu_cli::load_project(canonical_committed_3mf(), s);
    INFO("load_project: " << lr.error_message);
    REQUIRE(lr.ok);
    REQUIRE(bambu_cli::add_object_to_plate(s, P1, cube_stl(), "cube").ok);
}

void save_and_reload(const bambu_cli::ProjectState& s, const std::string& path,
                     bambu_cli::ProjectState& out) {
    auto sr = bambu_cli::save_project(s, path);
    INFO("save_project: " << sr.error_message);
    REQUIRE(sr.ok);
    auto lr = bambu_cli::load_project(path, out);
    INFO("load_project: " << lr.error_message);
    REQUIRE(lr.ok);
}

} // namespace

TEST_CASE("roundtrip: added pauses survive save + reload alongside other items",
          "[roundtrip][pause]") {
    bambu_cli::ProjectState s;
    load_with_cube(s);
    auto& info = s.model.plates_custom_gcodes[0];
    info.mode = CG::MultiAsSingle;
    info.gcodes.push_back({1.0, CG::Custom, 1, "", "M117 hello"});
    info.gcodes.push_back({1.4, CG::Template, 1, "", ""});
    info.gcodes.push_back({5.0, CG::ColorChange, 2, "#FF0000", ""});

    auto added = bambu_cli::add_pauses(s, P1, {13}, {3.0});
    REQUIRE(added.size() == 2);

    const std::string path = fresh_temp_path("_pauses_rt.3mf");
    bambu_cli::ProjectState r;
    save_and_reload(s, path, r);

    auto it = r.model.plates_custom_gcodes.find(0);
    REQUIRE(it != r.model.plates_custom_gcodes.end());
    CHECK(it->second.mode == CG::MultiAsSingle);
    const auto& g = it->second.gcodes;
    REQUIRE(g.size() == 5);
    CHECK(g[0].type == CG::Custom);
    CHECK(g[0].print_z == Approx(1.0).margin(1e-9));
    CHECK(g[0].extra == "M117 hello");
    CHECK(g[1].type == CG::Template);
    CHECK(g[1].print_z == Approx(1.4).margin(1e-9));
    CHECK(g[2].type == CG::PausePrint);
    CHECK(g[2].print_z == Approx(2.6).margin(1e-9));
    CHECK(g[2].extruder == 1);
    CHECK(g[3].type == CG::PausePrint);
    CHECK(g[3].print_z == Approx(3.0).margin(1e-9));
    CHECK(g[4].type == CG::ColorChange);
    CHECK(g[4].print_z == Approx(5.0).margin(1e-9));
    CHECK(g[4].color == "#FF0000");

    // The reloaded pauses still list as on-grid and removable by layer.
    auto listed = bambu_cli::list_pauses(r, P1);
    REQUIRE(listed.size() == 1);
    CHECK(listed[0].pause_count == 2);
    for (const auto& item : listed[0].items)
        if (item.type == "pause") CHECK(item.status == "ok");
    REQUIRE(bambu_cli::remove_pauses(r, P1, {13}, {}, false).size() == 1);
    CHECK(bambu_cli::project_pause_count(r) == 1);
}

TEST_CASE("roundtrip: a pause on plate 2 reloads under key 1 with its new mode",
          "[roundtrip][pause]") {
    bambu_cli::ProjectState s;
    load_with_cube(s);
    REQUIRE(bambu_cli::add_plate(s, "Second").ok);
    REQUIRE(bambu_cli::add_object_to_plate(s, "Second", cube_stl(), "cube2").ok);
    REQUIRE(bambu_cli::add_pauses(s, "Second", {7}, {}).size() == 1);

    const std::string path = fresh_temp_path("_pauses_rt_p2.3mf");
    bambu_cli::ProjectState r;
    save_and_reload(s, path, r);

    REQUIRE(r.model.plates_custom_gcodes.count(0) == 0);
    auto it = r.model.plates_custom_gcodes.find(1);
    REQUIRE(it != r.model.plates_custom_gcodes.end());
    CHECK(it->second.mode == CG::MultiAsSingle);   // reference: 4 filaments
    REQUIRE(it->second.gcodes.size() == 1);
    CHECK(it->second.gcodes[0].print_z == Approx(1.4).margin(1e-9));

    // Removing the last pause erases the entry; the saved file has none.
    REQUIRE(bambu_cli::remove_pauses(r, "Second", {}, {}, true).size() == 1);
    const std::string path2 = fresh_temp_path("_pauses_rt_p2b.3mf");
    bambu_cli::ProjectState r2;
    save_and_reload(r, path2, r2);
    CHECK(r2.model.plates_custom_gcodes.empty());
}
