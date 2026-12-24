#include "layer_taper.hpp"

#include "project_ops.hpp"   // format_z

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>

namespace bambu_cli {

namespace {

constexpr double Z_TOL = TAPER_Z_TOLERANCE;
constexpr double H_TOL = TAPER_HEIGHT_TOLERANCE;
constexpr double MIN_STEP = 0.0001;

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
    profile.push_back(z);
    profile.push_back(height);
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
        if (!slope)
            refuse("no even slope fits between z " + format_z(out.start) + ", where a layer ends, and z " +
                   format_z(to) + "; start lower, end elsewhere, or use --taper-step");
        out.step = slope->step;
        for (double layer : slope->layers) add(layer);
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
    if (bottom >= g.slicer_height) list[list.size() - 2] = g.slicer_height;
    else append(list, g.slicer_height, list.back());
    return out;
}

} // namespace bambu_cli
