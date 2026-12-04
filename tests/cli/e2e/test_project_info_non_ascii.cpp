#include "test_helpers.hpp"

#include <catch2/catch.hpp>
#include <boost/filesystem.hpp>

using namespace bambu_cli_test;
namespace fs = boost::filesystem;

// Regression guard for non-ASCII metadata going through the CLI
// subprocess path. On Windows, narrow-main argv arrives in the active
// code page (typically windows-1252): an em-dash typed directly in
// PowerShell became the single byte 0x97 and tripped expat on reload as
// invalid UTF-8 (the Phase G symptom), and CJK text was lost outright.
// main() now rebuilds argv as UTF-8 from the UTF-16 command line.
// spawn_cli passes UTF-16 args on Windows, as a real shell does, so these
// cases exercise that path (before 2026-12-04 it passed narrow args, which
// went through the ANSI code page and round-tripped by accident; see
// commit cddaaa4b4).
TEST_CASE("info set --description with em-dash (non-ASCII): persists correctly",
          "[e2e][info_set_non_ascii]") {
    const std::string out = fresh_temp_path(".3mf");
    fs::copy_file(canonical_committed_3mf(), out, fs::copy_options::overwrite_existing);

    // UTF-8 em-dash (U+2014); spawn_cli hands it over as UTF-16, as
    // PowerShell does.
    const std::string em_dash_desc = "Resin print \xE2\x80\x94 test";

    auto r = spawn_cli({"project", "info", "set", out,
                        "--description", em_dash_desc});
    INFO("stderr: " << r.stderr_text);
    INFO("stdout: " << r.stdout_text);
    REQUIRE(r.exit_code == 0);

    auto r2 = spawn_cli({"--json", "project", "info", "show", out});
    INFO("show stdout: " << r2.stdout_text);
    REQUIRE(r2.exit_code == 0);
    REQUIRE(r2.stdout_text.find("\xE2\x80\x94") != std::string::npos);
}

TEST_CASE("info set --title with CJK characters: persists correctly",
          "[e2e][info_set_non_ascii]") {
    const std::string out = fresh_temp_path(".3mf");
    fs::copy_file(canonical_committed_3mf(), out, fs::copy_options::overwrite_existing);

    const std::string cjk_title = "\xE6\xB5\x8B\xE8\xAF\x95 v1"; // 测试 v1

    auto r = spawn_cli({"project", "info", "set", out, "--title", cjk_title});
    INFO("stderr: " << r.stderr_text);
    REQUIRE(r.exit_code == 0);

    auto r2 = spawn_cli({"--json", "project", "info", "show", out});
    INFO("show stdout: " << r2.stdout_text);
    REQUIRE(r2.exit_code == 0);
    REQUIRE(r2.stdout_text.find("\xE6\xB5\x8B\xE8\xAF\x95") != std::string::npos);
}
