// Per-layer custom G-code through save_project / load_project (plan
// 2026-12-16-plate-custom-gcode-at-layer, sections 1 and 8): multi-line text
// with XML-special characters, a tab and non-ASCII text survives two saves
// byte for byte, next to GUI-style pause, template and color-change items.
#include "../test_helpers.hpp"

#include "io.hpp"
#include "project_ops.hpp"

#include <libslic3r/CustomGCode.hpp>

#include <catch2/catch.hpp>

#include <string>
#include <vector>

using namespace bambu_cli_test;
namespace CG = Slic3r::CustomGCode;

namespace {

const std::string P1 = "Plate 01 test";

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

TEST_CASE("roundtrip: custom G-code text survives two saves byte for byte",
          "[roundtrip][custom_gcode]") {
    bambu_cli::ProjectState s;
    REQUIRE(bambu_cli::load_project(canonical_committed_3mf(), s).ok);
    REQUIRE(bambu_cli::add_object_to_plate(
        s, P1, canonical_committed_stl_dir() + "/cube.stl", "cube").ok);
    auto& info = s.model.plates_custom_gcodes[0];
    info.mode = CG::MultiAsSingle;
    info.gcodes.push_back({1.0, CG::PausePrint, 1, "", ""});
    info.gcodes.push_back({1.4, CG::Template, 1, "", ""});
    info.gcodes.push_back({5.0, CG::ColorChange, 2, "#FF0000", ""});

    // "; <a & b> \"q\" 'q'", a tab, and a Cyrillic + CJK comment.
    const std::string text =
        "; <a & b> \"q\" 'q'\n"
        "G91\n"
        "G1\tZ100 F600\n"
        "; \xD0\xBF\xD0\xB0\xD1\x83\xD0\xB7\xD0\xB0 \xE6\x9A\x82\xE5\x81\x9C\n"
        "M400 U1\n"
        "G1 Z-100 F600\n"
        "G90";
    bambu_cli::CustomGCodeSource src;
    src.text = text;
    const auto added = bambu_cli::add_custom_gcodes(s, P1, {13}, {}, src);
    REQUIRE(added.gcode == text);

    bambu_cli::ProjectState r1, r2;
    save_and_reload(s, fresh_temp_path("_cg_rt1.3mf"), r1);
    save_and_reload(r1, fresh_temp_path("_cg_rt2.3mf"), r2);

    auto it = r2.model.plates_custom_gcodes.find(0);
    REQUIRE(it != r2.model.plates_custom_gcodes.end());
    CHECK(it->second.mode == CG::MultiAsSingle);
    const auto& g = it->second.gcodes;
    REQUIRE(g.size() == 4);
    CHECK(g[0].type == CG::PausePrint);
    CHECK(g[0].print_z == Approx(1.0).margin(1e-9));
    CHECK(g[0].extra.empty());
    CHECK(g[1].type == CG::Template);
    CHECK(g[2].type == CG::Custom);
    CHECK(g[2].print_z == Approx(2.6).margin(1e-9));
    CHECK(g[2].extruder == 1);
    CHECK(g[2].color.empty());
    CHECK(g[2].extra == text);
    CHECK(g[3].type == CG::ColorChange);
    CHECK(g[3].color == "#FF0000");

    // The reloaded item lists with its text and is removable by layer.
    const auto listed = bambu_cli::list_pauses(r2, P1).at(0);
    CHECK(listed.items[2].gcode == text);
    CHECK(listed.items[2].status == "ok");
    REQUIRE(bambu_cli::remove_custom_gcodes(r2, P1, {13}, {}, false).size() == 1);
    CHECK(r2.model.plates_custom_gcodes.at(0).gcodes.size() == 3);
}
