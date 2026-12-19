#pragma once

#include "project_state.hpp"

#include <cstddef>
#include <string>

namespace bambu_cli {

// Plate pictures: Metadata/plate_N.png (+ _small), plate_no_light_N.png,
// top_N.png, pick_N.png, and the metadata entries in model_settings.config
// that name them. Only Bambu Studio draws them; the CLI carries them over,
// replaces plate_N.png with a supplied one, or drops them.
//
// PlateData::plate_thumbnail holds plate_N.png in one of two shapes:
//   - as loaded: <pixels> is the raw PNG file, width == height == 0 (as
//     libslic3r's load_gcode_3mf_from_stream leaves it);
//   - as set by set_plate_thumbnail: a valid ThumbnailData, RGBA with the
//     rows bottom-up. The exporter writes a thumbnail_file metadata entry
//     for a valid one.
// Because the picture sits in the PlateData it follows its plate when the
// plates are re-indexed.

// What <plate> shows now; see PlateView.
PlateView plate_view(const ProjectState& state, const Slic3r::PlateData& plate);

// True when <plate> no longer looks as it did when its pictures were made:
// a part was added, removed, replaced or moved, or its filament colour
// changed. False for a plate with no recorded view (added by this process).
bool plate_pictures_stale(const ProjectState& state, const Slic3r::PlateData& plate);

// Forget all of <plate>'s pictures, so that a save writes the placeholder
// and no picture metadata. Bambu Studio redraws such a plate.
void clear_plate_pictures(Slic3r::PlateData& plate);

// Decode a PNG of any colour type and bit depth into RGBA, rows bottom-up
// (the exporter flips while encoding). Returns false, with <out> reset, for
// anything unreadable or larger than kMaxPictureSide on a side.
//
// Not Slic3r::png::decode_colored_png: that one sets no libpng error
// handler, so a damaged PNG ends the process, on Windows with exit code 0.
inline constexpr unsigned int kMaxPictureSide = 8192;
bool decode_png(const void* data, std::size_t size, Slic3r::ThumbnailData& out);

// The exporter makes plate_N_small.png by averaging whole blocks down to
// 128x128, so a side must be a multiple of this or the small picture is cut.
inline constexpr unsigned int kPictureSideStep = 128;

// Use the PNG at <png_path> (UTF-8) as <plate_name>'s plate_N.png. It
// replaces only that picture: the no-light, top and pick pictures are kept
// while they still match the plate and dropped when they are stale. A later
// change to the plate's parts makes the supplied picture stale too.
// Returns the side length in pixels. Throws:
//   std::invalid_argument (exit 1) - empty plate name
//   std::out_of_range     (exit 6) - plate not found
//   FileNotFoundError     (exit 2) - png_path missing or unreadable
//   BadThumbnailImage     (exit 4) - not a PNG, not square, or a side that
//                                    is not a multiple of kPictureSideStep
unsigned int set_plate_thumbnail(ProjectState& state,
                                 const std::string& plate_name,
                                 const std::string& png_path);

} // namespace bambu_cli
