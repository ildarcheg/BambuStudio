// A command that worked leaves no temp folder behind.
#include "test_helpers.hpp"

#include <catch2/catch.hpp>
#include <boost/filesystem.hpp>
#include <boost/nowide/cstdlib.hpp>

#include <cstdlib>
#include <string>
#include <vector>

using namespace bambu_cli_test;
namespace fs = boost::filesystem;

namespace {

// Folders of closed projects under <temp>/bamboo_model/<day>/.
int leftovers(const std::string& temp) {
    int n = 0;
    if (fs::exists(temp + "/bamboo_model"))
        for (fs::directory_iterator day(temp + "/bamboo_model"), end; day != end; ++day)
            for (fs::directory_iterator f(day->path()); f != end; ++f) ++n;
    return n;
}

} // namespace

TEST_CASE("commands leave no temp folder behind", "[e2e][project_state]") {
    const std::string temp = fresh_temp_path("_tmpdir");
    fs::create_directories(temp);
    const char*       old_value = boost::nowide::getenv("TMPDIR");
    const std::string old       = old_value ? old_value : "";
    boost::nowide::setenv("TMPDIR", temp.c_str(), 1);   // main() takes its temp folder from here

    const std::string file = fresh_temp_path("_clean.3mf");
    const std::string stl  = std::string(BAMBU_CLI_FIXTURE_STL_DIR) + "/cube.stl";
    std::vector<int>  exits;
    exits.push_back(spawn_cli({"plate", "add", canonical_committed_3mf(), "--name", "P", "--output", file}).exit_code);
    exits.push_back(spawn_cli({"object", "add", file, "--plate", "P", "--stl", stl}).exit_code);
    exits.push_back(spawn_cli({"object", "list", file}).exit_code);
    exits.push_back(spawn_cli({"inspect", file}).exit_code);
    if (old_value) boost::nowide::setenv("TMPDIR", old.c_str(), 1);
    else           boost::nowide::unsetenv("TMPDIR");

    CHECK(exits == std::vector<int>{0, 0, 0, 0});
    CHECK(leftovers(temp) == 0);
    fs::remove_all(temp);
}
