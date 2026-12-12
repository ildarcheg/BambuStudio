// Per-plate custom G-code map through save_project (plan 2026-12-11,
// section 2):
//  - bug 2a: save_project refuses, as an IoResult (never a throw or a
//    crash in store_bbs_3mf), a project holding PausePrint / Template
//    items whose project config lacks machine_pause_gcode /
//    template_custom_gcode, and leaves no scratch file behind;
//  - bug 2b: the map re-keyed by remove_plate survives save + reload.
// Items are injected straight into state.model.plates_custom_gcodes.
#include "../test_helpers.hpp"

#include "io.hpp"
#include "project_ops.hpp"

#include <libslic3r/CustomGCode.hpp>

#include <catch2/catch.hpp>
#include <boost/filesystem.hpp>

namespace fs = boost::filesystem;
using namespace bambu_cli_test;
namespace CG = Slic3r::CustomGCode;

namespace {

void put(bambu_cli::ProjectState& s, int key, CG::Type type, double z) {
    auto& info = s.model.plates_custom_gcodes[key];
    info.mode = CG::SingleExtruder;
    info.gcodes.push_back({z, type, 1, "", ""});
}

// Load a copy of the committed reference into <state>; returns the copy.
std::string load_copy(bambu_cli::ProjectState& state, const std::string& suffix) {
    const std::string dst = fresh_temp_path(suffix);
    fs::copy_file(canonical_committed_3mf(), dst,
                  fs::copy_options::overwrite_existing);
    auto lr = bambu_cli::load_project(dst, state);
    INFO("load_project: " << lr.error_message);
    REQUIRE(lr.ok);
    return dst;
}

void require_refused(const bambu_cli::ProjectState& state, const std::string& dst,
                     const std::string& key) {
    const auto size_before = fs::file_size(dst);
    bambu_cli::IoResult r;
    REQUIRE_NOTHROW(r = bambu_cli::save_project(state, dst));
    INFO("save_project: " << r.error_message);
    REQUIRE_FALSE(r.ok);
    REQUIRE(r.exit_code == bambu_cli::to_int(bambu_cli::ExitCode::invalid_state));
    REQUIRE(r.exit_code == 7);
    REQUIRE(r.error_code == "invalid_state");
    REQUIRE(r.error_message.find(key + " missing") != std::string::npos);
    REQUIRE(r.error_message.find("plate 1 ('") != std::string::npos);
    // The next step: set the key, or remove the items.
    REQUIRE(r.error_message.find("`config set <in.3mf> --key " + key +
                                 " --value <gcode>`") != std::string::npos);
    REQUIRE(r.error_message.find(key == "machine_pause_gcode"
                                     ? "plate remove-pause <in.3mf> --plate \""
                                     : "remove the template items in Bambu Studio") !=
            std::string::npos);
    // Destination untouched, no scratch left next to it.
    REQUIRE(fs::exists(dst));
    REQUIRE(fs::file_size(dst) == size_before);
    REQUIRE_FALSE(fs::exists(dst + ".tmp.3mf"));
    REQUIRE_FALSE(fs::exists(dst + ".bak"));
}

} // namespace

TEST_CASE("save_project: PausePrint without machine_pause_gcode -> IoResult 7, "
          "no scratch", "[bambu-cli][roundtrip][custom_gcode]") {
    bambu_cli::ProjectState state;
    const std::string dst = load_copy(state, "_cg_nopause.3mf");
    put(state, 0, CG::PausePrint, 2.0);
    state.project_config.erase("machine_pause_gcode");

    require_refused(state, dst, "machine_pause_gcode");

    // A fresh (non-existent) destination is not created either.
    const std::string fresh = fresh_temp_path("_cg_nopause_fresh.3mf");
    bambu_cli::IoResult r;
    REQUIRE_NOTHROW(r = bambu_cli::save_project(state, fresh));
    REQUIRE(r.exit_code == 7);
    REQUIRE_FALSE(fs::exists(fresh));
    REQUIRE_FALSE(fs::exists(fresh + ".tmp.3mf"));
}

TEST_CASE("save_project: Template without template_custom_gcode -> IoResult 7, "
          "no scratch", "[bambu-cli][roundtrip][custom_gcode]") {
    bambu_cli::ProjectState state;
    const std::string dst = load_copy(state, "_cg_notemplate.3mf");
    put(state, 0, CG::Template, 2.0);
    state.project_config.erase("template_custom_gcode");

    require_refused(state, dst, "template_custom_gcode");
}

TEST_CASE("save_project: orphan map key is checked and labelled as no plate",
          "[bambu-cli][roundtrip][custom_gcode]") {
    bambu_cli::ProjectState state;
    const std::string dst = load_copy(state, "_cg_orphan.3mf");
    REQUIRE(state.plate_data.size() == 1);
    put(state, 4, CG::PausePrint, 2.0);   // no plate 5
    state.project_config.erase("machine_pause_gcode");

    bambu_cli::IoResult r;
    REQUIRE_NOTHROW(r = bambu_cli::save_project(state, dst));
    INFO("save_project: " << r.error_message);
    REQUIRE(r.exit_code == 7);
    REQUIRE(r.error_message.find("custom G-code map key 4 (no such plate) has pause items") !=
            std::string::npos);
    REQUIRE(r.error_message.find("plate 5") == std::string::npos);
    // The standalone check reports the same.
    const auto c = bambu_cli::check_custom_gcode_keys(state);
    REQUIRE_FALSE(c.ok);
    REQUIRE(c.exit_code == 7);
    REQUIRE(c.error_code == "invalid_state");
    REQUIRE(c.error_message == r.error_message);
    // The hint is one manifest, since a standalone `plate add` saves first.
    REQUIRE(r.error_message.find("one `project apply") != std::string::npos);

    // Following it (add then remove a scratch plate in one run) drops the
    // orphan, and the project saves.
    REQUIRE(bambu_cli::add_plate(state, "tmp").ok);
    REQUIRE(bambu_cli::remove_plate(state, "tmp").ok);
    REQUIRE(state.model.plates_custom_gcodes.count(4) == 0);
    auto ok = bambu_cli::save_project(state, dst);
    INFO("save_project after the hint: " << ok.error_message);
    REQUIRE(ok.ok);
}

TEST_CASE("save_project: pause/template keys present but empty -> saves and "
          "reloads", "[bambu-cli][roundtrip][custom_gcode]") {
    bambu_cli::ProjectState state;
    const std::string dst = load_copy(state, "_cg_emptykeys.3mf");
    put(state, 0, CG::PausePrint, 2.0);
    put(state, 0, CG::Template, 3.0);
    state.project_config.opt_string("machine_pause_gcode")   = "";
    state.project_config.opt_string("template_custom_gcode") = "";

    auto r = bambu_cli::save_project(state, dst);
    INFO("save_project: " << r.error_message);
    REQUIRE(r.ok);
    REQUIRE_FALSE(fs::exists(dst + ".tmp.3mf"));

    bambu_cli::ProjectState back;
    REQUIRE(bambu_cli::load_project(dst, back).ok);
    auto it = back.model.plates_custom_gcodes.find(0);
    REQUIRE(it != back.model.plates_custom_gcodes.end());
    REQUIRE(it->second.gcodes.size() == 2);
}

TEST_CASE("remove_plate re-keyed pause map survives save and reload",
          "[bambu-cli][roundtrip][custom_gcode]") {
    bambu_cli::ProjectState state;
    const std::string dst = load_copy(state, "_cg_rekey.3mf");
    REQUIRE(state.plate_data.size() == 1);
    REQUIRE(bambu_cli::add_plate(state, "CG-B").ok);
    REQUIRE(bambu_cli::add_plate(state, "CG-C").ok);
    put(state, 0, CG::PausePrint, 1.2);
    put(state, 2, CG::PausePrint, 3.4);

    REQUIRE(bambu_cli::remove_plate(state, "CG-B").ok);
    auto r = bambu_cli::save_project(state, dst);
    INFO("save_project: " << r.error_message);
    REQUIRE(r.ok);

    bambu_cli::ProjectState back;
    REQUIRE(bambu_cli::load_project(dst, back).ok);
    REQUIRE(back.plate_data.size() == 2);
    REQUIRE(back.plate_data[1]->plate_name == "CG-C");
    const auto& m = back.model.plates_custom_gcodes;
    REQUIRE(m.size() == 2);
    REQUIRE(m.count(0) == 1);
    REQUIRE(m.count(1) == 1);
    REQUIRE(m.at(0).gcodes.size() == 1);
    REQUIRE(m.at(1).gcodes.size() == 1);
    REQUIRE(m.at(0).gcodes[0].type == CG::PausePrint);
    REQUIRE(m.at(0).gcodes[0].print_z == Approx(1.2));
    REQUIRE(m.at(1).gcodes[0].type == CG::PausePrint);
    REQUIRE(m.at(1).gcodes[0].print_z == Approx(3.4));   // CG-C's pause
}
