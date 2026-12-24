// `plate lock` / `plate unlock` as a user or script runs them.
#include "test_helpers.hpp"

#include <catch2/catch.hpp>
#include <boost/filesystem.hpp>
#include <nlohmann/json.hpp>

#include <string>

using namespace bambu_cli_test;
using Catch::Matchers::Contains;
using nlohmann::json;
namespace fs = boost::filesystem;

TEST_CASE("plate lock / unlock: output, exit codes, plate list", "[e2e][plate_lock]") {
    const std::string plate     = "Plate 01 test";
    const std::string reference = local_reference_3mf_or_skip();
    REQUIRE_FALSE(reference.empty());
    const std::string file = fresh_temp_path("_lock.3mf");
    fs::copy_file(reference, file, fs::copy_option::overwrite_if_exists);
    REQUIRE(spawn_cli({"object", "add", file, "--plate", plate, "--stl",
                       std::string(BAMBU_CLI_FIXTURE_STL_DIR) + "/cube.stl"}).exit_code == 0);

    const auto locked = [&] {
        const auto r = spawn_cli({"--json", "plate", "list", file});
        REQUIRE(r.exit_code == 0);
        const json reply = json::parse(r.stdout_text);
        const json d     = reply["data"];
        CHECK(d["plates"] == json({plate}));
        CHECK(d["plate_count"] == 1);
        return json(d["locked"]);
    };
    const std::string plain = spawn_cli({"plate", "list", file}).stdout_text;
    CHECK(locked() == json::array());

    for (int twice = 0; twice < 2; ++twice) {
        const auto r = spawn_cli({"plate", "lock", file, "--plate", plate});
        INFO(r.stderr_text);
        REQUIRE(r.exit_code == 0);
        CHECK_THAT(r.stdout_text, Contains("plate locked: " + plate));
    }
    CHECK(locked() == json({plate}));
    CHECK(spawn_cli({"plate", "list", file}).stdout_text == plain);

    const auto arrange = spawn_cli({"--json", "plate", "arrange", file, "--plate", plate});
    CHECK(arrange.exit_code == 7);
    CHECK_THAT(json::parse(arrange.stderr_text)["message"].get<std::string>(), Contains("plate unlock"));
    CHECK(spawn_cli({"plate", "center", file, "--plate", plate}).exit_code == 7);
    CHECK(spawn_cli({"plate", "auto-orient", file, "--plate", plate}).exit_code == 7);
    CHECK(spawn_cli({"object", "auto-orient", file, "--name", "cube"}).exit_code == 7);

    const auto r = spawn_cli({"plate", "unlock", file, "--plate", plate});
    REQUIRE(r.exit_code == 0);
    CHECK_THAT(r.stdout_text, Contains("plate unlocked: " + plate));
    CHECK(locked() == json::array());
    CHECK(spawn_cli({"plate", "arrange", file, "--plate", plate}).exit_code == 0);
    CHECK(spawn_cli({"plate", "lock", file, "--plate", "No such plate"}).exit_code == 6);
}
