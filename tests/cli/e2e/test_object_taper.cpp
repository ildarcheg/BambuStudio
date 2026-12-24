// `object add --taper-from`, `object set-taper` and `object remove-taper` as a
// user or script runs them.
#include "test_helpers.hpp"
#include "unit/unit_helpers.hpp"

#include <catch2/catch.hpp>
#include <boost/filesystem.hpp>
#include <boost/nowide/fstream.hpp>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <iterator>
#include <string>
#include <vector>

using namespace bambu_cli_test;
using Catch::Matchers::Contains;
using nlohmann::json;
namespace fs = boost::filesystem;

namespace {

using Args = std::vector<std::string>;

const std::string PLATE = "Plate 01 test";
const std::string LINE_172 =
    "taper: 172 layers; 0.2 mm up to z 20, then about 0.0017 mm thinner per layer up to z 30; the last layer is 0.08 mm";

std::string project() {
    const std::string reference = local_reference_3mf_or_skip();
    REQUIRE_FALSE(reference.empty());
    const std::string path = fresh_temp_path("_taper.3mf");
    fs::copy_file(reference, path, fs::copy_option::overwrite_if_exists);
    return path;
}

std::string box30() { return bambu_cli_unit::write_box_stl("tower", 0, 0, 0, 20, 20, 30); }

Args with(Args args, const Args& extra) {
    args.insert(args.end(), extra.begin(), extra.end());
    return args;
}

Args add(const std::string& file, const Args& extra = {}) {
    return with({"object", "add", file, "--plate", PLATE, "--stl", box30(), "--name", "tower"}, extra);
}

json run_json(const Args& args) {
    const auto r = spawn_cli(with({"--json"}, args));
    INFO(r.stderr_text);
    REQUIRE(r.exit_code == 0);
    return json::parse(r.stdout_text);
}

std::string run_text(const Args& args) {
    const auto r = spawn_cli(args);
    INFO(r.stderr_text);
    REQUIRE(r.exit_code == 0);
    std::string text = r.stdout_text;
    text.erase(std::remove(text.begin(), text.end(), '\r'), text.end());   // Windows line ends
    return text;
}

std::string bytes(const std::string& path) {
    boost::nowide::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

size_t count(const std::string& text, const std::string& part) {
    size_t n = 0;
    for (size_t at = text.find(part); at != std::string::npos; at = text.find(part, at + 1)) ++n;
    return n;
}

} // namespace

TEST_CASE("object add --taper-from", "[e2e][taper]") {
    const std::string file = project();

    const std::string text = run_text(add(file, {"--taper-from", "20"}));
    CHECK_THAT(text, Contains("object added: tower") && Contains(LINE_172));

    const json tower = {{"name", "tower"}, {"from", 20.0}, {"to", 30.0}, {"layer_height", 0.2},
                        {"end_height", 0.08}, {"step", 0.0017}, {"layers", 172}, {"top", 30.0}};
    const json reply = run_json(add(file, {"--taper-from", "20"}));
    CHECK(reply["data"] == json({{"tapers", json::array({tower})}}));

    CHECK(run_json(add(file, {"--taper-from", "20", "--count", "3"}))["data"]["tapers"] ==
          json::array({tower, tower, tower}));
    CHECK(count(run_text(add(file, {"--taper-from", "20", "--count", "3"})), "taper: ") == 1);

    CHECK_FALSE(run_json(add(file)).contains("data"));

    // precise_z_height stretches the last layers, so the slope doesn't end in the last one.
    run_text({"config", "set", file, "--key", "precise_z_height", "--value", "1"});
    CHECK_THAT(run_text(add(file, {"--taper-from", "20", "--taper-to", "24", "--taper-step", "0.002"})),
               Contains("up to z 24.048; the last layer is 0.1432 mm"));
}

TEST_CASE("object set-taper and remove-taper", "[e2e][taper]") {
    const std::string file = project();
    run_text(add(file));
    const std::string plain = run_text({"object", "list", file});
    const Args        set   = {"object", "set-taper", file, "--name", "tower", "--taper-from", "20", "--taper-to", "24",
                               "--taper-step", "0.002"};

    CHECK_THAT(run_text(set), Contains("taper set: tower") && Contains("taper: 162 layers;"));
    const json again = run_json(set)["data"];
    CHECK(again["tapers"][0]["layers"] == 162);
    CHECK(again["tapers"][0]["end_height"] == 0.154);
    CHECK(again["notes"] == json::array({"object 'tower': replaced the variable layer heights it had"}));

    CHECK_THAT(run_text({"object", "list", file}), Contains(" layer-heights=0.154-0.2 layers=162\n"));
    const auto listed = [&] { return json(run_json({"object", "list", file})["data"]["objects"][0]["layer_heights"]); };
    CHECK(listed() == json({{"min", 0.154}, {"max", 0.2}, {"layers", 162}, {"applies", true}}));

    run_text({"config", "set", file, "--key", "initial_layer_print_height", "--value", "0.24"});
    CHECK_THAT(run_text({"object", "list", file}), Contains(" layer-heights=ignored\n"));
    CHECK(listed() == json({{"min", 0.154}, {"max", 0.2}, {"layers", nullptr}, {"applies", false}}));

    CHECK_THAT(run_text({"object", "remove-taper", file, "--name", "tower"}), Contains("taper removed: tower"));
    CHECK(run_text({"object", "list", file}) == plain);
    CHECK_THAT(run_text({"object", "remove-taper", file, "--name", "tower"}),
               Contains("no variable layer heights on: tower"));
}

TEST_CASE("taper: errors write nothing", "[e2e][taper]") {
    const std::string file = project();
    run_text(add(file));
    const std::string before = bytes(file);
    REQUIRE_FALSE(before.empty());
    const std::string other = fresh_temp_path("_never.3mf");

    const auto fails = [&](int code, const Args& args, const std::string& text = "") {
        for (const Args& output : {Args{}, Args{"--output", other}}) {
            const auto r = spawn_cli(with(args, output));
            std::string line;
            for (const std::string& a : args) line += a + " ";
            CAPTURE(line, r.stderr_text);
            CHECK(r.exit_code == code);
            if (!text.empty()) CHECK_THAT(r.stderr_text, Contains(text));
            CHECK(bytes(file) == before);
            CHECK_FALSE(fs::exists(other));
        }
    };
    const Args set = {"object", "set-taper", file, "--name", "tower"};
    fails(1, set, "--taper-from");
    for (const char* option : {"--taper-to", "--taper-step", "--taper-min"})
        fails(1, add(file, {option, "0.1"}), "need --taper-from");
    for (const char* value : {"abc", "nan", "20,5", "-1", "30"}) fails(1, with(set, {"--taper-from", value}));
    fails(1, with(set, {"--taper-from", "20", "--taper-to", "31"}), "31");
    fails(1, with(set, {"--taper-from", "20", "--taper-step", "0"}), "0.0001");
    fails(1, with(set, {"--taper-from", "20", "--taper-min", "0.05"}), "0.08");
    fails(6, {"object", "set-taper", file, "--name", "nobody", "--taper-from", "20"}, "nobody");
    fails(6, {"object", "remove-taper", file, "--name", "nobody"}, "nobody");
    fails(7, add(file, {"--translate", "80,128", "--taper-from", "20"}),
          "Add it without the slope, run plate drop-to-bed, then object set-taper; or place it at z 15");
}

TEST_CASE("taper: both ways out of the bed error work", "[e2e][taper]") {
    const std::string file = project();
    run_text(add(file, {"--translate", "80,128"}));
    const auto sunk = spawn_cli({"object", "set-taper", file, "--name", "tower", "--taper-from", "20"});
    CHECK(sunk.exit_code == 7);
    CHECK_THAT(sunk.stderr_text, Contains("its lowest point is at z -15. Run plate drop-to-bed, then object set-taper"));
    run_text({"plate", "drop-to-bed", file, "--plate", PLATE});
    CHECK_THAT(run_text({"object", "set-taper", file, "--name", "tower", "--taper-from", "20"}), Contains(LINE_172));

    CHECK_THAT(run_text(add(file, {"--translate", "180,128,15", "--taper-from", "20"})), Contains(LINE_172));
}

TEST_CASE("a command that loses a slope says so", "[e2e][taper]") {
    const std::string file = project();
    run_text(add(file, {"--taper-from", "20"}));
    const std::string lost = "object 'tower': Bambu Studio will ignore its layer heights (the first layer height changed)"
                             "; run object set-taper again";
    const std::string out  = fresh_temp_path("_lost.3mf");
    const Args        first_layer = {"config", "set", file, "--key", "initial_layer_print_height", "--value", "0.24",
                                     "--output", out};
    CHECK_THAT(run_text(first_layer), Contains("config set: ") && Contains("\nnote: " + lost + "\n"));
    CHECK(run_json(first_layer)["data"] == json({{"notes", json::array({lost})}}));

    CHECK_THAT(run_text({"plate", "arrange", file, "--plate", PLATE}), !Contains("note:"));
    CHECK_FALSE(run_json({"plate", "drop-to-bed", file, "--plate", PLATE}).contains("data"));

    // A command with notes of its own keeps them, once.
    const json notes = run_json({"object", "add-text", file, "--plate", PLATE, "--text", "John", "--font-file",
                                 std::string(BAMBU_CLI_FONT_DIR) + "/HarmonyOS_Sans_SC_Regular.ttf", "--size", "11",
                                 "--thickness", "0.8", "--at", "60,60", "--bold"})["data"]["notes"];
    REQUIRE(notes.size() == 1);
    CHECK_THAT(notes[0].get<std::string>(), Contains("bold"));
}
