// E2E: project apply with plate.add-pause / plate.remove-pause and the
// post-loop re-check of added pauses (plan 2026-12-11-plate-pause-at-layer,
// sections 3 and 6). Input projects are built in-process (committed
// reference + the in-tree cube STL, saved via save_project); no binary
// fixture.
#include "test_helpers.hpp"
#include "unit/unit_helpers.hpp"

#include "io.hpp"
#include "project_ops.hpp"

#include <libslic3r/CustomGCode.hpp>

#include <catch2/catch.hpp>
#include <boost/filesystem.hpp>
#include <boost/nowide/fstream.hpp>
#include <nlohmann/json.hpp>

#include <cmath>
#include <functional>
#include <initializer_list>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

using namespace bambu_cli_test;
namespace fs = boost::filesystem;
namespace CG = Slic3r::CustomGCode;
using nlohmann::json;

namespace {

const std::string P1 = "Plate 01 test";

void add_box(bambu_cli::ProjectState& s, const std::string& plate,
             const std::string& name, double x, double height) {
    bambu_cli::ManualTransform tf;
    tf.has_translate = true;
    tf.tx = x; tf.ty = 100; tf.tz = height / 2.0;
    tf.has_scale = true;
    tf.sx = 1; tf.sy = 1; tf.sz = height / 10.0;
    REQUIRE(bambu_cli::add_object_to_plate(
        s, plate, canonical_committed_stl_dir() + "/cube.stl", name, -1, &tf).ok);
}

// Reference + a 5 mm box "short" and a 10 mm box "tall" on plate 1 (layer
// 0.2: the tall box's top layer is 50, the short box's 25), after <tweak>,
// saved to a fresh temp path.
std::string make_input(const std::string& suffix,
                       const std::function<void(bambu_cli::ProjectState&)>& tweak = {}) {
    const std::string path = fresh_temp_path(suffix);
    bambu_cli::ProjectState s;
    auto lr = bambu_cli::load_project(canonical_committed_3mf(), s);
    REQUIRE(lr.ok);
    add_box(s, P1, "short", 80, 5.0);
    add_box(s, P1, "tall", 120, 10.0);
    if (tweak) tweak(s);
    auto sr = bambu_cli::save_project(s, path);
    INFO("save_project: " << sr.error_message);
    REQUIRE(sr.ok);
    return path;
}

std::string write_manifest(const std::string& suffix, const json& ops) {
    const std::string path = fresh_temp_path(suffix);
    boost::nowide::ofstream(path) << json{{"version", 1}, {"operations", ops}}.dump();
    return path;
}

std::string file_bytes(const std::string& path) {
    boost::nowide::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

// The --json error envelope: the last non-empty stderr line.
json parse_err(const std::string& err) {
    std::string s = err;
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
    const auto nl = s.find_last_of('\n');
    return json::parse(nl == std::string::npos ? s : s.substr(nl + 1));
}

std::vector<double> pause_zs(const std::string& path, int key) {
    bambu_cli::ProjectState s;
    REQUIRE(bambu_cli::load_project(path, s).ok);
    std::vector<double> out;
    auto it = s.model.plates_custom_gcodes.find(key);
    if (it == s.model.plates_custom_gcodes.end()) return out;
    for (const auto& i : it->second.gcodes)
        if (i.type == CG::PausePrint) out.push_back(i.print_z);
    return out;
}

struct Applied {
    CliResult r;
    std::string in, out;
};

// <steps> is an initializer_list so a one-step manifest stays an array
// (a braced json from a single json would copy it instead).
Applied apply(const std::string& tag, std::initializer_list<json> steps,
              bool dry_run = false,
              const std::function<void(bambu_cli::ProjectState&)>& tweak = {}) {
    Applied a;
    a.in  = make_input("_apause_" + tag + "_in.3mf", tweak);
    a.out = fresh_temp_path("_apause_" + tag + "_out.3mf");
    json ops = json::array();
    for (const json& s : steps) ops.push_back(s);
    const std::string mf = write_manifest("_apause_" + tag + ".json", ops);
    std::vector<std::string> args = {"--json", "project", "apply", a.in,
                                     "--manifest", mf, "--output", a.out};
    if (dry_run) args.push_back("--dry-run");
    a.r = spawn_cli(args);
    return a;
}

json add_pause(const json& extra) {
    json step = {{"op", "plate.add-pause"}, {"plate", P1}};
    step.update(extra);
    return step;
}

} // namespace

TEST_CASE("project apply plate.add-pause: shape errors exit 1",
          "[project_apply][e2e][pause]") {
    const std::vector<json> bad = {
        {{"op", "plate.add-pause"}, {"layers", {13}}},                 // missing plate
        {{"op", "plate.add-pause"}, {"plate", ""}, {"layers", {13}}},  // empty plate
        add_pause({{"layers", 13}}),                                   // not an array
        add_pause({{"layers", {13.5}}}),                               // float
        add_pause({{"layers", {1}}}),                                  // below 2
        add_pause({{"layers", {3000000000LL}}}),                       // above INT_MAX
        add_pause({{"z", {"2.6"}}}),                                   // non-number z
        add_pause(json::object()),                                     // neither
        {{"op", "plate.remove-pause"}, {"plate", P1}, {"all", true}, {"layers", {13}}},
        {{"op", "plate.remove-pause"}, {"plate", P1}},
    };
    const std::string in = make_input("_apause_shape_in.3mf");
    const std::string before = file_bytes(in);
    int i = 0;
    for (const json& step : bad) {
        INFO("step: " << step.dump());
        const std::string mf = write_manifest(
            "_apause_shape_" + std::to_string(i++) + ".json",
            json::array({{{"op", "plate.add"}, {"name", "X"}}, step}));
        auto r = spawn_cli({"--json", "project", "apply", in, "--manifest", mf});
        INFO("stderr: " << r.stderr_text);
        REQUIRE(r.exit_code == 1);
        json e = parse_err(r.stderr_text);
        CHECK(e.at("code") == "usage_error");
        CHECK(e.at("step") == 2);
        CHECK(e.at("op") == step.at("op"));
    }
    REQUIRE(file_bytes(in) == before);
}

TEST_CASE("project apply plate.add-pause: union of layers and z, then remove-pause",
          "[project_apply][e2e][pause]") {
    auto a = apply("union", {
        add_pause({{"layers", {20, 13, 30}}, {"z", {3}}}),
        {{"op", "plate.remove-pause"}, {"plate", P1}, {"z", {6.0}}},
    });
    INFO("stderr: " << a.r.stderr_text);
    REQUIRE(a.r.exit_code == 0);
    json j = json::parse(a.r.stdout_text);
    CHECK(j.at("data").at("steps_applied") == 2);
    const auto zs = pause_zs(a.out, 0);
    REQUIRE(zs.size() == 3);
    CHECK(zs[0] == Approx(2.6).margin(1e-9));
    CHECK(zs[1] == Approx(3.0).margin(1e-9));
    CHECK(zs[2] == Approx(4.0).margin(1e-9));

    auto b = apply("all", {
        add_pause({{"layers", {13}}}),
        {{"op", "plate.remove-pause"}, {"plate", P1}, {"all", true}},
    });
    INFO("stderr: " << b.r.stderr_text);
    REQUIRE(b.r.exit_code == 0);
    CHECK(pause_zs(b.out, 0).empty());
}

TEST_CASE("project apply: semantic pause errors keep their exit codes",
          "[project_apply][e2e][pause]") {
    auto a = apply("dup", {add_pause({{"layers", {13}}}), add_pause({{"z", {2.6}}})});
    CHECK(a.r.exit_code == 5);
    auto b = apply("noplate", {{{"op", "plate.add-pause"}, {"plate", "nope"},
                                {"layers", {13}}}});
    CHECK(b.r.exit_code == 6);
    auto c = apply("top", {add_pause({{"layers", {60}}})});
    CHECK(c.r.exit_code == 7);
    auto d = apply("rmnone", {{{"op", "plate.remove-pause"}, {"plate", P1},
                               {"layers", {13}}}});
    CHECK(d.r.exit_code == 6);
    for (const auto* x : {&a, &b, &c, &d})
        CHECK_FALSE(fs::exists(x->out));
}

TEST_CASE("project apply: removing the tall object after add-pause exits 7",
          "[project_apply][e2e][pause][recheck]") {
    const bool dry = GENERATE(false, true);
    INFO("dry-run: " << dry);
    auto a = apply(dry ? "tall_dry" : "tall", {
        {{"op", "plate.add"}, {"name", "X"}},
        add_pause({{"layers", {40}}}),                 // z 8.0: valid with the tall box
        {{"op", "object.remove"}, {"name", "tall"}},   // top layer drops to 25
    }, dry);
    INFO("stderr: " << a.r.stderr_text);
    REQUIRE(a.r.exit_code == 7);
    json e = parse_err(a.r.stderr_text);
    CHECK(e.at("status") == "error");
    CHECK(e.at("code") == "invalid_state");
    CHECK(e.at("step") == 2);
    CHECK(e.at("op") == "plate.add-pause");
    CHECK(e.at("message").get<std::string>().find("step 2 (op 'plate.add-pause')") == 0);
    CHECK_FALSE(fs::exists(a.out));
}

TEST_CASE("project apply: print_sequence by object after add-pause exits 7",
          "[project_apply][e2e][pause][recheck]") {
    const bool dry = GENERATE(false, true);
    INFO("dry-run: " << dry);
    auto a = apply(dry ? "seq_dry" : "seq", {
        add_pause({{"layers", {13}}}),
        {{"op", "config.set"}, {"key", "print_sequence"}, {"value", "by object"}},
    }, dry);
    INFO("stderr: " << a.r.stderr_text);
    REQUIRE(a.r.exit_code == 7);
    json e = parse_err(a.r.stderr_text);
    CHECK(e.at("step") == 1);
    CHECK(e.at("op") == "plate.add-pause");
    CHECK_FALSE(fs::exists(a.out));
}

TEST_CASE("project apply: in-place recheck failure leaves the input unchanged",
          "[project_apply][e2e][pause][recheck]") {
    const std::string in = make_input("_apause_inplace_in.3mf");
    const std::string before = file_bytes(in);
    const std::string mf = write_manifest("_apause_inplace.json", json::array({
        add_pause({{"layers", {40}}}),
        {{"op", "object.remove"}, {"name", "tall"}},
    }));
    auto r = spawn_cli({"--json", "project", "apply", in, "--manifest", mf});
    INFO("stderr: " << r.stderr_text);
    REQUIRE(r.exit_code == 7);
    REQUIRE(file_bytes(in) == before);
}

TEST_CASE("project apply: re-check drops removed pauses and removed plates",
          "[project_apply][e2e][pause][recheck]") {
    SECTION("pause removed by a later remove-pause") {
        auto a = apply("dropped", {
            add_pause({{"layers", {40}}}),
            {{"op", "plate.remove-pause"}, {"plate", P1}, {"layers", {40}}},
            {{"op", "object.remove"}, {"name", "tall"}},
        });
        INFO("stderr: " << a.r.stderr_text);
        REQUIRE(a.r.exit_code == 0);
        CHECK(pause_zs(a.out, 0).empty());
    }
    SECTION("plate removed after the add, then a plate added (address reuse)") {
        const std::string stl = canonical_committed_stl_dir() + "/cube.stl";
        auto a = apply("plate", {
            {{"op", "plate.add"}, {"name", "P2"}},
            {{"op", "object.add"}, {"plate", "P2"}, {"stl", stl}, {"name", "c2"}},
            {{"op", "plate.add-pause"}, {"plate", "P2"}, {"layers", {13}}},
            {{"op", "object.remove"}, {"name", "c2"}},   // P2 has nothing to print
            {{"op", "plate.remove"}, {"name", "P2"}},
            {{"op", "plate.add"}, {"name", "P3"}},
        });
        INFO("stderr: " << a.r.stderr_text);
        REQUIRE(a.r.exit_code == 0);
        CHECK(pause_zs(a.out, 0).empty());
        CHECK(pause_zs(a.out, 1).empty());
    }
}

TEST_CASE("project apply: pre-existing pauses are not re-checked",
          "[project_apply][e2e][pause][recheck]") {
    // A GUI-style pause far above the top (z 50 on 10 mm objects).
    auto a = apply("preexisting", {
        {{"op", "plate.add"}, {"name", "X"}},
        add_pause({{"layers", {13}}}),
    }, false, [](bambu_cli::ProjectState& s) {
        s.model.plates_custom_gcodes[0].gcodes.push_back({50.0, CG::PausePrint, 1, "", ""});
    });
    INFO("stderr: " << a.r.stderr_text);
    REQUIRE(a.r.exit_code == 0);
    const auto zs = pause_zs(a.out, 0);
    REQUIRE(zs.size() == 2);
    CHECK(zs[0] == Approx(2.6).margin(1e-9));
    CHECK(zs[1] == Approx(50.0).margin(1e-9));
}

// ---------------------------------------------------------------------------
// Re-check: a plate that left grid mode after a grid-mode add
// ---------------------------------------------------------------------------

TEST_CASE("project apply: leaving grid mode after a grid add exits 7",
          "[project_apply][e2e][pause][recheck]") {
    SECTION("raft_layers set after --layer add") {
        auto a = apply("raft", {
            add_pause({{"layers", {13}}}),
            {{"op", "config.set"}, {"key", "raft_layers"}, {"value", "3"}},
        });
        INFO("stderr: " << a.r.stderr_text);
        REQUIRE(a.r.exit_code == 7);
        json e = parse_err(a.r.stderr_text);
        CHECK(e.at("step") == 1);
        CHECK(e.at("op") == "plate.add-pause");
        const std::string m = e.at("message").get<std::string>();
        CHECK(m.find("layer mapping changed since the pause was added: raft_layers > 0") !=
              std::string::npos);
        CHECK(m.find("re-add it with --z") != std::string::npos);
        CHECK_FALSE(fs::exists(a.out));
    }
    SECTION("object layer_height override after --z add made in grid mode") {
        auto a = apply("lh", {
            {{"op", "plate.add"}, {"name", "X"}},
            add_pause({{"z", {2.6}}}),
            {{"op", "config.set"}, {"object", "tall"}, {"key", "layer_height"},
             {"value", "0.1"}},
        }, true);
        INFO("stderr: " << a.r.stderr_text);
        REQUIRE(a.r.exit_code == 7);
        json e = parse_err(a.r.stderr_text);
        CHECK(e.at("step") == 2);
        CHECK(e.at("op") == "plate.add-pause");
        CHECK(e.at("message").get<std::string>().find("overrides layer_height") !=
              std::string::npos);
    }
}

TEST_CASE("project apply: a --z add made in non-grid mode is not grid-checked",
          "[project_apply][e2e][pause][recheck]") {
    auto a = apply("nongrid", {
        {{"op", "config.set"}, {"object", "tall"}, {"key", "layer_height"},
         {"value", "0.1"}},
        add_pause({{"z", {3.05}}}),
        {{"op", "config.set"}, {"key", "raft_layers"}, {"value", "3"}},
    });
    INFO("stderr: " << a.r.stderr_text);
    REQUIRE(a.r.exit_code == 0);
    const auto zs = pause_zs(a.out, 0);
    REQUIRE(zs.size() == 1);
    CHECK(zs[0] == Approx(3.05).margin(1e-9));
}

// ---------------------------------------------------------------------------
// --dry-run runs the save precheck
// ---------------------------------------------------------------------------

TEST_CASE("project apply --dry-run: missing machine_pause_gcode fails as the "
          "real run does", "[project_apply][e2e][pause][dry-run]") {
    // A project that holds a pause but no machine_pause_gcode (as a file
    // from elsewhere might): save one normally, then drop the key from the
    // archive's project settings.
    const std::string in = make_input("_apause_nokey_in.3mf", [](bambu_cli::ProjectState& s) {
        s.model.plates_custom_gcodes[0].gcodes.push_back({2.6, CG::PausePrint, 1, "", ""});
    });
    {
        const auto bytes = read_zip_entry(in, "Metadata/project_settings.config");
        REQUIRE_FALSE(bytes.empty());
        std::istringstream lines(std::string(bytes.begin(), bytes.end()));
        std::string line, kept;
        bool dropped = false;
        while (std::getline(lines, line)) {
            if (line.find("\"machine_pause_gcode\"") != std::string::npos) { dropped = true; continue; }
            kept += line + "\n";
        }
        REQUIRE(dropped);
        bambu_cli_unit::mutate_archive_remove_entry(in, "Metadata/project_settings.config");
        bambu_cli_unit::mutate_archive_add_extra(in, "Metadata/project_settings.config", kept);
    }
    {
        bambu_cli::ProjectState s;
        REQUIRE(bambu_cli::load_project(in, s).ok);
        REQUIRE_FALSE(s.project_config.has("machine_pause_gcode"));
    }
    const std::string before = file_bytes(in);
    const std::string mf = write_manifest("_apause_nokey.json", json::array({
        {{"op", "plate.add"}, {"name", "X"}},
    }));
    const std::string out = fresh_temp_path("_apause_nokey_out.3mf");

    auto real = spawn_cli({"--json", "project", "apply", in, "--manifest", mf,
                           "--output", out});
    auto dry  = spawn_cli({"--json", "project", "apply", in, "--manifest", mf,
                           "--output", out, "--dry-run"});
    INFO("real stderr: " << real.stderr_text);
    INFO("dry stderr: " << dry.stderr_text);
    REQUIRE(real.exit_code == 7);
    REQUIRE(dry.exit_code == 7);
    json er = parse_err(real.stderr_text);
    json ed = parse_err(dry.stderr_text);
    CHECK(er.at("code") == "invalid_state");
    CHECK(ed.at("code") == "invalid_state");
    CHECK(ed.at("message") == er.at("message"));
    CHECK(ed.at("message").get<std::string>().find(
              "machine_pause_gcode missing; plate 1 ('" + P1 + "') has pause items") == 0);
    CHECK(dry.stdout_text.empty());
    CHECK_FALSE(fs::exists(out));
    CHECK(file_bytes(in) == before);
}
