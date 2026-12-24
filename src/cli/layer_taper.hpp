#pragma once

// Layer height taper: the upper part of an object printed with layers that
// get slightly thinner one after another. Design:
// docs/superpowers/specs/2026-12-24-layer-height-taper-design.md
//
// All heights are in mm above the bed.

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace Slic3r {
class DynamicPrintConfig;
class ModelObject;
}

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

// ---- on an object ---------------------------------------------------------

// An object's variable layer heights, whoever made them, and everything that
// decides whether the slicer still uses them.
struct LayerHeightFacts {
    std::size_t         object_id = 0;   // ObjectID, never reused
    std::string         name;
    std::vector<double> heights;         // as stored: z, height, z, height, ...
    TaperGeometry       geometry;
    std::optional<bool> applies;         // nullopt in multi_nozzle_diameter_mode: can't be told here
};

// nullopt: the object has no variable layer heights.
std::optional<LayerHeightFacts> layer_height_facts(const Slic3r::ModelObject& object,
                                                   const Slic3r::DynamicPrintConfig& project);

// What no longer fits, as the end of a sentence about the object, e.g.
// "Bambu Studio will ignore its layer heights (the object's height changed)".
// nullopt: nothing changed.
std::optional<std::string> layer_heights_conflict(const LayerHeightFacts& before, const LayerHeightFacts& now);

// What a slope gives, counted in layers that reach into the real object.
struct TaperReport {
    std::string name;
    double      from = 0., to = 0.;      // layer tops where thinning starts and ends
    double      layer_height = 0., step = 0.;
    double      end_height = 0., top = 0.;   // the last printed layer
    int         layers = 0;
};

// A slope set by this run.
struct SetTaper {
    LayerHeightFacts facts;
    TaperReport      report;
    double           planned_end = 0.;   // where thinning ends by the rules; report.to when that layer is printed
    int              step_index = 0;     // project apply: the 1-based step, stamped by run_apply (0 until then)
    std::string      op;                 // project apply: that step's op
};

// Does the lowest point of the object's model parts lie on the bed?
bool rests_on_bed(const Slic3r::ModelObject& object);

// Fill in what the slicer makes of t.facts.heights under <project>'s settings:
// layers, end_height, top and to.
void update_report(SetTaper& t, const Slic3r::ModelObject& object, const Slic3r::DynamicPrintConfig& project);

// Work out the slope for <object> and check that the slicer will use it.
// Changes nothing: facts.heights is what to store. Throws InvalidStateError
// when the object or the project doesn't allow a slope, and as plan_taper does.
SetTaper make_taper(const Slic3r::ModelObject& object, const Slic3r::DynamicPrintConfig& project,
                    const TaperParams& p);

// For `object list`. <layers> is set only when the heights apply.
struct ListedLayerHeights {
    double              min = 0., max = 0.;
    std::optional<int>  layers;
    std::optional<bool> applies;
};
std::optional<ListedLayerHeights> listed_layer_heights(const Slic3r::ModelObject& object,
                                                       const Slic3r::DynamicPrintConfig& project);

} // namespace bambu_cli
