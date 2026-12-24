#include "unit_helpers.hpp"
#include "../test_helpers.hpp"
#include "io.hpp"
#include "project_ops.hpp"

#include "libslic3r/Format/STL.hpp"
#include "libslic3r/Model.hpp"
#include "libslic3r/TriangleMesh.hpp"

#include <catch2/catch.hpp>
#include <miniz.h>
#include <boost/filesystem.hpp>
#include <cstdint>
#include <cstring>
#include <fstream>

namespace bambu_cli_unit {

void load_reference_into(bambu_cli::ProjectState& state) {
    auto r = bambu_cli::load_project(bambu_cli_test::canonical_committed_3mf(),
                                     state);
    INFO("load_project: " << r.error_message);
    REQUIRE(r.ok);
}

void make_minimal_state(bambu_cli::ProjectState& state, int n_plates) {
    for (int i = 0; i < n_plates; ++i) {
        auto* pd = new Slic3r::PlateData();
        pd->plate_index = i;
        pd->plate_name  = std::string("Plate-") + std::to_string(i + 1);
        state.plate_data.push_back(pd);
    }
}

std::string fixture_stl(const std::string& name) {
    return std::string(BAMBU_CLI_FIXTURE_STL_DIR) + "/" + name;
}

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

std::string write_cone_stl(const std::string& tag, double radius, double height) {
    const std::string path = bambu_cli_test::fresh_temp_path("_" + tag + ".stl");
    Slic3r::TriangleMesh mesh = Slic3r::make_cone(radius, height);
    REQUIRE(Slic3r::store_stl(path.c_str(), &mesh, true));
    return path;
}

Slic3r::ModelObject* add_box_with_low_modifier(bambu_cli::ProjectState& state,
                                               const std::string& plate_name) {
    REQUIRE(bambu_cli::add_object_to_plate(
        state, plate_name, write_box_stl("tower", 0, 0, 0, 20, 20, 30), "tower").ok);
    Slic3r::ModelObject* object = state.model.objects.back();
    Slic3r::ModelVolume* cube = object->add_volume(
        Slic3r::make_cube(30, 30, 40), Slic3r::ModelVolumeType::PARAMETER_MODIFIER, false);
    cube->set_offset(Slic3r::Vec3d(-15, -15, -20));   // the box is centred on the origin
    object->invalidate_bounding_box();
    REQUIRE(object->get_min_z() == Approx(0.).margin(1e-6));
    return object;
}

namespace fs_helper = boost::filesystem;

void mutate_archive_remove_entry(const std::string& archive_path,
                                 const std::string& entry_name) {
    mz_zip_archive src;
    std::memset(&src, 0, sizeof(src));
    REQUIRE(mz_zip_reader_init_file(&src, archive_path.c_str(), 0));

    const fs_helper::path tmp = fs_helper::path(archive_path).string() + ".mut.tmp";
    mz_zip_archive dst;
    std::memset(&dst, 0, sizeof(dst));
    REQUIRE(mz_zip_writer_init_file(&dst, tmp.string().c_str(), 0));

    bool found = false;
    const mz_uint n = mz_zip_reader_get_num_files(&src);
    for (mz_uint i = 0; i < n; ++i) {
        char name[512];
        mz_zip_reader_get_filename(&src, i, name, sizeof(name));
        if (entry_name == name) { found = true; continue; }
        REQUIRE(mz_zip_writer_add_from_zip_reader(&dst, &src, i));
    }
    mz_zip_writer_finalize_archive(&dst);
    mz_zip_writer_end(&dst);
    mz_zip_reader_end(&src);

    REQUIRE(found); // mutating a missing entry is almost always a test bug

    fs_helper::remove(archive_path);
    fs_helper::rename(tmp, archive_path);
}

void mutate_archive_add_extra(const std::string& archive_path,
                              const std::string& entry_name,
                              const std::string& content) {
    mz_zip_archive src;
    std::memset(&src, 0, sizeof(src));
    REQUIRE(mz_zip_reader_init_file(&src, archive_path.c_str(), 0));

    const fs_helper::path tmp = fs_helper::path(archive_path).string() + ".mut.tmp";
    mz_zip_archive dst;
    std::memset(&dst, 0, sizeof(dst));
    REQUIRE(mz_zip_writer_init_file(&dst, tmp.string().c_str(), 0));

    const mz_uint n = mz_zip_reader_get_num_files(&src);
    for (mz_uint i = 0; i < n; ++i)
        REQUIRE(mz_zip_writer_add_from_zip_reader(&dst, &src, i));
    REQUIRE(mz_zip_writer_add_mem(&dst, entry_name.c_str(),
                                  content.data(), content.size(),
                                  MZ_DEFAULT_COMPRESSION));
    mz_zip_writer_finalize_archive(&dst);
    mz_zip_writer_end(&dst);
    mz_zip_reader_end(&src);

    fs_helper::remove(archive_path);
    fs_helper::rename(tmp, archive_path);
}

} // namespace bambu_cli_unit
