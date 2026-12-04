// Where `object add` puts a part, checked on the part's world bounding box.
//
// The committed fixture STLs are all centred on their own origin, which hid
// a placement bug until 2026-12-04: load_stl keeps the STL's bbox centre c
// in the volume offset, and add_object_to_plate added the instance pose on
// top of it. An auto-placed part ended up displaced by c (floating, or off
// the plate centre), and a manual --translate was checked against a bbox
// that was not where the part went. These cases use generated off-centre
// boxes, like the CAD exports real users have (origin at a corner, or the
// part far above z=0).

#include <catch2/catch.hpp>
#include "unit_helpers.hpp"
#include "../test_helpers.hpp"
#include "io.hpp"
#include "project_ops.hpp"
#include "exceptions.hpp"

#include "libslic3r/Model.hpp"
#include "libslic3r/PrintConfig.hpp"

#include <boost/filesystem.hpp>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <string>

using bambu_cli::ProjectState;

namespace {

const std::string REF_PLATE_1 = "Plate 01 test";

// Binary STL of the axis-aligned box [x0,x1] x [y0,y1] x [z0,z1].
std::string write_box_stl(const std::string& tag,
                          float x0, float y0, float z0,
                          float x1, float y1, float z1) {
    const std::string path = bambu_cli_test::fresh_temp_path("_" + tag + ".stl");
    const float v[8][3] = {{x0, y0, z0}, {x1, y0, z0}, {x1, y1, z0}, {x0, y1, z0},
                           {x0, y0, z1}, {x1, y0, z1}, {x1, y1, z1}, {x0, y1, z1}};
    const int f[12][3] = {{0, 2, 1}, {0, 3, 2}, {4, 5, 6}, {4, 6, 7}, {0, 1, 5}, {0, 5, 4},
                          {1, 2, 6}, {1, 6, 5}, {2, 3, 7}, {2, 7, 6}, {3, 0, 4}, {3, 4, 7}};
    std::ofstream os(path, std::ios::binary);
    char header[80] = {};
    os.write(header, sizeof(header));
    const uint32_t n = 12;
    os.write(reinterpret_cast<const char*>(&n), sizeof(n));
    for (const auto& tri : f) {
        const float normal[3] = {0, 0, 0};
        os.write(reinterpret_cast<const char*>(normal), sizeof(normal));
        for (int i : tri) os.write(reinterpret_cast<const char*>(v[i]), sizeof(v[i]));
        const uint16_t attr = 0;
        os.write(reinterpret_cast<const char*>(&attr), sizeof(attr));
    }
    REQUIRE(os.good());
    return path;
}

struct Bed { double min_x, min_y, max_x, max_y; };

// Plate 1's bed in world coordinates (plate 1 sits at the world origin).
Bed plate1_bed(const ProjectState& s) {
    const auto& pa = s.project_config.option<Slic3r::ConfigOptionPoints>(
        "printable_area")->values;
    REQUIRE(pa.size() >= 3);
    Bed b{pa.front().x(), pa.front().y(), pa.front().x(), pa.front().y()};
    for (const auto& p : pa) {
        b.min_x = std::min(b.min_x, p.x()); b.max_x = std::max(b.max_x, p.x());
        b.min_y = std::min(b.min_y, p.y()); b.max_y = std::max(b.max_y, p.y());
    }
    return b;
}

// World bbox of the last-added object's only instance.
Slic3r::BoundingBoxf3 last_world_bbox(const ProjectState& s) {
    REQUIRE_FALSE(s.model.objects.empty());
    const auto* obj = s.model.objects.back();
    REQUIRE(obj->instances.size() == 1);
    return obj->instance_bounding_box(0);
}

Slic3r::BoundingBoxf3 add_and_bbox(ProjectState& s, const std::string& stl,
                                   const bambu_cli::ManualTransform* tf) {
    REQUIRE(bambu_cli::add_object_to_plate(s, REF_PLATE_1, stl, "", -1, tf, 1, nullptr).ok);
    return last_world_bbox(s);
}

constexpr double EPS = 1e-3;

} // namespace

TEST_CASE("object add (auto): off-centre STL lands centred on the plate, on the bed",
          "[unit][objects][placement]") {
    // Corner origin, and 30 mm above z=0 in its own coordinates.
    const std::string stl = write_box_stl("raised_corner", 0, 0, 30, 40, 20, 40);
    ProjectState s;
    bambu_cli_unit::load_reference_into(s);
    const Bed bed = plate1_bed(s);

    const auto bb = add_and_bbox(s, stl, nullptr);
    CHECK(bb.center().x() == Approx(0.5 * (bed.min_x + bed.max_x)).margin(EPS));
    CHECK(bb.center().y() == Approx(0.5 * (bed.min_y + bed.max_y)).margin(EPS));
    CHECK(bb.min.z() == Approx(0.0).margin(EPS));
    CHECK(bb.size().x() == Approx(40.0).margin(EPS));
    CHECK(bb.size().y() == Approx(20.0).margin(EPS));
    CHECK(bb.size().z() == Approx(10.0).margin(EPS));
}

TEST_CASE("object add (manual): --translate places the centre of the part's bbox",
          "[unit][objects][placement]") {
    const std::string stl = write_box_stl("corner", 0, 0, 0, 40, 20, 10);
    ProjectState s;
    bambu_cli_unit::load_reference_into(s);
    const Bed bed = plate1_bed(s);

    bambu_cli::ManualTransform tf;
    tf.has_translate = true;
    tf.tx = 100; tf.ty = 80; tf.tz = 5;
    const auto bb = add_and_bbox(s, stl, &tf);
    CHECK(bb.center().x() == Approx(bed.min_x + 100).margin(EPS));
    CHECK(bb.center().y() == Approx(bed.min_y + 80).margin(EPS));
    CHECK(bb.center().z() == Approx(5.0).margin(EPS));
    CHECK(bb.min.z() == Approx(0.0).margin(EPS));

    // The instance carries the whole pose: no hidden offset left in the volume.
    const auto* obj = s.model.objects.back();
    CHECK(obj->volumes[0]->get_offset().norm() == Approx(0.0).margin(1e-9));
    CHECK(obj->instances[0]->get_offset().x() == Approx(bed.min_x + 100).margin(EPS));
}

TEST_CASE("object add (manual): rotation and scale act about the part's centre",
          "[unit][objects][placement]") {
    const std::string stl = write_box_stl("corner_rs", 0, 0, 0, 40, 20, 10);
    ProjectState s;
    bambu_cli_unit::load_reference_into(s);
    const Bed bed = plate1_bed(s);

    bambu_cli::ManualTransform tf;
    tf.has_translate = true;
    tf.tx = 100; tf.ty = 80; tf.tz = 10;
    tf.has_rotate = true;
    tf.rz = 90;
    tf.has_scale = true;
    tf.sx = tf.sy = tf.sz = 2;
    const auto bb = add_and_bbox(s, stl, &tf);
    // Centre unmoved; 40x20 footprint turned 90 degrees, then doubled.
    CHECK(bb.center().x() == Approx(bed.min_x + 100).margin(EPS));
    CHECK(bb.center().y() == Approx(bed.min_y + 80).margin(EPS));
    CHECK(bb.center().z() == Approx(10.0).margin(EPS));
    CHECK(bb.size().x() == Approx(40.0).margin(EPS));
    CHECK(bb.size().y() == Approx(80.0).margin(EPS));
    CHECK(bb.size().z() == Approx(20.0).margin(EPS));
}

TEST_CASE("object add (manual): the off-bed check judges where the part really goes",
          "[unit][objects][placement]") {
    // 200 x 200 footprint with its origin at a corner: before the fix the
    // check passed at the bed centre while the part sat 100 mm off it.
    const std::string stl = write_box_stl("big_corner", 0, 0, 0, 200, 200, 10);
    ProjectState s;
    bambu_cli_unit::load_reference_into(s);
    const Bed bed = plate1_bed(s);
    const double cx = 0.5 * (bed.max_x - bed.min_x);
    const double cy = 0.5 * (bed.max_y - bed.min_y);

    bambu_cli::ManualTransform tf;
    tf.has_translate = true;
    tf.tx = cx; tf.ty = cy; tf.tz = 5;
    const auto bb = add_and_bbox(s, stl, &tf);
    CHECK(bb.min.x() >= bed.min_x - EPS);
    CHECK(bb.min.y() >= bed.min_y - EPS);
    CHECK(bb.max.x() <= bed.max_x + EPS);
    CHECK(bb.max.y() <= bed.max_y + EPS);

    // 10 mm past the left edge: refused, and nothing is left behind.
    const size_t before = s.model.objects.size();
    tf.tx = 90;
    REQUIRE_THROWS_AS(
        bambu_cli::add_object_to_plate(s, REF_PLATE_1, stl, "", -1, &tf, 1, nullptr),
        bambu_cli::PlacementFailure);
    CHECK(s.model.objects.size() == before);
}

TEST_CASE("object add: an off-centre part keeps its world pose across save and load",
          "[unit][objects][placement][roundtrip]") {
    const std::string stl = write_box_stl("rt_corner", 10, 20, 30, 50, 40, 40);
    ProjectState s;
    bambu_cli_unit::load_reference_into(s);
    const auto auto_bb = add_and_bbox(s, stl, nullptr);
    bambu_cli::ManualTransform tf;
    tf.has_translate = true;
    tf.tx = 60; tf.ty = 70; tf.tz = 5;
    tf.has_rotate = true;
    tf.rz = -90;
    const auto manual_bb = add_and_bbox(s, stl, &tf);

    const std::string out = bambu_cli_test::fresh_temp_path("_placement_rt.3mf");
    REQUIRE(bambu_cli::save_project(s, out).ok);
    ProjectState r;
    REQUIRE(bambu_cli::load_project(out, r).ok);
    REQUIRE(r.model.objects.size() == 2);

    const Slic3r::BoundingBoxf3 before[2] = {auto_bb, manual_bb};
    for (size_t i = 0; i < 2; ++i) {
        INFO("object " << i);
        const auto bb = r.model.objects[i]->instance_bounding_box(0);
        for (int k = 0; k < 3; ++k) {
            CHECK(bb.min[k] == Approx(before[i].min[k]).margin(EPS));
            CHECK(bb.max[k] == Approx(before[i].max[k]).margin(EPS));
        }
    }
}
