// A closed project leaves nothing behind: no temp folder, and no work for
// libslic3r's backup thread.
//
// ~Model gives the deletion of its temp folder to a background thread
// (_BBS_Backup_Manager, bbs_3mf.cpp). A command ends right after it closes its
// project, so that thread was at work while the process ran its static
// destructors. If it held its mutex just then, the manager's destructor
// destroyed the mutex under it (its Windows branch expects ExitProcess to have
// killed the thread already, which is true in a DLL but not in an .exe). The
// thread then threw, and bambu-cli ended with 0xC0000409 after a good save,
// about once in 1000 runs. The thread also never removed the folder itself.
#include <catch2/catch.hpp>

#include "io.hpp"
#include "project_state.hpp"
#include "../test_helpers.hpp"

#include "libslic3r/Format/bbs_3mf.hpp"
#include "libslic3r/Model.hpp"

#include <boost/filesystem.hpp>
#include <boost/nowide/fstream.hpp>

#include <atomic>
#include <chrono>
#include <string>
#include <thread>

using namespace bambu_cli;
namespace fs = boost::filesystem;

namespace {

// True if the backup thread finishes a task while <action> runs or shortly after.
template <typename Action> bool backup_thread_worked(Action action) {
    static std::atomic<bool> worked;
    std::this_thread::sleep_for(std::chrono::milliseconds(200));   // tasks of earlier tests
    Slic3r::run_backup_ui_tasks();   // the callback only fires when this queue was empty
    worked = false;
    Slic3r::set_backup_callback([](int) { worked = true; });
    action();
    for (int i = 0; i < 50 && !worked; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    Slic3r::set_backup_callback(nullptr);
    return worked;
}

std::string load_reference(ProjectState& state) {
    REQUIRE(load_project(bambu_cli_test::canonical_committed_3mf(), state).ok);
    const std::string folder = state.model.get_backup_path();
    REQUIRE(fs::exists(folder + "/lock.txt"));
    return folder;
}

} // namespace

TEST_CASE("closing a project removes its temp folder at once", "[unit][project_state]") {
    std::string folder;
    {
        ProjectState state;
        folder = load_reference(state);
    }
    CHECK_FALSE(fs::exists(folder));
}

TEST_CASE("closing a project gives the backup thread nothing to do", "[unit][project_state]") {
    CHECK_FALSE(backup_thread_worked([] {
        ProjectState state;
        load_reference(state);
    }));
}

// The check above must be able to fail.
TEST_CASE("the backup thread check notices a model closed the old way", "[unit][project_state]") {
    CHECK(backup_thread_worked([] {
        Slic3r::Model model;
        model.get_backup_path();
    }));
}

#ifdef _WIN32
TEST_CASE("a temp folder in use is left alone, without the backup thread", "[unit][project_state]") {
    std::string             folder;
    boost::nowide::ofstream in_use;
    CHECK_FALSE(backup_thread_worked([&] {
        ProjectState state;
        folder = load_reference(state);
        in_use.open(folder + "/in_use.txt");   // Windows won't delete an open file
        REQUIRE(in_use.good());
    }));
    CHECK(fs::exists(folder + "/in_use.txt"));
    in_use.close();
    fs::remove_all(folder);
}
#endif
