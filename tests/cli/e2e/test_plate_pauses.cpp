// E2E: plate add-pause / remove-pause / list-pauses and inspect's
// pause_count (plan 2026-12-11-plate-pause-at-layer): exit codes and --json
// shapes. Input projects are built in-process (committed reference + the
// in-tree cube STL, saved via save_project); no binary fixture.
#include "test_helpers.hpp"

#include "io.hpp"
#include "project_ops.hpp"

#include <libslic3r/CustomGCode.hpp>

#include <catch2/catch.hpp>
#include <boost/filesystem.hpp>
#include <nlohmann/json.hpp>

#include <functional>
#include <string>
#include <vector>

using namespace bambu_cli_test;
namespace fs = boost::filesystem;
namespace CG = Slic3r::CustomGCode;
using nlohmann::json;

namespace {

const std::string P1 = "Plate 01 test";

// Reference + a 10 mm cube on plate 1 (layer 0.2: top layer 50), after
// <tweak>, saved to a fresh temp path.
std::string make_input(const std::string& suffix,
                       const std::function<void(bambu_cli::ProjectState&)>& tweak = {}) {
    const std::string path = fresh_temp_path(suffix);
    bambu_cli::ProjectState s;
    auto lr = bambu_cli::load_project(canonical_committed_3mf(), s);
    REQUIRE(lr.ok);
    REQUIRE(bambu_cli::add_object_to_plate(
        s, P1, canonical_committed_stl_dir() + "/cube.stl", "cube").ok);
    if (tweak) tweak(s);
    auto sr = bambu_cli::save_project(s, path);
    INFO("save_project: " << sr.error_message);
    REQUIRE(sr.ok);
    return path;
}

json parse_ok(const CliResult& r) {
    INFO("stdout: " << r.stdout_text);
    INFO("stderr: " << r.stderr_text);
    REQUIRE(r.exit_code == 0);
    json j = json::parse(r.stdout_text);
    REQUIRE(j.at("status") == "ok");
    return j;
}

int run_code(const std::vector<std::string>& args) {
    auto r = spawn_cli(args);
    INFO("args: " << args.size() << " stderr: " << r.stderr_text);
    return r.exit_code;
}

} // namespace

TEST_CASE("plate add-pause / list-pauses / inspect: --json shapes",
          "[e2e][plate][pause][json]") {
    const std::string p = make_input("_pause_shapes.3mf", [](bambu_cli::ProjectState& s) {
        auto& info = s.model.plates_custom_gcodes[0];
        info.mode = CG::MultiAsSingle;
        info.gcodes.push_back({1.0, CG::ColorChange, 2, "#00FF00", ""});
    });

    json a = parse_ok(spawn_cli({"--json", "plate", "add-pause", p, "--plate", P1,
                                 "--layer", "20,13", "--z", "3"}));
    const json& ad = a.at("data");
    CHECK(ad.at("plate") == P1);
    REQUIRE(ad.at("pauses").size() == 3);
    CHECK(ad["pauses"][0].at("layer") == 13);
    CHECK(ad["pauses"][0].at("z").get<double>() == Approx(2.6).margin(1e-9));
    CHECK(ad["pauses"][1].at("layer") == 15);
    CHECK(ad["pauses"][2].at("layer") == 20);
    CHECK(ad["pauses"][2].at("z").get<double>() == Approx(4.0).margin(1e-9));

    json l = parse_ok(spawn_cli({"--json", "plate", "list-pauses", p}));
    const json& ld = l.at("data");
    CHECK(ld.at("plate_count") == 1);
    REQUIRE(ld.at("plates").size() == 1);
    const json& lp = ld["plates"][0];
    CHECK(lp.at("plate") == P1);
    CHECK(lp.at("index") == 1);
    CHECK(lp.at("pause_count") == 3);
    REQUIRE(lp.at("items").size() == 4);
    CHECK(lp["items"][0].at("type") == "color_change");
    CHECK(lp["items"][0].at("layer") == 5);
    CHECK(lp["items"][0].at("status") == "ok");
    CHECK(lp["items"][1].at("type") == "pause");
    CHECK(lp["items"][1].at("layer") == 13);
    CHECK(lp["items"][1].at("z").get<double>() == Approx(2.6).margin(1e-9));
    CHECK(lp["items"][1].at("status") == "ok");

    json i = parse_ok(spawn_cli({"--json", "inspect", p}));
    CHECK(i.at("data").at("pause_count") == 3);

    json r = parse_ok(spawn_cli({"--json", "plate", "remove-pause", p, "--plate", P1,
                                 "--layer", "13", "--z", "4"}));
    CHECK(r.at("data").at("plate") == P1);
    REQUIRE(r.at("data").at("removed").size() == 2);
    CHECK(r["data"]["removed"][0].at("layer") == 13);
    CHECK(r["data"]["removed"][1].at("layer") == 20);

    json i2 = parse_ok(spawn_cli({"--json", "inspect", p}));
    CHECK(i2.at("data").at("pause_count") == 1);
}

TEST_CASE("plate add-pause: non-grid --z reports layer null",
          "[e2e][plate][pause][json]") {
    const std::string p = make_input("_pause_nongrid.3mf", [](bambu_cli::ProjectState& s) {
        s.model.objects[0]->config.set("layer_height", 0.1);
    });
    json a = parse_ok(spawn_cli({"--json", "plate", "add-pause", p, "--plate", P1,
                                 "--z", "3.05"}));
    CHECK(a["data"]["pauses"][0].at("layer").is_null());
    CHECK(a["data"]["pauses"][0].at("z").get<double>() == Approx(3.05).margin(1e-9));

    json l = parse_ok(spawn_cli({"--json", "plate", "list-pauses", p, "--plate", P1}));
    const json& item = l["data"]["plates"][0]["items"][0];
    CHECK(item.at("layer").is_null());
    CHECK(item.at("status") == "layer_unknown");

    // --layer needs grid mode, in both verbs.
    CHECK(run_code({"plate", "add-pause", p, "--plate", P1, "--layer", "13"}) == 7);
    CHECK(run_code({"plate", "remove-pause", p, "--plate", P1, "--layer", "13"}) == 7);
}

TEST_CASE("plate add-pause: exit codes; the file is untouched on failure",
          "[e2e][plate][pause]") {
    const std::string p = make_input("_pause_codes.3mf");
    const auto size_before = fs::file_size(p);
    auto add = [&](std::vector<std::string> extra) {
        std::vector<std::string> args = {"plate", "add-pause", p};
        args.insert(args.end(), extra.begin(), extra.end());
        return run_code(args);
    };
    // Usage (exit 1).
    CHECK(add({"--plate", P1}) == 1);
    CHECK(add({"--plate", "", "--layer", "13"}) == 1);
    CHECK(add({"--plate", P1, "--layer", "1"}) == 1);
    CHECK(add({"--plate", P1, "--layer", "13,,14"}) == 1);
    CHECK(add({"--plate", P1, "--layer", "13,"}) == 1);
    CHECK(add({"--plate", P1, "--layer", ""}) == 1);
    CHECK(add({"--plate", P1, "--layer", "abc"}) == 1);
    CHECK(add({"--plate", P1, "--layer", "13x"}) == 1);
    CHECK(add({"--plate", P1, "--layer", "99999999999"}) == 1);
    CHECK(add({"--plate", P1, "--z", "nan"}) == 1);
    CHECK(add({"--plate", P1, "--z", "inf"}) == 1);
    CHECK(add({"--plate", P1, "--z=-2.6"}) == 1);
    CHECK(add({"--plate", P1, "--z", "2.65"}) == 1);    // off grid
    CHECK(add({"--plate", P1, "--z", "0.2"}) == 1);     // layer-1 top
    CHECK(add({"--plate", P1, "--layer", "13", "--z", "2.6"}) == 1);   // repeat
    // Plate lookup (exit 6).
    CHECK(add({"--plate", "Missing", "--layer", "13"}) == 6);
    // Top layer (exit 7).
    CHECK(add({"--plate", P1, "--layer", "51"}) == 7);
    CHECK(fs::file_size(p) == size_before);

    // Duplicate (exit 5) after a first add.
    CHECK(add({"--plate", P1, "--layer", "13"}) == 0);
    const auto size_after_add = fs::file_size(p);
    auto r = spawn_cli({"--json", "plate", "add-pause", p, "--plate", P1, "--z", "2.6"});
    CHECK(r.exit_code == 5);
    CHECK(r.stderr_text.find("duplicate_name") != std::string::npos);
    CHECK(fs::file_size(p) == size_after_add);
}

TEST_CASE("plate add-pause: state guard -> exit 7", "[e2e][plate][pause]") {
    const std::string p = make_input("_pause_seq.3mf", [](bambu_cli::ProjectState& s) {
        s.project_config.set_deserialize_strict("print_sequence", "by object");
    });
    auto r = spawn_cli({"--json", "plate", "add-pause", p, "--plate", P1, "--layer", "13"});
    INFO("stderr: " << r.stderr_text);
    CHECK(r.exit_code == 7);
    CHECK(r.stderr_text.find("invalid_state") != std::string::npos);
}

TEST_CASE("plate add-pause --output leaves the input untouched",
          "[e2e][plate][pause]") {
    const std::string p   = make_input("_pause_out_in.3mf");
    const std::string out = fresh_temp_path("_pause_out_out.3mf");
    const auto size_before = fs::file_size(p);
    CHECK(run_code({"plate", "add-pause", p, "--plate", P1, "--layer", "13",
                    "--output", out}) == 0);
    CHECK(fs::file_size(p) == size_before);
    json l = parse_ok(spawn_cli({"--json", "plate", "list-pauses", out}));
    CHECK(l["data"]["plates"][0].at("pause_count") == 1);
    json l0 = parse_ok(spawn_cli({"--json", "plate", "list-pauses", p}));
    CHECK(l0["data"]["plates"][0].at("pause_count") == 0);
}

TEST_CASE("plate remove-pause: exit codes and --all", "[e2e][plate][pause]") {
    const std::string p = make_input("_pause_rm.3mf", [](bambu_cli::ProjectState& s) {
        auto& info = s.model.plates_custom_gcodes[0];
        info.mode = CG::MultiAsSingle;
        info.gcodes.push_back({2.6, CG::PausePrint, 1, "", ""});
        info.gcodes.push_back({30.0, CG::PausePrint, 1, "", ""});   // above top
    });
    auto rm = [&](std::vector<std::string> extra) {
        std::vector<std::string> args = {"plate", "remove-pause", p};
        args.insert(args.end(), extra.begin(), extra.end());
        return run_code(args);
    };
    CHECK(rm({"--plate", P1}) == 1);
    CHECK(rm({"--plate", P1, "--all", "--layer", "13"}) == 1);
    CHECK(rm({"--plate", P1, "--z", "nan"}) == 1);
    CHECK(rm({"--plate", "", "--all"}) == 1);
    CHECK(rm({"--plate", "Missing", "--all"}) == 6);
    CHECK(rm({"--plate", P1, "--layer", "20"}) == 6);
    CHECK(rm({"--plate", P1, "--layer", "13", "--z", "9"}) == 6);   // one target misses

    json r = parse_ok(spawn_cli({"--json", "plate", "remove-pause", p, "--plate", P1,
                                 "--all"}));
    REQUIRE(r["data"].at("removed").size() == 2);
    CHECK(r["data"]["removed"][1].at("z").get<double>() == Approx(30.0).margin(1e-9));

    // --all again: success no-op with an empty list.
    json r2 = parse_ok(spawn_cli({"--json", "plate", "remove-pause", p, "--plate", P1,
                                  "--all"}));
    CHECK(r2["data"].at("removed").empty());
    json i = parse_ok(spawn_cli({"--json", "inspect", p}));
    CHECK(i["data"].at("pause_count") == 0);
}

TEST_CASE("plate list-pauses: errors and text mode", "[e2e][plate][pause]") {
    const std::string p = make_input("_pause_list.3mf", [](bambu_cli::ProjectState& s) {
        auto& info = s.model.plates_custom_gcodes[0];
        info.mode = CG::MultiAsSingle;
        info.gcodes.push_back({2.63, CG::PausePrint, 1, "", ""});
    });
    CHECK(run_code({"plate", "list-pauses", p, "--plate", "Missing"}) == 6);
    CHECK(run_code({"plate", "list-pauses", p, "--plate", ""}) == 1);
    CHECK(run_code({"plate", "list-pauses", "Z:/no/such/file.3mf"}) == 2);

    auto r = spawn_cli({"plate", "list-pauses", p});
    INFO("stdout: " << r.stdout_text);
    REQUIRE(r.exit_code == 0);
    CHECK(r.stdout_text.find("pauses: 1") != std::string::npos);
    CHECK(r.stdout_text.find("off_grid") != std::string::npos);

    json j = parse_ok(spawn_cli({"--json", "plate", "list-pauses", p}));
    CHECK(j["data"]["plates"][0]["items"][0].at("layer").is_null());
    CHECK(j["data"]["plates"][0]["items"][0].at("status") == "off_grid");
}

TEST_CASE("inspect: pause_count on a project without pauses",
          "[e2e][inspect][pause]") {
    auto r = spawn_cli({"inspect", canonical_committed_3mf()});
    REQUIRE(r.exit_code == 0);
    CHECK(r.stdout_text.find("pauses: 0") != std::string::npos);
    json j = parse_ok(spawn_cli({"--json", "inspect", canonical_committed_3mf()}));
    CHECK(j["data"].at("pause_count") == 0);
}

TEST_CASE("plate list-pauses --json across several plates",
          "[e2e][plate][pause][json]") {
    const std::string p = make_input("_pause_multi.3mf", [](bambu_cli::ProjectState& s) {
        REQUIRE(bambu_cli::add_plate(s, "Second").ok);
        REQUIRE(bambu_cli::add_object_to_plate(
            s, "Second", canonical_committed_stl_dir() + "/cube.stl", "cube2").ok);
        REQUIRE(bambu_cli::add_plate(s, "Third").ok);   // empty
        auto& i0 = s.model.plates_custom_gcodes[0];
        i0.mode = CG::MultiAsSingle;
        i0.gcodes.push_back({2.6, CG::PausePrint, 1, "", ""});
        auto& i1 = s.model.plates_custom_gcodes[1];
        i1.mode = CG::MultiAsSingle;
        i1.gcodes.push_back({1.0, CG::Custom, 1, "", "M117 x"});
        i1.gcodes.push_back({4.0, CG::PausePrint, 1, "", ""});
        i1.gcodes.push_back({10.05, CG::PausePrint, 1, "", ""});
    });

    json j = parse_ok(spawn_cli({"--json", "plate", "list-pauses", p}));
    const json& d = j.at("data");
    CHECK(d.at("plate_count") == 3);
    REQUIRE(d.at("plates").size() == 3);
    CHECK(d["plates"][0].at("plate") == P1);
    CHECK(d["plates"][0].at("index") == 1);
    CHECK(d["plates"][0].at("pause_count") == 1);
    CHECK(d["plates"][1].at("plate") == "Second");
    CHECK(d["plates"][1].at("index") == 2);
    CHECK(d["plates"][1].at("pause_count") == 2);
    REQUIRE(d["plates"][1].at("items").size() == 3);
    CHECK(d["plates"][1]["items"][0].at("type") == "custom");
    CHECK(d["plates"][1]["items"][1].at("layer") == 20);
    CHECK(d["plates"][1]["items"][1].at("status") == "ok");
    CHECK(d["plates"][1]["items"][2].at("status") == "above_top");
    CHECK(d["plates"][2].at("plate") == "Third");
    CHECK(d["plates"][2].at("index") == 3);
    CHECK(d["plates"][2].at("pause_count") == 0);
    CHECK(d["plates"][2].at("items").empty());

    json one = parse_ok(spawn_cli({"--json", "plate", "list-pauses", p, "--plate", "Second"}));
    CHECK(one["data"].at("plate_count") == 1);
    CHECK(one["data"]["plates"][0].at("index") == 2);

    json i = parse_ok(spawn_cli({"--json", "inspect", p}));
    CHECK(i["data"].at("pause_count") == 3);
}

TEST_CASE("plate remove-pause: text output", "[e2e][plate][pause]") {
    const std::string p = make_input("_pause_rm_text.3mf", [](bambu_cli::ProjectState& s) {
        auto& info = s.model.plates_custom_gcodes[0];
        info.mode = CG::MultiAsSingle;
        info.gcodes.push_back({2.6, CG::PausePrint, 1, "", ""});
    });
    auto r = spawn_cli({"plate", "remove-pause", p, "--plate", P1, "--layer", "13"});
    INFO("stdout: " << r.stdout_text);
    INFO("stderr: " << r.stderr_text);
    REQUIRE(r.exit_code == 0);
    CHECK(r.stdout_text.find("pauses removed from plate 'Plate 01 test': layer 13 (z 2.6)") !=
          std::string::npos);

    auto r2 = spawn_cli({"plate", "remove-pause", p, "--plate", P1, "--all"});
    INFO("stdout: " << r2.stdout_text);
    REQUIRE(r2.exit_code == 0);
    CHECK(r2.stdout_text.find("no pauses on plate 'Plate 01 test'") != std::string::npos);
}
