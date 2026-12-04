// Process-level behaviour of bambu-cli.exe that only shows up through a
// real command line: UTF-8 arguments and paths, and where libslic3r's log
// output goes.

#include "test_helpers.hpp"

#include <catch2/catch.hpp>
#include <boost/filesystem.hpp>
#include <boost/nowide/convert.hpp>
#include <nlohmann/json.hpp>

#include <fstream>
#include <string>

using namespace bambu_cli_test;
namespace fs = boost::filesystem;

namespace {

const std::string REF_PLATE_1 = "Plate 01 test";

// A filesystem path from UTF-8 text. On Windows this test binary does not
// switch boost::filesystem to UTF-8, so a narrow string would be read in
// the ANSI code page: go through UTF-16 instead.
fs::path u8path(const std::string& utf8) {
#ifdef _WIN32
    return fs::path(boost::nowide::widen(utf8));
#else
    return fs::path(utf8);
#endif
}

bool parses_as_one_json_document(const std::string& text) {
    try {
        (void)nlohmann::json::parse(text);
        return true;
    } catch (const std::exception&) {
        return false;
    }
}

std::string arrange_manifest(const std::string& dir) {
    const std::string stl = (fs::path(canonical_committed_stl_dir()) / "cube.stl").generic_string();
    const std::string path = dir + "/arrange.json";
    std::ofstream(path)
        << R"({"version":1,"operations":[)"
        << R"({"op":"object.add","plate":")" << REF_PLATE_1 << R"(","stl":")" << stl
        << R"(","count":2},)"
        << R"({"op":"plate.arrange","plate":")" << REF_PLATE_1 << R"("}]})";
    return path;
}

} // namespace

TEST_CASE("non-ASCII paths and names on the command line",
          "[e2e][utf8]") {
    // "Würfel тест": Latin-1 and Cyrillic, so no single ANSI code page has both.
    const std::string base = fresh_temp_path("_utf8_paths");
    const std::string dir  = base + "/W\xC3\xBCrfel \xD1\x82\xD0\xB5\xD1\x81\xD1\x82";
    fs::create_directories(u8path(dir));
    const std::string in   = dir + "/proj.3mf";
    const std::string stl  = dir + "/k\xC3\xBC" "bel.stl";               // kübel.stl
    const std::string out  = dir + "/out \xC3\xBC.3mf";                   // out ü.3mf
    const std::string name = "W\xC3\xBCrfel \xC2\xAB" "1\xC2\xBB";        // Würfel «1»
    fs::copy_file(canonical_committed_3mf(), u8path(in));
    fs::copy_file(fs::path(canonical_committed_stl_dir()) / "cube.stl", u8path(stl));

    auto r = spawn_cli({"object", "add", in, "--plate", REF_PLATE_1,
                        "--stl", stl, "--name", name, "--output", out});
    INFO("stdout: " << r.stdout_text);
    INFO("stderr: " << r.stderr_text);
    REQUIRE(r.exit_code == 0);
    REQUIRE(fs::exists(u8path(out)));

    auto l = spawn_cli({"--json", "object", "list", out});
    INFO("list stdout: " << l.stdout_text);
    REQUIRE(l.exit_code == 0);
    CHECK(l.stdout_text.find(name) != std::string::npos);
}

TEST_CASE("--json stdout stays one JSON document when libslic3r logs",
          "[e2e][logging]") {
    // plate.arrange makes libslic3r log an error record (no resources dir
    // in the CLI). It used to reach stdout through Boost.Log's fallback sink.
    const std::string dir = fresh_temp_path("_log_quiet");
    fs::create_directories(dir);
    const std::string in = dir + "/in.3mf";
    fs::copy_file(canonical_committed_3mf(), in);
    const std::string mf = arrange_manifest(dir);

    auto r = spawn_cli({"--json", "project", "apply", in, "--manifest", mf,
                        "--output", dir + "/out.3mf"});
    INFO("stdout: " << r.stdout_text);
    INFO("stderr: " << r.stderr_text);
    REQUIRE(r.exit_code == 0);
    CHECK(parses_as_one_json_document(r.stdout_text));
    // Quiet by default: only fatal records are shown.
    CHECK(r.stderr_text.find("bambu-cli: [") == std::string::npos);
}

TEST_CASE("--verbose sends libslic3r log records to stderr, not stdout",
          "[e2e][logging]") {
    const std::string dir = fresh_temp_path("_log_verbose");
    fs::create_directories(dir);
    const std::string in = dir + "/in.3mf";
    fs::copy_file(canonical_committed_3mf(), in);
    const std::string mf = arrange_manifest(dir);

    auto r = spawn_cli({"--json", "--verbose", "project", "apply", in, "--manifest", mf,
                        "--output", dir + "/out.3mf"});
    INFO("stdout: " << r.stdout_text);
    INFO("stderr: " << r.stderr_text.substr(0, 2000));
    REQUIRE(r.exit_code == 0);
    CHECK(parses_as_one_json_document(r.stdout_text));
    CHECK(r.stdout_text.find("bambu-cli: [") == std::string::npos);
    CHECK(r.stderr_text.find("bambu-cli: [") != std::string::npos);
}
