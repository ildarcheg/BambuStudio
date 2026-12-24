// `object add-text` as a user or script runs it.
#include "test_helpers.hpp"

#include <catch2/catch.hpp>
#include <boost/filesystem.hpp>
#include <boost/filesystem/fstream.hpp>
#include <nlohmann/json.hpp>

#include <string>
#include <vector>

using namespace bambu_cli_test;
using Catch::Matchers::Contains;
using nlohmann::json;
namespace fs = boost::filesystem;

namespace {

const std::string PLATE = "Plate 01 test";
const std::string FONT  = std::string(BAMBU_CLI_FONT_DIR) + "/HarmonyOS_Sans_SC_Regular.ttf";

std::string project() {
    const std::string reference = local_reference_3mf_or_skip();
    REQUIRE_FALSE(reference.empty());
    const std::string path = fresh_temp_path("_text.3mf");
    fs::copy_file(reference, path, fs::copy_option::overwrite_if_exists);
    return path;
}

// Options in <extra> come last; the size is left to the caller.
std::vector<std::string> add_text(const std::string& file, const std::vector<std::string>& extra, bool as_json = true) {
    std::vector<std::string> args;
    if (as_json) args.push_back("--json");
    for (const std::string& a : {std::string("object"), std::string("add-text"), file, std::string("--plate"), PLATE,
                                 std::string("--thickness"), std::string("0.8"), std::string("--name"),
                                 std::string("Name")})
        args.push_back(a);
    args.insert(args.end(), extra.begin(), extra.end());
    return args;
}

json listed_text(const std::string& file) {
    const auto r = spawn_cli({"--json", "object", "list", file});
    REQUIRE(r.exit_code == 0);
    const json reply = json::parse(r.stdout_text);
    for (const auto& o : reply["data"]["objects"])
        if (o["name"] == "Name") return o;
    return nullptr;
}

} // namespace

TEST_CASE("object add-text: the envelope case, and what it reports", "[e2e][add_text]") {
    const std::string file = project();
    const auto        r    = spawn_cli(add_text(file, {"--text", "John & Mary", "--font-file", FONT, "--size", "11",
                                                       "--at", "120,130.5", "--rotate", "45", "--mirror"}));
    INFO(r.stderr_text);
    REQUIRE(r.exit_code == 0);
    const json d = json::parse(r.stdout_text)["data"];
    CHECK(d["name"] == "Name");
    CHECK(d["plate"] == PLATE);
    CHECK(d["text"] == "John & Mary");
    CHECK(d["font"] == "HarmonyOS Sans SC");
    CHECK(d.contains("font_installed"));
    CHECK(d["size"].get<double>() == Approx(11.));
    CHECK(d["cap_height"].get<double>() > 5.);
    CHECK(d["width"].get<double>() > d["height"].get<double>());
    CHECK(d["anchor"] == json({120., 130.5}));
    REQUIRE(d["bbox"]["min"].size() == 3);
    REQUIRE(d["bbox"]["max"].size() == 3);
    CHECK(d["bbox"]["min"][0].get<double>() < 120.);
    CHECK(d["bbox"]["max"][0].get<double>() > 120.);
    CHECK(d["bbox"]["max"][2].get<double>() == Approx(0.8).margin(1e-3));
    CHECK(d["rotate"].get<double>() == Approx(45.));
    CHECK(d["mirror"] == true);
    CHECK(d["dry_run"] == false);
    CHECK(d["notes"].size() == (d["font_installed"] == false ? 1 : 0));

    const json o = listed_text(file);
    REQUIRE(o.is_object());
    CHECK(o["text"]["text"] == "John & Mary");
    CHECK(o["text"]["font"] == "HarmonyOS Sans SC");
    CHECK(o["text"]["size"].get<double>() == Approx(11.));
}

TEST_CASE("object add-text: text mode says what was added", "[e2e][add_text]") {
    const std::string file = project();
    const std::string out  = fresh_temp_path("_text_out.3mf");
    const auto        before = fs::last_write_time(file);
    const auto r = spawn_cli(add_text(file, {"--text", "John", "--font-file", FONT, "--size", "11", "--bold",
                                             "--output", out}, false));
    INFO(r.stderr_text);
    REQUIRE(r.exit_code == 0);
    CHECK_THAT(r.stdout_text, Contains("text added: Name -> " + out));
    CHECK_THAT(r.stdout_text, Contains("note: "));
    CHECK(fs::exists(out));
    CHECK(fs::last_write_time(file) == before);
}

TEST_CASE("object add-text --dry-run: the same report, nothing written", "[e2e][add_text]") {
    const std::string              file = project();
    const std::vector<std::string> options{"--text", "John &\\nMary", "--font-file", FONT, "--fit", "60x20",
                                           "--rotate", "45", "--mirror"};
    const auto size   = fs::file_size(file);
    const auto stamp  = fs::last_write_time(file);
    auto       dry_options = options;
    dry_options.push_back("--dry-run");
    const auto dry = spawn_cli(add_text(file, dry_options));
    INFO(dry.stderr_text);
    REQUIRE(dry.exit_code == 0);
    CHECK(fs::file_size(file) == size);
    CHECK(fs::last_write_time(file) == stamp);
    CHECK(listed_text(file).is_null());

    const auto real = spawn_cli(add_text(file, options));
    REQUIRE(real.exit_code == 0);
    CHECK(listed_text(file).is_object());
    json a = json::parse(dry.stdout_text)["data"], b = json::parse(real.stdout_text)["data"];
    CHECK(a["dry_run"] == true);
    CHECK(b["dry_run"] == false);
    a.erase("dry_run");
    b.erase("dry_run");
    CHECK(a == b);
    CHECK(a["text"] == "John &\nMary");
    CHECK(a["width"].get<double>() <= 60.);
    CHECK(a["height"].get<double>() <= 20.);
}

TEST_CASE("object add-text --cap-height", "[e2e][add_text]") {
    const auto r = spawn_cli(add_text(project(), {"--text", "John", "--font-file", FONT, "--cap-height", "9",
                                                  "--dry-run"}));
    INFO(r.stderr_text);
    REQUIRE(r.exit_code == 0);
    const double cap = json::parse(r.stdout_text)["data"]["cap_height"].get<double>();
    CHECK(cap <= 9.);
    CHECK(cap > 8.9);
}

TEST_CASE("object add-text: exit codes, and the file stays as it was", "[e2e][add_text]") {
    const std::string file  = project();
    const auto        stamp = fs::last_write_time(file);
    const std::vector<std::string> ok{"--text", "John", "--font-file", FONT};
    const auto expect = [&](int code, std::vector<std::string> options) {
        std::string line;
        for (const auto& o : options) line += o + " ";
        INFO(line);
        const auto r = spawn_cli(add_text(file, options));
        INFO(r.stderr_text);
        CHECK(r.exit_code == code);
        CHECK(json::parse(r.stderr_text)["status"] == "error");
        CHECK(fs::last_write_time(file) == stamp);
    };
    const auto with = [&](std::vector<std::string> more) {
        std::vector<std::string> all = ok;
        all.insert(all.end(), more.begin(), more.end());
        return all;
    };
    expect(1, with({}));                                              // no size
    expect(1, with({"--size", "11", "--fit", "60x20"}));
    expect(1, with({"--size", "11", "--cap-height", "9"}));
    expect(1, with({"--fit", "60"}));
    expect(1, with({"--fit", "60x"}));
    expect(1, with({"--fit", "60x20x5"}));
    expect(1, with({"--size", "11", "--at", "1"}));
    expect(1, with({"--size", "11", "--at", "1,2,3"}));
    expect(1, with({"--size", "11", "--align", "top"}));
    expect(1, with({"--size", "11", "--valign", "left"}));
    expect(1, with({"--size", "11", "--font", "Arial"}));             // two fonts
    expect(1, {"--text", "John", "--size", "11"});                    // no font
    expect(1, {"--text", " ", "--font-file", FONT, "--size", "11"});
    expect(1, with({"--size", "11", "--rotate", "200"}));
    expect(2, {"--text", "John", "--font-file", "no-such-font.ttf", "--size", "11"});
    expect(4, {"--text", "John \xE0\xB8\x81", "--font-file", FONT, "--size", "11"});
    expect(4, {"--text", "John", "--size", "11", "--font", "No Such Font"});
    expect(9, with({"--size", "11", "--at", "1,1"}));
    CHECK(spawn_cli({"object", "add-text", file, "--plate", "No such plate", "--text", "John", "--font-file", FONT,
                     "--size", "11", "--thickness", "0.8"}).exit_code == 6);
    CHECK(fs::last_write_time(file) == stamp);
}

TEST_CASE("object list: shows which objects are texts", "[e2e][add_text][object_list]") {
    const std::string file = project();
    REQUIRE(spawn_cli(add_text(file, {"--text", "John &\\nMary", "--font-file", FONT, "--size", "11"})).exit_code == 0);
    REQUIRE(spawn_cli({"object", "add", file, "--plate", PLATE, "--stl",
                       std::string(BAMBU_CLI_FIXTURE_STL_DIR) + "/cube.stl", "--name", "cube"}).exit_code == 0);
    const auto text = spawn_cli({"object", "list", file});
    REQUIRE(text.exit_code == 0);
    CHECK_THAT(text.stdout_text, Contains("] Name (extruder=1) text=\"John &\\nMary\" font=\"HarmonyOS Sans SC\" size=11"));
    CHECK_THAT(text.stdout_text, Contains("] cube (extruder=1)\n") || Contains("] cube (extruder=1)\r\n"));
    const json reply = json::parse(spawn_cli({"--json", "object", "list", file}).stdout_text);
    REQUIRE(reply["data"]["objects"].size() == 2);
    for (const auto& o : reply["data"]["objects"])
        CHECK(o.contains("text") == (o["name"] == "Name"));
}

// Scripts work through manifests, where the verb's own output is not seen.
TEST_CASE("project apply: passes on the notes of object.add-text", "[e2e][add_text][project_apply]") {
    const std::string file     = project();
    const std::string manifest = fresh_temp_path("_notes.json");
    const auto        apply    = [&](bool bold, bool as_json) {
        const json step = {{"op", "object.add-text"}, {"plate", PLATE}, {"text", "John"}, {"font_file", FONT},
                           {"size", 11}, {"thickness", 0.8}, {"bold", bold}};
        const json m    = {{"version", 1}, {"operations", {{{"op", "plate.unlock"}, {"plate", PLATE}}, step}}};
        fs::ofstream(manifest) << m.dump();
        std::vector<std::string> args{"project", "apply", file, "--manifest", manifest, "--dry-run"};
        if (as_json) args.insert(args.begin(), "--json");
        const auto r = spawn_cli(args);
        INFO(r.stderr_text);
        REQUIRE(r.exit_code == 0);
        return r.stdout_text;
    };
    const auto notes = [&](bool bold) {
        const json reply = json::parse(apply(bold, true));
        return reply["data"].contains("notes") ? reply["data"]["notes"].size() : size_t(0);
    };
    CHECK(notes(true) == notes(false) + 1);
    CHECK_THAT(apply(true, false), Contains("note: step 2 (op 'object.add-text'): ") && Contains("bold"));
}
