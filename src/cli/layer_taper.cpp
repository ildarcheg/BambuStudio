#include "layer_taper.hpp"

#include "exceptions.hpp"
#include "project_ops.hpp"   // format_z

#include "libslic3r/Model.hpp"
#include "libslic3r/Print.hpp"
#include "libslic3r/PrintConfig.hpp"
#include "libslic3r/Slicing.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>

namespace bambu_cli {

namespace {

constexpr double Z_TOL = TAPER_Z_TOLERANCE;
constexpr double H_TOL = TAPER_HEIGHT_TOLERANCE;
constexpr double MIN_STEP = 0.0001;
constexpr double MOVED    = 0.001;   // the slicer's own limit for an object's height

// The 3MF keeps 6 decimals. Rounding here makes the checks see what the file will hold.
double as_stored(double v) { return std::round(v * 1e6) / 1e6; }

std::string mm(double v) { return format_z(v) + " mm"; }

[[noreturn]] void refuse(const std::string& why) { throw std::invalid_argument(why); }

struct Slope { std::vector<double> layers; double step = 0.; };

// Layers that get thinner by equal steps, end at <min> and add up to <length>;
// the first is not above <h0>. The fewest layers that can do it. nullopt: none can.
std::optional<Slope> fit_slope(double length, double h0, double min) {
    for (int n = 2; n * min <= length + H_TOL; ++n) {
        const double step = std::max(0., (length - n * min) / (0.5 * n * (n - 1)));
        if (min + step * (n - 1) > h0 + H_TOL) continue;
        Slope out;
        out.step = step;
        for (int i = n - 1; i >= 0; --i) out.layers.push_back(std::min(h0, min + step * i));
        return out;
    }
    return std::nullopt;
}

void append(std::vector<double>& profile, double z, double height) {
    profile.push_back(as_stored(z));
    profile.push_back(as_stored(height));
}

// As the slicer works them out (PrintObject::compute_slicing_parameters),
// except in multi_nozzle_diameter_mode.
Slic3r::SlicingParameters slicing_parameters(const Slic3r::ModelObject& object,
                                             const Slic3r::DynamicPrintConfig& project) {
    return Slic3r::PrintObject::slicing_parameters(project, object,
                                                   static_cast<float>(object.bounding_box().max.z()));
}

TaperGeometry geometry_of(const Slic3r::ModelObject& object, const Slic3r::SlicingParameters& sp) {
    TaperGeometry g;
    g.slicer_height = sp.object_print_z_height();
    g.real_top      = object.get_max_z();
    g.first_layer   = sp.first_object_layer_height;
    g.layer_height  = sp.layer_height;
    g.min_height    = sp.min_layer_height;
    return g;
}

// Would the slicer use <heights>? Asks the function it asks itself. That one
// returns false when it left the list alone, but only for a list it is given:
// handed an empty one it loads the object's and always returns true.
bool slicer_keeps(const Slic3r::ModelObject& object, const Slic3r::SlicingParameters& sp,
                  std::vector<double> heights) {
    bool reset = false;
    return !Slic3r::PrintObject::update_layer_height_profile(object, sp, heights, reset);
}

struct PrintedLayers { int count = 0; double last_height = 0., top = 0.; };

// The layers the slicer makes of <heights>, without those above the real top:
// they are cut at their middle, come out empty and are dropped.
PrintedLayers printed_layers(const Slic3r::ModelObject& object, const Slic3r::DynamicPrintConfig& project,
                             const Slic3r::SlicingParameters& sp, const std::vector<double>& heights) {
    const Slic3r::ConfigOption* precise = object.config.option("precise_z_height");
    if (precise == nullptr) precise = project.option("precise_z_height");
    const std::vector<double> z =
        Slic3r::generate_object_layers(sp, heights, precise != nullptr && precise->getBool());
    const double top = object.get_max_z();
    PrintedLayers out;
    for (size_t i = 0; i + 1 < z.size() && 0.5 * (z[i] + z[i + 1]) < top; i += 2) {
        ++out.count;
        out.last_height = z[i + 1] - z[i];
        out.top         = z[i + 1];
    }
    return out;
}

} // namespace

void check_taper_values(const TaperParams& p) {
    const auto finite = [](const char* option, const std::optional<double>& value) {
        if (value && !std::isfinite(*value)) refuse(std::string(option) + " must be a finite number");
    };
    finite("--taper-from", p.from);
    finite("--taper-to", p.to);
    finite("--taper-step", p.step);
    finite("--taper-min", p.min);
    if (p.from < 0.) refuse("--taper-from " + format_z(p.from) + " must be 0 or more");
    if (p.step && *p.step < MIN_STEP)
        refuse("--taper-step " + format_z(*p.step) + " must be " + mm(MIN_STEP) + " or more");
}

TaperPlan plan_taper(const TaperGeometry& g, const TaperParams& p) {
    check_taper_values(p);
    const double h0  = g.layer_height;
    const double min = p.min.value_or(g.min_height);
    const double to  = p.to.value_or(g.real_top);
    if (min < g.min_height - H_TOL || min >= h0 - H_TOL)
        refuse("--taper-min " + format_z(min) + " must be at least the printer's minimum, " + mm(g.min_height) +
               ", and below the object's layer height, " + mm(h0));
    if (p.from >= g.real_top - Z_TOL)
        refuse("--taper-from " + format_z(p.from) + " must be below the object's top, " + mm(g.real_top));
    if (p.to && (to <= p.from + Z_TOL || to > g.real_top + Z_TOL))
        refuse("--taper-to " + format_z(to) + " must be above --taper-from, " + mm(p.from) +
               ", and not above the object's top, " + mm(g.real_top));

    // Regular layers up to the first layer top at or above <from>.
    TaperPlan out;
    std::vector<double> layers;
    double z = g.first_layer;
    while (z < p.from - Z_TOL) {
        layers.push_back(h0);
        z += h0;
    }
    out.start = z;

    // The slope.
    bool   thinner = false;   // in a layer that is printed: its middle is below the real top
    double height  = h0;
    const auto add = [&](double next) {
        height = next;
        layers.push_back(height);
        thinner = thinner || (height < h0 - H_TOL && z + 0.5 * height < g.real_top);
        z += height;
    };
    if (p.step) {
        out.step = *p.step;
        while (height > min + H_TOL && z < to - Z_TOL) add(std::max(min, height - *p.step));
    } else {
        const std::optional<Slope> slope = fit_slope(to - out.start, h0, min);
        if (!slope && out.start < to - Z_TOL)
            refuse("no even slope fits between z " + format_z(out.start) + ", where a layer ends, and z " +
                   format_z(to) + "; start lower, end elsewhere, or use --taper-step");
        if (slope) {
            out.step = slope->step;
            for (double layer : slope->layers) add(layer);
        }
    }
    out.end = z;
    if (!thinner)
        refuse("no printed layer would get thinner: thinning can only start at a layer's top, here z " +
               format_z(out.start));

    // Two equal pairs per layer, so that the slicer, which interpolates
    // between pairs, gets each height exactly.
    std::vector<double>& list = out.profile;
    append(list, 0., g.first_layer);
    append(list, g.first_layer, g.first_layer);
    double bottom = g.first_layer;
    for (double layer : layers) {
        if (bottom >= g.slicer_height) break;
        append(list, bottom, layer);
        append(list, bottom + layer, layer);
        bottom += layer;
    }
    // The slicer drops the whole list unless it ends at the slicer height, and
    // layers rarely add up to that. The last height holds from there on.
    if (bottom >= g.slicer_height) list[list.size() - 2] = as_stored(g.slicer_height);
    else append(list, g.slicer_height, list.back());
    return out;
}

std::optional<LayerHeightFacts> layer_height_facts(const Slic3r::ModelObject& object,
                                                   const Slic3r::DynamicPrintConfig& project) {
    if (object.layer_height_profile.empty()) return std::nullopt;
    const Slic3r::SlicingParameters sp = slicing_parameters(object, project);
    LayerHeightFacts out;
    out.object_id = object.id().id;
    out.name      = object.name;
    out.heights   = object.layer_height_profile.get();
    out.geometry  = geometry_of(object, sp);
    if (!Slic3r::multi_nozzle_diameter_mode_enabled(project)) out.applies = slicer_keeps(object, sp, out.heights);
    return out;
}

std::optional<std::string> layer_heights_conflict(const LayerHeightFacts& before, const LayerHeightFacts& now) {
    const TaperGeometry& a = before.geometry;
    const TaperGeometry& b = now.geometry;
    const auto differ = [](double x, double y, double tolerance) { return std::abs(x - y) > tolerance; };
    if (!now.applies)
        return "the CLI can't tell whether Bambu Studio will use its layer heights while multi_nozzle_diameter_mode is on";
    if (!*now.applies) {
        const char* why = "the printer's layer height limits changed";
        if (differ(a.slicer_height, b.slicer_height, MOVED)) why = "the object's height changed";
        else if (differ(a.first_layer, b.first_layer, H_TOL)) why = "the first layer height changed";
        else if (differ(a.layer_height, b.layer_height, H_TOL)) why = "its layer height changed";
        return "Bambu Studio will ignore its layer heights (" + std::string(why) + ")";
    }
    if (differ(a.layer_height, b.layer_height, H_TOL)) return "its layer heights still use the old layer height";
    if (differ(a.slicer_height, b.slicer_height, MOVED) || differ(a.real_top, b.real_top, MOVED))
        return "its layer heights were made for another object height";
    if (differ(a.min_height, b.min_height, H_TOL)) return "its layer heights were made for another minimum layer height";
    return std::nullopt;
}

bool rests_on_bed(const Slic3r::ModelObject& object) { return std::abs(object.get_min_z()) <= MOVED; }

void update_report(SetTaper& t, const Slic3r::ModelObject& object, const Slic3r::DynamicPrintConfig& project) {
    const PrintedLayers printed =
        printed_layers(object, project, slicing_parameters(object, project), t.facts.heights);
    t.report.layers     = printed.count;
    t.report.end_height = printed.last_height;
    t.report.top        = printed.top;
    t.report.to         = std::min(t.planned_end, printed.top);   // the last thinner layer may not be printed
}

SetTaper make_taper(const Slic3r::ModelObject& object, const Slic3r::DynamicPrintConfig& project,
                    const TaperParams& p) {
    check_taper_values(p);
    const std::string who = "object '" + object.name + "' ";
    if (Slic3r::multi_nozzle_diameter_mode_enabled(project))
        throw InvalidStateError("a slope can't be set while multi_nozzle_diameter_mode is on");
    const Slic3r::SlicingParameters sp = slicing_parameters(object, project);
    if (sp.has_raft()) throw InvalidStateError(who + "is printed on a raft; a slope can't be set");
    if (!rests_on_bed(object))
        throw InvalidStateError(who + "doesn't rest on the bed: its lowest point is at z " + format_z(object.get_min_z()) +
                                ". Run plate drop-to-bed, then object set-taper");
    const TaperGeometry g = geometry_of(object, sp);
    if (g.layer_height <= g.min_height + H_TOL)
        throw InvalidStateError(who + "already has the printer's minimum layer height, " + mm(g.layer_height));

    const TaperPlan plan = plan_taper(g, p);
    if (!slicer_keeps(object, sp, plan.profile)) {
        const bool first = g.first_layer < sp.min_layer_height || g.first_layer > sp.max_layer_height;
        throw InvalidStateError("Bambu Studio would ignore the slope on " + who +
                                (first ? "(the first layer height " + format_z(g.first_layer) + " is outside " +
                                             format_z(sp.min_layer_height) + " to " + format_z(sp.max_layer_height) + ")"
                                       : "(it doesn't fit the project's settings)"));
    }

    SetTaper out;
    out.facts.object_id     = object.id().id;
    out.facts.name          = object.name;
    out.facts.heights       = plan.profile;
    out.facts.geometry      = g;
    out.facts.applies       = true;
    out.report.name         = object.name;
    out.report.from         = plan.start;
    out.report.layer_height = g.layer_height;
    out.report.step         = plan.step;
    out.planned_end         = plan.end;
    update_report(out, object, project);
    return out;
}

std::optional<ListedLayerHeights> listed_layer_heights(const Slic3r::ModelObject& object,
                                                       const Slic3r::DynamicPrintConfig& project) {
    const std::optional<LayerHeightFacts> facts = layer_height_facts(object, project);
    if (!facts || facts->heights.size() < 2) return std::nullopt;
    ListedLayerHeights out;
    out.min = out.max = facts->heights[1];
    for (size_t i = 3; i < facts->heights.size(); i += 2) {
        out.min = std::min(out.min, facts->heights[i]);
        out.max = std::max(out.max, facts->heights[i]);
    }
    out.applies = facts->applies;
    if (facts->applies == true)
        out.layers = printed_layers(object, project, slicing_parameters(object, project), facts->heights).count;
    return out;
}

} // namespace bambu_cli
