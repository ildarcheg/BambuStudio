// `project apply` with slopes, as a script runs it.
#include "test_helpers.hpp"
#include "unit/unit_helpers.hpp"

#include <catch2/catch.hpp>
#include <boost/filesystem.hpp>
#include <boost/nowide/fstream.hpp>
#include <nlohmann/json.hpp>

#include <string>
#include <vector>

using namespace bambu_cli_test;
using Catch::Matchers::Contains;
using nlohmann::json;
namespace fs = boost::filesystem;

namespace {

const std::string PLATE = "Plate 01 test";
const json        FROM_20 = {{"from", 20}};

struct Apply {
    CliResult   run;
    std::string output;
    json reply() const { return json::parse(run.exit_code == 0 ? run.stdout_text : run.stderr_text); }
};

Apply run_manifest(const std::string& input, const json& steps, const std::vector<std::string>& extra = {}, bool as_json = true) {
    const std::string manifest = fresh_temp_path("_taper.json");
    boost::nowide::ofstream(manifest) << json({{"version", 1}, {"operations", steps}}).dump();
    Apply out;
    out.output = fresh_temp_path("_out.3mf");
    std::vector<std::string> args;
    if (as_json) args.push_back("--json");
    for (const std::string& a : {std::string("project"), std::string("apply"), input, std::string("--manifest"), manifest,
                                 std::string("--output"), out.output})
        args.push_back(a);
    args.insert(args.end(), extra.begin(), extra.end());
    out.run = spawn_cli(args);
    return out;
}

json add_box(const json& more = json::object()) {
    json step = {{"op", "object.add"}, {"plate", PLATE}, {"name", "tower"},
                 {"stl", bambu_cli_unit::write_box_stl("tower", 0, 0, 0, 20, 20, 30)}};
    step.update(more);
    return step;
}

json config(const std::string& key, const std::string& value) {
    return {{"op", "config.set"}, {"key", key}, {"value", value}};
}

void refused(const Apply& a, int step, const std::string& op, const std::string& text) {
    INFO(a.run.stderr_text);
    REQUIRE(a.run.exit_code == 7);
    const json reply = a.reply();
    CHECK(reply["step"] == step);
    CHECK(reply["op"] == op);
    CHECK_THAT(reply["message"].get<std::string>(), Contains(text));
    CHECK_FALSE(fs::exists(a.output));
}

} // namespace

TEST_CASE("project apply: tapers", "[e2e][taper]") {
    const std::string input = local_reference_3mf_or_skip();
    REQUIRE_FALSE(input.empty());
    const json on_bed_later = {{"translate", {{"x", 80}, {"y", 128}}}};
    const json drop         = {{"op", "plate.drop-to-bed"}, {"plate", PLATE}};
    const json set          = {{"op", "object.set-taper"}, {"name", "tower"}, {"taper", FROM_20}};

    SECTION("reported with the step") {
        const json steps = {add_box({{"taper", FROM_20}}), {{"op", "plate.arrange"}, {"plate", PLATE}}};
        const json tower = {{"name", "tower"}, {"from", 20.0}, {"to", 30.0}, {"layer_height", 0.2},
                            {"end_height", 0.08}, {"step", 0.0017}, {"layers", 172}, {"top", 30.0}, {"manifest_step", 1}};
        for (bool dry : {false, true}) {
            CAPTURE(dry);
            const std::vector<std::string> extra = dry ? std::vector<std::string>{"--dry-run"} : std::vector<std::string>{};
            const Apply a = run_manifest(input, steps, extra);
            INFO(a.run.stderr_text);
            REQUIRE(a.run.exit_code == 0);
            CHECK(a.reply()["data"]["tapers"] == json::array({tower}));
            CHECK_FALSE(a.reply()["data"].contains("notes"));
            CHECK(fs::exists(a.output) == !dry);
            CHECK_THAT(run_manifest(input, steps, extra, /*as_json=*/false).run.stdout_text,
                       Contains("\nstep 1: taper: 172 layers; 0.2 mm up to z 20, ") ||
                       Contains("\r\nstep 1: taper: 172 layers; 0.2 mm up to z 20, "));
        }
    }
    SECTION("the numbers are those of the final project") {
        const json steps = {add_box({{"taper", {{"from", 20}, {"to", 24}, {"step", 0.002}}}}), config("precise_z_height", "1")};
        const Apply a = run_manifest(input, steps);
        INFO(a.run.stderr_text);
        REQUIRE(a.run.exit_code == 0);
        const json tower = a.reply()["data"]["tapers"][0];
        CHECK(tower["end_height"] == 0.1432);   // the last five layers are stretched
        CHECK(tower["top"] == 30.0);
        CHECK(tower["to"] == 24.048);
        CHECK(tower["layers"] == 162);
    }
    SECTION("no slope, no key") {
        const Apply a = run_manifest(input, json::array({add_box()}));
        REQUIRE(a.run.exit_code == 0);
        CHECK_FALSE(a.reply()["data"].contains("tapers"));
    }
    SECTION("only the slopes that are still there") {
        const Apply a = run_manifest(input, {add_box({{"taper", FROM_20}}), set, add_box({{"name", "gone"}, {"taper", FROM_20}}),
                                      {{"op", "object.remove-taper"}, {"name", "gone"}}});
        REQUIRE(a.run.exit_code == 0);
        const json data = a.reply()["data"];
        REQUIRE(data["tapers"].size() == 1);
        CHECK(data["tapers"][0]["manifest_step"] == 2);
        CHECK(data["notes"] == json::array({"step 2 (op 'object.set-taper'): object 'tower': replaced the variable layer heights it had"}));
    }
    SECTION("placed with translate: the slope comes after the drop") {
        CHECK(run_manifest(input, {add_box(on_bed_later), drop, set}).run.exit_code == 0);
        json early = on_bed_later;
        early["taper"] = FROM_20;
        refused(run_manifest(input, {add_box(early), drop}), 1, "object.add", "Add it without the slope, run plate drop-to-bed");
    }
    SECTION("a later step that spoils the slope") {
        const json steps = {add_box({{"taper", FROM_20}}), config("layer_height", "0.16")};
        refused(run_manifest(input, steps), 1, "object.add", "old layer height");
        refused(run_manifest(input, steps, {"--dry-run"}), 1, "object.add", "old layer height");
    }
    SECTION("a pause by layer number, then a slope") {
        refused(run_manifest(input, {add_box(), {{"op", "plate.add-pause"}, {"plate", PLATE}, {"layers", json::array({13})}}, set}),
                2, "plate.add-pause", "layer mapping changed");
    }
    SECTION("a slope that was in the input") {
        const Apply first = run_manifest(input, json::array({add_box({{"taper", FROM_20}})}));
        REQUIRE(first.run.exit_code == 0);
        const Apply a = run_manifest(first.output, json::array({config("initial_layer_print_height", "0.24")}));
        INFO(a.run.stderr_text);
        REQUIRE(a.run.exit_code == 0);
        CHECK(a.reply()["data"]["notes"] ==
              json::array({"object 'tower': Bambu Studio will ignore its layer heights (the first layer height changed)"
                           "; run object set-taper again"}));
    }
}
