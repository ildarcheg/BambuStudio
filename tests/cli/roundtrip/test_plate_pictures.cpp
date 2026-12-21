// Plate pictures through load -> mutate -> save: kept exactly while they
// still show the plate, dropped with their metadata when they do not, and
// replaced by set_plate_thumbnail. The committed fixtures hold only fully
// transparent pictures, which hide a flip or a mix-up between plates, so
// every case here builds a project with its own asymmetric ones.
#include "picture_helpers.hpp"
#include "test_helpers.hpp"
#include "unit/unit_helpers.hpp"

#include "exceptions.hpp"
#include "io.hpp"
#include "plate_pictures.hpp"
#include "project_ops.hpp"

#include <catch2/catch.hpp>
#include <boost/filesystem.hpp>
#include <boost/nowide/fstream.hpp>

#include <functional>
#include <iterator>
#include <regex>
#include <string>
#include <vector>

using namespace bambu_cli;
using namespace bambu_cli_test;
using Strings = std::vector<std::string>;

namespace {

const std::string P1 = "Plate 01 test";
const std::string P2 = "Second";
const Strings ALL = {"thumbnail_file", "thumbnail_no_light_file", "top_file", "pick_file"};

std::string stl(const char* name) { return canonical_committed_stl_dir() + "/" + name; }
std::string png_file(const Picture& p) { return write_temp(encode_png(p), ".png"); }

Picture main_picture(int plate)  { return make_picture(512, 512, uint8_t(10 * plate)); }
Picture extra_picture(int plate, int k) { return make_picture(128, 128, uint8_t(10 * plate + k)); }

void save(const ProjectState& s, const std::string& path) {
    auto r = save_project(s, path);
    INFO("save_project: " << r.error_message);
    REQUIRE(r.ok);
}

void load(const std::string& path, ProjectState& s) {
    auto r = load_project(path, s);
    INFO("load_project: " << r.error_message);
    REQUIRE(r.ok);
}

// A project as Bambu Studio leaves it: cube on P1, cone on P2, and all four
// pictures with their metadata on both plates.
std::string finished_project() {
    ProjectState s;
    load(canonical_committed_3mf(), s);
    add_object_to_plate(s, P1, stl("cube.stl"), "cube");
    add_plate(s, P2);
    add_object_to_plate(s, P2, stl("cone.stl"), "cone");
    for (int i = 0; i < 2; ++i) {
        Slic3r::PlateData& pd = *s.plate_data[i];
        REQUIRE(set_plate_thumbnail(s, pd.plate_name, png_file(main_picture(i + 1))) == 512);
        pd.no_light_thumbnail_file = png_file(extra_picture(i + 1, 1));
        pd.top_file                = png_file(extra_picture(i + 1, 2));
        pd.pick_file               = png_file(extra_picture(i + 1, 3));
    }
    const std::string path = fresh_temp_path(".3mf");
    save(s, path);
    return path;
}

Picture entry(const std::string& project, const std::string& name) {
    INFO("entry " << name);
    return decode_picture(read_zip_entry(project, "Metadata/" + name));
}

bool has_entry(const std::string& project, const std::string& name) {
    return !read_zip_entry(project, "Metadata/" + name).empty();
}

// The identify_id of every object in <project>, in file order. The colours of
// a pick picture are these ids.
Strings object_ids(const std::string& project) {
    const auto        raw = read_zip_entry(project, "Metadata/model_settings.config");
    const std::string xml(raw.begin(), raw.end());
    const std::regex  re("key=\"identify_id\" value=\"([0-9]+)\"");
    Strings ids;
    for (std::sregex_iterator it(xml.begin(), xml.end(), re), end; it != end; ++it)
        ids.push_back((*it)[1].str());
    return ids;
}

// Archive plate <n> carries the pictures finished_project gave plate <from>.
void require_pictures(const std::string& project, int n, int from) {
    const std::string N = std::to_string(n);
    INFO("plate " << n << " should show the pictures of plate " << from);
    REQUIRE(entry(project, "plate_" + N + ".png") == main_picture(from));
    REQUIRE(entry(project, "plate_no_light_" + N + ".png") == extra_picture(from, 1));
    REQUIRE(entry(project, "top_" + N + ".png") == extra_picture(from, 2));
    REQUIRE(entry(project, "pick_" + N + ".png") == extra_picture(from, 3));
    REQUIRE(picture_entries(project, n) == ALL);
}

// Archive plate <n> has the placeholder and names no picture.
void require_no_pictures(const std::string& project, int n) {
    const std::string N = std::to_string(n);
    INFO("plate " << n << " should have no pictures");
    REQUIRE(entry(project, "plate_" + N + ".png") == placeholder_picture());
    REQUIRE(entry(project, "plate_" + N + "_small.png") == placeholder_picture());
    REQUIRE_FALSE(has_entry(project, "plate_no_light_" + N + ".png"));
    REQUIRE_FALSE(has_entry(project, "top_" + N + ".png"));
    REQUIRE_FALSE(has_entry(project, "pick_" + N + ".png"));
    REQUIRE(picture_entries(project, n).empty());
}

} // namespace

TEST_CASE("plate pictures: kept pixel for pixel by edits that do not change the plate",
          "[roundtrip][plate_pictures]") {
    const std::string in = finished_project();
    require_pictures(in, 1, 1);
    require_pictures(in, 2, 2);

    const std::vector<std::pair<const char*, std::function<void(ProjectState&)>>> edits = {
        {"nothing",          [](ProjectState&) {}},
        {"plate add",        [](ProjectState& s) { add_plate(s, "Third"); }},
        {"plate rename",     [](ProjectState& s) { rename_plate(s, P2, "Other"); }},
        {"print setting",    [](ProjectState& s) { config_set(s, "", "layer_height", "0.16"); }},
        {"pause",            [](ProjectState& s) { add_pauses(s, P1, {5}, {}); }},
        // The parts already are where these put them.
        {"plate center",     [](ProjectState& s) { plate_center(s, P1); }},
        {"plate drop-to-bed", [](ProjectState& s) { plate_drop_to_bed(s, P2); }},
    };
    for (const auto& [name, edit] : edits) {
        INFO("edit: " << name);
        ProjectState s;
        load(in, s);
        edit(s);
        const std::string out = fresh_temp_path(".3mf");
        save(s, out);
        require_pictures(out, 1, 1);
        require_pictures(out, 2, 2);
    }
}

TEST_CASE("plate pictures: the small picture has the orientation of the big one",
          "[roundtrip][plate_pictures]") {
    const std::string in = finished_project();
    const Picture small = entry(in, "plate_1_small.png");
    REQUIRE(small.width == 128);
    // make_picture: red grows to the right, green grows downwards.
    auto at = [&](unsigned x, unsigned y, int c) { return int(small.rgba[(y * 128 + x) * 4 + c]); };
    REQUIRE(at(2, 2, 0) < 20);
    REQUIRE(at(2, 2, 1) < 20);
    REQUIRE(at(125, 2, 0) > 235);
    REQUIRE(at(2, 125, 1) > 235);
}

TEST_CASE("plate pictures: dropped when the plate changes, other plates keep theirs",
          "[roundtrip][plate_pictures]") {
    const std::string in = finished_project();

    const std::vector<std::pair<const char*, std::function<void(ProjectState&)>>> edits = {
        {"object add",    [](ProjectState& s) { add_object_to_plate(s, P1, stl("cylinder.stl"), "x"); }},
        {"object remove", [](ProjectState& s) { remove_object(s, "cube"); }},
        {"same shape replaced in place", [](ProjectState& s) {
             remove_object(s, "cube");
             add_object_to_plate(s, P1, stl("cube.stl"), "cube");
         }},
        {"part moved", [](ProjectState& s) {
             auto* inst = s.model.objects[0]->instances[0];
             inst->set_offset(inst->get_offset() + Slic3r::Vec3d(5, 0, 0));
         }},
        {"part rotated", [](ProjectState& s) {
             s.model.objects[0]->instances[0]->set_rotation(Slic3r::Vec3d(0, 0, 0.5));
         }},
    };
    for (const auto& [name, edit] : edits) {
        INFO("edit: " << name);
        ProjectState s;
        load(in, s);
        REQUIRE(s.model.objects[0]->name == "cube");
        edit(s);
        const std::string out = fresh_temp_path(".3mf");
        save(s, out);
        require_no_pictures(out, 1);
        require_pictures(out, 2, 2);

        // They stay gone: nothing brings them back on the next save.
        ProjectState again;
        load(out, again);
        const std::string out2 = fresh_temp_path(".3mf");
        save(again, out2);
        require_no_pictures(out2, 1);
        require_pictures(out2, 2, 2);
    }
}

TEST_CASE("plate pictures: a filament colour change drops them",
          "[roundtrip][plate_pictures]") {
    const std::string in = finished_project();
    ProjectState s;
    load(in, s);
    auto* colours = s.project_config.option<Slic3r::ConfigOptionStrings>("filament_colour");
    REQUIRE(colours != nullptr);
    REQUIRE(!colours->values.empty());

    SECTION("the colour of the parts' filament") {
        colours->values[0] = colours->values[0] == "#123456" ? "#654321" : "#123456";
        REQUIRE(plate_pictures_stale(s, *s.plate_data[0]));
        REQUIRE(plate_pictures_stale(s, *s.plate_data[1]));
    }
    SECTION("one object moved to a filament of another colour") {
        colours->values = {colours->values[0], colours->values[0], "#123456"};
        s.model.objects[0]->config.set("extruder", 2);
        REQUIRE_FALSE(plate_pictures_stale(s, *s.plate_data[0]));   // same colour
        s.model.objects[0]->config.set("extruder", 3);
        REQUIRE(plate_pictures_stale(s, *s.plate_data[0]));
        REQUIRE_FALSE(plate_pictures_stale(s, *s.plate_data[1]));
    }
}

TEST_CASE("plate pictures: an empty template plate loses its pictures when filled",
          "[roundtrip][plate_pictures]") {
    REQUIRE(picture_entries(canonical_committed_3mf(), 1) == ALL);
    ProjectState s;
    load(canonical_committed_3mf(), s);
    add_object_to_plate(s, P1, stl("cube.stl"), "cube");
    const std::string out = fresh_temp_path(".3mf");
    save(s, out);
    require_no_pictures(out, 1);
}

TEST_CASE("plate pictures: follow their plate when an earlier plate is removed",
          "[roundtrip][plate_pictures]") {
    const std::string in = finished_project();
    ProjectState s;
    load(in, s);
    const Strings before = object_ids(in);
    REQUIRE(before.size() == 2);
    REQUIRE(before[0] != before[1]);
    remove_object(s, "cube");
    remove_plate(s, P1);
    REQUIRE(s.picture_views.size() == 1);
    const std::string out = fresh_temp_path(".3mf");
    save(s, out);
    require_pictures(out, 1, 2);
    // The kept pick picture still means the cone.
    REQUIRE(object_ids(out) == Strings{before[1]});

    // A new object gets an id of its own.
    ProjectState again;
    load(out, again);
    add_object_to_plate(again, P2, stl("cube.stl"), "cube");
    save(again, out);
    const Strings after = object_ids(out);
    REQUIRE(after.size() == 2);
    REQUIRE(after[0] == before[1]);
    REQUIRE(after[1] != before[1]);
}

TEST_CASE("plate pictures: an unreadable picture in the project becomes the placeholder",
          "[roundtrip][plate_pictures]") {
    const std::string in = finished_project();
    auto png = read_zip_entry(in, "Metadata/plate_1.png");
    png.resize(png.size() / 2);
    bambu_cli_unit::mutate_archive_remove_entry(in, "Metadata/plate_1.png");
    bambu_cli_unit::mutate_archive_add_extra(in, "Metadata/plate_1.png",
                                             std::string(png.begin(), png.end()));
    ProjectState s;
    load(in, s);
    const std::string out = fresh_temp_path(".3mf");
    save(s, out);
    require_no_pictures(out, 1);
    require_pictures(out, 2, 2);
}

TEST_CASE("set_plate_thumbnail: replaces the main picture only",
          "[roundtrip][plate_pictures]") {
    const std::string in = finished_project();
    const Picture mine = make_picture(256, 256, 200);

    SECTION("the plate is unchanged: the other pictures stay") {
        ProjectState s;
        load(in, s);
        REQUIRE(set_plate_thumbnail(s, P1, png_file(mine)) == 256);
        const std::string out = fresh_temp_path(".3mf");
        save(s, out);
        REQUIRE(entry(out, "plate_1.png") == mine);
        REQUIRE(entry(out, "top_1.png") == extra_picture(1, 2));
        REQUIRE(picture_entries(out, 1) == ALL);
        require_pictures(out, 2, 2);
    }
    SECTION("the plate changed before: the stale ones go") {
        ProjectState s;
        load(in, s);
        add_object_to_plate(s, P1, stl("cylinder.stl"), "x");
        set_plate_thumbnail(s, P1, png_file(mine));
        const std::string out = fresh_temp_path(".3mf");
        save(s, out);
        REQUIRE(entry(out, "plate_1.png") == mine);
        REQUIRE_FALSE(has_entry(out, "top_1.png"));
        REQUIRE(picture_entries(out, 1) == Strings{"thumbnail_file"});

        ProjectState again;
        load(out, again);
        const std::string out2 = fresh_temp_path(".3mf");
        save(again, out2);
        REQUIRE(entry(out2, "plate_1.png") == mine);
        REQUIRE(picture_entries(out2, 1) == Strings{"thumbnail_file"});
    }
    SECTION("the plate changes afterwards: the supplied one goes too") {
        ProjectState s;
        load(in, s);
        set_plate_thumbnail(s, P1, png_file(mine));
        add_object_to_plate(s, P1, stl("cylinder.stl"), "x");
        const std::string out = fresh_temp_path(".3mf");
        save(s, out);
        require_no_pictures(out, 1);
    }
    SECTION("a plate added by the same run") {
        ProjectState s;
        load(in, s);
        add_plate(s, "Third");
        add_object_to_plate(s, "Third", stl("cylinder.stl"), "x");
        set_plate_thumbnail(s, "Third", png_file(mine));
        const std::string out = fresh_temp_path(".3mf");
        save(s, out);
        REQUIRE(entry(out, "plate_3.png") == mine);
        REQUIRE(picture_entries(out, 3) == Strings{"thumbnail_file"});
    }
}

TEST_CASE("set_plate_thumbnail: refuses bad input and changes nothing",
          "[roundtrip][plate_pictures]") {
    const std::string in = finished_project();
    ProjectState s;
    load(in, s);
    const std::string good = png_file(make_picture(128, 128));

    REQUIRE_THROWS_AS(set_plate_thumbnail(s, "", good), std::invalid_argument);
    REQUIRE_THROWS_AS(set_plate_thumbnail(s, "No such plate", good), std::out_of_range);
    REQUIRE_THROWS_AS(set_plate_thumbnail(s, P1, good + ".missing"), FileNotFoundError);
    REQUIRE_THROWS_AS(set_plate_thumbnail(s, P1, canonical_committed_stl_dir()), FileNotFoundError);

    REQUIRE_THROWS_AS(set_plate_thumbnail(s, P1, stl("cube.stl")), BadThumbnailImage);
    REQUIRE_THROWS_AS(set_plate_thumbnail(s, P1, canonical_committed_stl_dir() + "/../cover_smoke.jpg"),
                      BadThumbnailImage);
    REQUIRE_THROWS_AS(set_plate_thumbnail(s, P1, write_temp({}, ".png")), BadThumbnailImage);
    auto cut = encode_png(make_picture(128, 128));
    cut.resize(cut.size() / 2);
    REQUIRE_THROWS_AS(set_plate_thumbnail(s, P1, write_temp(cut, ".png")), BadThumbnailImage);
    REQUIRE_THROWS_WITH(set_plate_thumbnail(s, P1, png_file(make_picture(256, 128))),
                        Catch::Contains("256x128"));
    REQUIRE_THROWS_WITH(set_plate_thumbnail(s, P1, png_file(make_picture(200, 200))),
                        Catch::Contains("200x200") && Catch::Contains("multiple of 128"));
    REQUIRE_THROWS_AS(set_plate_thumbnail(s, P1, png_file(make_picture(64, 64))), BadThumbnailImage);

    const std::string out = fresh_temp_path(".3mf");
    save(s, out);
    require_pictures(out, 1, 1);
}

// The cover tests check only the first bytes of cover_smoke.png. Until
// 2026-12-21 it was a 1x1 PNG whose pixel data did not decompress, and they
// never noticed. This reads it as a real picture.
TEST_CASE("set_plate_thumbnail: the committed cover_smoke.png is a readable picture",
          "[roundtrip][plate_pictures]") {
    const std::string png = canonical_committed_stl_dir() + "/../cover_smoke.png";
    boost::nowide::ifstream in(png, std::ios::binary);
    REQUIRE(in);
    const std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)),
                                     std::istreambuf_iterator<char>());
    ProjectState s;
    load(canonical_committed_3mf(), s);
    add_object_to_plate(s, P1, stl("cube.stl"), "cube");
    REQUIRE(set_plate_thumbnail(s, P1, png) == 128);
    const std::string out = fresh_temp_path(".3mf");
    save(s, out);
    REQUIRE(entry(out, "plate_1.png") == decode_picture(bytes));
}

TEST_CASE("decode_png: every colour type, rows bottom-up, size limit",
          "[roundtrip][plate_pictures]") {
    const Picture p = make_picture(128, 128, 9);
    // Channel <c> of the pixel at column x, row y counted from the top.
    auto px = [](const Slic3r::ThumbnailData& t, unsigned x, unsigned y, int c) {
        return int(t.pixels[((t.height - 1 - y) * t.width + x) * 4 + c]);
    };
    Slic3r::ThumbnailData td;
    const unsigned x = 100, y = 30;
    const uint8_t* want = &p.rgba[(y * 128 + x) * 4];

    for (PngKind kind : {PngKind::Rgba8, PngKind::Rgb8}) {
        const auto png = encode_png(p, kind);
        REQUIRE(decode_png(png.data(), png.size(), td));
        REQUIRE(td.is_valid());
        REQUIRE(px(td, x, y, 0) == want[0]);
        REQUIRE(px(td, x, y, 1) == want[1]);
        REQUIRE(px(td, x, y, 3) == (kind == PngKind::Rgba8 ? want[3] : 255));
    }
    auto png = encode_png(p, PngKind::Gray8);
    REQUIRE(decode_png(png.data(), png.size(), td));
    REQUIRE(px(td, x, y, 0) == want[0]);
    REQUIRE(px(td, x, y, 2) == want[0]);

    png = encode_png(p, PngKind::Palette8);
    REQUIRE(decode_png(png.data(), png.size(), td));
    REQUIRE(px(td, x, y, 0) == want[0]);
    REQUIRE(px(td, x, y, 1) == 255 - want[0]);
    REQUIRE(px(td, x, y, 2) == 7);

    png = encode_png(p, PngKind::Rgb16);
    REQUIRE(decode_png(png.data(), png.size(), td));
    REQUIRE(td.width == 128);
    REQUIRE(px(td, 120, y, 0) > px(td, 10, y, 0));

    png = encode_png(make_picture(kMaxPictureSide + 1, 1), PngKind::Gray8);
    REQUIRE_FALSE(decode_png(png.data(), png.size(), td));
    REQUIRE_FALSE(td.is_valid());
    REQUIRE_FALSE(decode_png(nullptr, 0, td));
}
