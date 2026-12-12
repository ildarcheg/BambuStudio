// E2E: config set/unset refuse to drop or empty the pause / template
// G-code keys while the project holds items that need them (plan
// 2026-12-11, bug 2a). Covers the CLI verbs and the manifest single and
// batch forms. The input project is built in-process (reference fixture
// plus injected items, saved via save_project); no binary fixture.
#include "test_helpers.hpp"

#include "io.hpp"

#include <libslic3r/CustomGCode.hpp>

#include <catch2/catch.hpp>
#include <boost/filesystem.hpp>
#include <fstream>

using namespace bambu_cli_test;
namespace fs = boost::filesystem;
namespace CG = Slic3r::CustomGCode;

namespace {

// Reference fixture + one item of <type> on plate 1, saved to a temp path.
std::string make_project_with(CG::Type type, const std::string& suffix) {
    const std::string path = fresh_temp_path(suffix);
    bambu_cli::ProjectState state;
    auto lr = bambu_cli::load_project(canonical_committed_3mf(), state);
    REQUIRE(lr.ok);
    auto& info = state.model.plates_custom_gcodes[0];
    info.mode = CG::SingleExtruder;
    info.gcodes.push_back({2.0, type, 1, "", ""});
    auto sr = bambu_cli::save_project(state, path);
    INFO("save_project: " << sr.error_message);
    REQUIRE(sr.ok);
    return path;
}

std::string project_settings(const std::string& path) {
    auto bytes = read_zip_entry(path, "Metadata/project_settings.config");
    REQUIRE_FALSE(bytes.empty());
    return std::string(bytes.begin(), bytes.end());
}

std::string write_manifest(const std::string& dir, const std::string& body) {
    fs::create_directories(dir);
    std::string path = dir + "/m.json";
    std::ofstream(path) << body;
    return path;
}

} // namespace

TEST_CASE("config unset machine_pause_gcode with a pause -> exit 7, file "
          "unchanged", "[e2e][config][custom_gcode]") {
    const std::string p = make_project_with(CG::PausePrint, "_cg_unset_pause.3mf");
    const auto size_before = fs::file_size(p);

    auto r = spawn_cli({"--json", "config", "unset", p, "--key", "machine_pause_gcode"});
    INFO("stdout: " << r.stdout_text);
    INFO("stderr: " << r.stderr_text);
    REQUIRE(r.exit_code == 7);
    REQUIRE(r.stderr_text.find("invalid_state") != std::string::npos);
    REQUIRE(r.stderr_text.find("pause items") != std::string::npos);
    REQUIRE(fs::file_size(p) == size_before);
    REQUIRE(project_settings(p).find("\"machine_pause_gcode\": \"M400 U1\"") !=
            std::string::npos);
}

TEST_CASE("config unset template_custom_gcode with a template item -> exit 7",
          "[e2e][config][custom_gcode]") {
    const std::string p = make_project_with(CG::Template, "_cg_unset_tpl.3mf");

    auto r = spawn_cli({"config", "unset", p, "--key", "template_custom_gcode"});
    INFO("stderr: " << r.stderr_text);
    REQUIRE(r.exit_code == 7);
    REQUIRE(project_settings(p).find("\"template_custom_gcode\"") != std::string::npos);
}

TEST_CASE("manifest config.set empty machine_pause_gcode with a pause -> exit "
          "7, nothing written", "[e2e][project_apply][config][custom_gcode]") {
    const std::string p   = make_project_with(CG::PausePrint, "_cg_mf_set.3mf");
    const std::string out = fresh_temp_path("_cg_mf_set_out.3mf");
    const std::string dir = fresh_temp_path("_cg_mf_set_d");

    SECTION("single form") {
        const std::string mf = write_manifest(dir,
            R"({"version":1,"operations":[)"
            R"({"op":"config.set","key":"machine_pause_gcode","value":""}]})");
        auto r = spawn_cli({"--json", "project", "apply", p,
                            "--manifest", mf, "--output", out});
        INFO("stderr: " << r.stderr_text);
        REQUIRE(r.exit_code == 7);
        REQUIRE(r.stderr_text.find("\"step\":1") != std::string::npos);
    }
    SECTION("batch form") {
        const std::string mf = write_manifest(dir,
            R"({"version":1,"operations":[)"
            R"({"op":"config.set","values":{"line_width":"0.5",)"
            R"("machine_pause_gcode":""}}]})");
        auto r = spawn_cli({"--json", "project", "apply", p,
                            "--manifest", mf, "--output", out});
        INFO("stderr: " << r.stderr_text);
        REQUIRE(r.exit_code == 7);
        REQUIRE(r.stderr_text.find("\"failing_key\":\"machine_pause_gcode\"") !=
                std::string::npos);
    }
    REQUIRE_FALSE(fs::exists(out));
}

TEST_CASE("manifest config.unset of the pause key with a pause -> exit 7, "
          "nothing written", "[e2e][project_apply][config][custom_gcode]") {
    const std::string p   = make_project_with(CG::PausePrint, "_cg_mf_unset.3mf");
    const std::string out = fresh_temp_path("_cg_mf_unset_out.3mf");
    const std::string dir = fresh_temp_path("_cg_mf_unset_d");

    SECTION("single form") {
        const std::string mf = write_manifest(dir,
            R"({"version":1,"operations":[)"
            R"({"op":"config.unset","key":"machine_pause_gcode"}]})");
        auto r = spawn_cli({"--json", "project", "apply", p,
                            "--manifest", mf, "--output", out});
        INFO("stderr: " << r.stderr_text);
        REQUIRE(r.exit_code == 7);
    }
    SECTION("batch form") {
        const std::string mf = write_manifest(dir,
            R"({"version":1,"operations":[)"
            R"({"op":"config.unset","keys":["line_width","machine_pause_gcode"]}]})");
        auto r = spawn_cli({"--json", "project", "apply", p,
                            "--manifest", mf, "--output", out});
        INFO("stderr: " << r.stderr_text);
        REQUIRE(r.exit_code == 7);
        REQUIRE(r.stderr_text.find("\"failing_key\":\"machine_pause_gcode\"") !=
                std::string::npos);
    }
    REQUIRE_FALSE(fs::exists(out));
}

TEST_CASE("config set non-empty machine_pause_gcode with a pause -> ok",
          "[e2e][config][custom_gcode]") {
    const std::string p = make_project_with(CG::PausePrint, "_cg_set_ok.3mf");
    auto r = spawn_cli({"config", "set", p, "--key", "machine_pause_gcode",
                        "--value", "M601"});
    INFO("stderr: " << r.stderr_text);
    REQUIRE(r.exit_code == 0);
    REQUIRE(project_settings(p).find("\"machine_pause_gcode\": \"M601\"") !=
            std::string::npos);
}
