#pragma once

// Layer height taper: the upper part of an object printed with layers that
// get slightly thinner one after another. Design:
// docs/superpowers/specs/2026-12-24-layer-height-taper-design.md
//
// All heights are in mm above the bed.

#include <optional>
#include <vector>

namespace bambu_cli {

// What the user asks for.
struct TaperParams {
    double                from = 0.;       // where thinning starts
    std::optional<double> to, step, min;   // defaults: the top; fitted; the printer's minimum
};

// What the slope has to fit. The two heights differ for a tilted object: the
// slicer takes the highest corner of the object's turned box.
struct TaperGeometry {
    double slicer_height = 0.;   // bounding_box().max.z(), as slicing_parameters reports it
    double real_top      = 0.;   // ModelObject::get_max_z()
    double first_layer   = 0.;
    double layer_height  = 0.;   // the object's own, or the project's
    double min_height    = 0.;   // the printer's minimum
};

struct TaperPlan {
    std::vector<double> profile;   // z, height, z, height, ... as ModelObject::layer_height_profile
    double              start = 0., end = 0.;   // layer tops where thinning starts and ends
    double              step  = 0.;             // the given step, or the fitted one
};

// Heights above the bed, and layer heights, that differ by less are equal.
inline constexpr double TAPER_Z_TOLERANCE      = 1e-4;
inline constexpr double TAPER_HEIGHT_TOLERANCE = 1e-6;

// The checks that need no object: every value finite, from >= 0,
// step >= 0.0001. Throws std::invalid_argument.
void check_taper_values(const TaperParams& p);

// The layers for <p>. Calls check_taper_values. Throws std::invalid_argument
// when a value doesn't fit the object, no even slope fits the length, or no
// printed layer would get thinner.
TaperPlan plan_taper(const TaperGeometry& g, const TaperParams& p);

} // namespace bambu_cli
