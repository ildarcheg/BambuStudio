// E2E: `plate set-thumbnail` and the plate.set-thumbnail manifest op, plus
// the carried-over plate picture as the spawned CLI writes it.
#include "picture_helpers.hpp"
#include "test_helpers.hpp"
#include "unit/unit_helpers.hpp"

#include <catch2/catch.hpp>
#include <boost/filesystem.hpp>
#include <nlohmann/json.hpp>

#include <string>
#include <vector>

using namespace bambu_cli_test;
namespace fs = boost::filesystem;
using nlohmann::json;
using Strings = std::vector<std::string>;

namespace {

const std::string P1 = "Plate 01 test";

std::string project_copy() {
    const std::string path = fresh_temp_path(".3mf");
    fs::copy_file(canonical_committed_3mf(), path, fs::copy_options::overwrite_existing);
    return path;
}

Picture plate_png(const std::string& project, int n) {
    return decode_picture(read_zip_entry(project, "Metadata/plate_" + std::to_string(n) + ".png"));
}

std::string write_manifest(const json& ops) {
    const std::string text = json{{"version", 1}, {"operations", ops}}.dump();
    return write_temp({text.begin(), text.end()}, ".json");
}

} // namespace

TEST_CASE("plate set-thumbnail: stores the picture; later edits carry it over",
          "[e2e][plate_set_thumbnail]") {
    const std::string project = project_copy();
    const Picture     mine    = make_picture(512, 512, 77);
    // A non-ASCII file name: the path is UTF-8 all the way.
    const std::string file = write_temp(encode_png(mine), "-\xE6\xB5\x8B.png");

    auto r = spawn_cli({"--json", "plate", "set-thumbnail", project, "--plate", P1, "--file", file});
    INFO("stderr: " << r.stderr_text);
    REQUIRE(r.exit_code == 0);
    const json data = json::parse(r.stdout_text)["data"];
    REQUIRE(data == json({{"plate", P1}, {"width", 512}, {"height", 512}}));
    REQUIRE(plate_png(project, 1) == mine);

    // One save more: 0.2.0 to 0.4.0 turned the picture upside down here.
    REQUIRE(spawn_cli({"plate", "add", project, "--name", "P2"}).exit_code == 0);
    REQUIRE(plate_png(project, 1) == mine);
    REQUIRE(plate_png(project, 2) == placeholder_picture());
    REQUIRE(picture_entries(project, 2).empty());
}

TEST_CASE("plate set-thumbnail: exit codes, and the project is left alone",
          "[e2e][plate_set_thumbnail]") {
    const std::string project = project_copy();
    const std::string good  = write_temp(encode_png(make_picture(128, 128)), ".png");
    const std::string small = write_temp(encode_png(make_picture(100, 100)), ".png");
    const std::string out   = fresh_temp_path(".3mf");
    auto run = [&](const std::string& plate, const std::string& file) {
        return spawn_cli({"plate", "set-thumbnail", project, "--plate", plate,
                          "--file", file, "--output", out}).exit_code;
    };
    REQUIRE(run("", good) == 1);
    REQUIRE(run(P1, good + ".missing") == 2);
    REQUIRE(run(P1, small) == 4);
    REQUIRE(run(P1, canonical_committed_stl_dir() + "/cube.stl") == 4);
    REQUIRE(run("No such plate", good) == 6);
    REQUIRE_FALSE(fs::exists(out));
    REQUIRE(run(P1, good) == 0);
    REQUIRE(fs::exists(out));
}

TEST_CASE("project apply plate.set-thumbnail: file relative to the manifest",
          "[e2e][plate_set_thumbnail]") {
    const std::string project = project_copy();
    const Picture     mine    = make_picture(128, 128, 5);
    const std::string file    = write_temp(encode_png(mine), ".png");
    const json add = {{"op", "object.add"}, {"plate", P1},
                      {"stl", canonical_committed_stl_dir() + "/cube.stl"}};
    const json set = {{"op", "plate.set-thumbnail"}, {"plate", P1},
                      {"file", fs::path(file).filename().string()}};

    SECTION("after the plate's last object: kept") {
        auto r = spawn_cli({"project", "apply", project, "--manifest", write_manifest({add, set})});
        INFO("stderr: " << r.stderr_text);
        REQUIRE(r.exit_code == 0);
        REQUIRE(plate_png(project, 1) == mine);
        REQUIRE(picture_entries(project, 1) == Strings{"thumbnail_file"});
    }
    SECTION("before it: the picture no longer shows the plate") {
        auto r = spawn_cli({"project", "apply", project, "--manifest", write_manifest({set, add})});
        INFO("stderr: " << r.stderr_text);
        REQUIRE(r.exit_code == 0);
        REQUIRE(plate_png(project, 1) == placeholder_picture());
        REQUIRE(picture_entries(project, 1).empty());
    }
    SECTION("shape errors are usage errors") {
        for (json bad : {json{{"op", "plate.set-thumbnail"}, {"plate", P1}},
                         json{{"op", "plate.set-thumbnail"}, {"plate", P1}, {"file", 3}},
                         json{{"op", "plate.set-thumbnail"}, {"file", file}},
                         json{{"op", "plate.set-thumbnail"}, {"plate", P1}, {"file", file}, {"x", 1}}}) {
            INFO("step: " << bad.dump());
            REQUIRE(spawn_cli({"project", "apply", project, "--manifest",
                               write_manifest(json::array({bad}))}).exit_code == 1);
        }
    }
}

// libslic3r's own PNG decoder ends the process on a damaged file, on
// Windows with exit code 0 and no output written.
TEST_CASE("a damaged picture in the project does not end the process",
          "[e2e][plate_set_thumbnail]") {
    const std::string project = project_copy();
    auto png = encode_png(make_picture(512, 512));
    png.resize(png.size() / 2);
    bambu_cli_unit::mutate_archive_remove_entry(project, "Metadata/plate_1.png");
    bambu_cli_unit::mutate_archive_add_extra(project, "Metadata/plate_1.png",
                                             std::string(png.begin(), png.end()));
    const std::string out = fresh_temp_path(".3mf");
    auto r = spawn_cli({"plate", "add", project, "--name", "P2", "--output", out});
    INFO("stderr: " << r.stderr_text);
    REQUIRE(r.exit_code == 0);
    REQUIRE(fs::exists(out));
    REQUIRE(plate_png(out, 1) == placeholder_picture());
}
