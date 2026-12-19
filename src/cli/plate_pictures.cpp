#include "plate_pictures.hpp"

#include "exceptions.hpp"

#include "libslic3r/Model.hpp"

#include <png.h>

#include <boost/filesystem.hpp>
#include <boost/nowide/fstream.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>
#include <stdexcept>
#include <vector>

namespace bambu_cli {

// The colour the plate pictures draw <volume> in: its filament's entry in
// filament_colour, or the slot number when the project lists no colour.
static std::string volume_colour(const ProjectState& state,
                                 const Slic3r::ModelVolume& volume) {
    const int slot = std::max(1, volume.extruder_id());
    const auto* colours =
        state.project_config.option<Slic3r::ConfigOptionStrings>("filament_colour");
    if (colours && static_cast<size_t>(slot) <= colours->values.size())
        return colours->values[static_cast<size_t>(slot) - 1];
    return "slot " + std::to_string(slot);
}

PlateView plate_view(const ProjectState& state, const Slic3r::PlateData& plate) {
    PlateView view;
    for (const auto& [oi, ii] : plate.objects_and_instances) {
        if (oi < 0 || oi >= static_cast<int>(state.model.objects.size())) continue;
        const Slic3r::ModelObject* obj = state.model.objects[static_cast<size_t>(oi)];
        if (!obj || ii < 0 || ii >= static_cast<int>(obj->instances.size())) continue;
        const Slic3r::Transform3d inst_m =
            obj->instances[static_cast<size_t>(ii)]->get_transformation().get_matrix();
        for (const Slic3r::ModelVolume* vol : obj->volumes) {
            if (!vol) continue;
            PlateView::Part part;
            part.volume_id = vol->id().id;
            part.colour    = volume_colour(state, *vol);
            const Slic3r::Transform3d m = inst_m * vol->get_transformation().get_matrix();
            std::copy_n(m.data(), part.pose.size(), part.pose.begin());
            view.parts.push_back(std::move(part));
        }
    }
    return view;
}

// Poses are compared with a tolerance: an operation that leaves a part where
// it was (centering a centred part) still moves it by rounding.
static constexpr double kSamePose = 1e-3;

bool plate_pictures_stale(const ProjectState& state, const Slic3r::PlateData& plate) {
    const auto it = state.picture_views.find(&plate);
    if (it == state.picture_views.end()) return false;
    const PlateView& then = it->second;
    const PlateView  now  = plate_view(state, plate);
    return !std::equal(
        then.parts.begin(), then.parts.end(), now.parts.begin(), now.parts.end(),
        [](const PlateView::Part& a, const PlateView::Part& b) {
            return a.volume_id == b.volume_id && a.colour == b.colour &&
                   std::equal(a.pose.begin(), a.pose.end(), b.pose.begin(),
                              [](double x, double y) { return std::abs(x - y) <= kSamePose; });
        });
}

void clear_plate_pictures(Slic3r::PlateData& plate) {
    plate.plate_thumbnail.reset();
    plate.thumbnail_file.clear();
    plate.no_light_thumbnail_file.clear();
    plate.top_file.clear();
    plate.pick_file.clear();
}

bool decode_png(const void* data, std::size_t size, Slic3r::ThumbnailData& out) {
    out.reset();
    if (!data || size == 0) return false;
    // libpng's simplified API: it reports errors by return value and
    // converts every colour type and bit depth to the format asked for.
    png_image img;
    std::memset(&img, 0, sizeof(img));
    img.version = PNG_IMAGE_VERSION;
    if (!png_image_begin_read_from_memory(&img, data, size)) return false;
    if (img.width > kMaxPictureSide || img.height > kMaxPictureSide) {
        png_image_free(&img);
        return false;
    }
    img.format = PNG_FORMAT_RGBA;
    out.set(img.width, img.height);
    // A negative stride stores the rows bottom-up.
    const png_int_32 stride = -static_cast<png_int_32>(img.width * 4);
    if (!png_image_finish_read(&img, nullptr, out.pixels.data(), stride, nullptr)) {
        png_image_free(&img);
        out.reset();
        return false;
    }
    return true;
}

unsigned int set_plate_thumbnail(ProjectState& state,
                                 const std::string& plate_name,
                                 const std::string& png_path) {
    if (plate_name.empty())
        throw std::invalid_argument("plate name must be non-empty");
    const auto it = std::find_if(
        state.plate_data.begin(), state.plate_data.end(),
        [&](const Slic3r::PlateData* p) { return p && p->plate_name == plate_name; });
    if (it == state.plate_data.end())
        throw std::out_of_range("plate '" + plate_name + "' not found");
    Slic3r::PlateData& plate = **it;

    boost::system::error_code ec;
    if (!boost::filesystem::is_regular_file(png_path, ec))
        throw FileNotFoundError("thumbnail file not found: " + png_path);
    boost::nowide::ifstream in(png_path, std::ios::binary);
    if (!in)
        throw FileNotFoundError("cannot open thumbnail file: " + png_path);
    const std::vector<char> bytes((std::istreambuf_iterator<char>(in)),
                                  std::istreambuf_iterator<char>());

    Slic3r::ThumbnailData td;
    if (!decode_png(bytes.data(), bytes.size(), td))
        throw BadThumbnailImage("thumbnail is not a readable PNG of at most " +
                                std::to_string(kMaxPictureSide) + "x" +
                                std::to_string(kMaxPictureSide) + " pixels: " + png_path);
    if (td.width != td.height || td.width % kPictureSideStep != 0)
        throw BadThumbnailImage(
            "thumbnail is " + std::to_string(td.width) + "x" + std::to_string(td.height) +
            "; it must be square with a side that is a multiple of " +
            std::to_string(kPictureSideStep) +
            ", such as 512x512 (the size Bambu Studio uses): " + png_path);

    if (plate_pictures_stale(state, plate))
        clear_plate_pictures(plate);
    const unsigned int side = td.width;
    plate.plate_thumbnail = std::move(td);
    state.picture_views[&plate] = plate_view(state, plate);
    return side;
}

} // namespace bambu_cli
