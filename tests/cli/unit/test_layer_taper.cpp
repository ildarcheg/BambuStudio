// The slope rules, checked against the function the slicer makes its layers with.
#include <catch2/catch.hpp>

#include "layer_taper.hpp"

#include "libslic3r/Slicing.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

using namespace bambu_cli;
using Catch::Matchers::Contains;

namespace {

constexpr double MAX_HEIGHT = 0.28;   // A1, 0.4 mm nozzle

TaperGeometry object(double height, double h0 = 0.2, double min = 0.08) {
    return {height, height, 0.2, h0, min};
}

TaperParams params(double from, std::optional<double> to = {}, std::optional<double> step = {},
                   std::optional<double> min = {}) {
    TaperParams p;
    p.from = from;
    p.to   = to;
    p.step = step;
    p.min  = min;
    return p;
}

struct Layers { std::vector<double> heights, tops; };

// The layers the slicer makes of <plan>. With <printed>, only those whose
// middle, where the slicer cuts, is below the object's real top.
Layers sliced(const TaperGeometry& g, const TaperPlan& plan, bool printed = true) {
    Slic3r::SlicingParameters sp;
    sp.valid                     = true;
    sp.layer_height              = g.layer_height;
    sp.first_print_layer_height  = g.first_layer;
    sp.first_object_layer_height = g.first_layer;
    sp.min_layer_height          = g.min_height;
    sp.max_layer_height          = std::max(MAX_HEIGHT, g.layer_height);
    sp.object_print_z_max        = g.slicer_height;
    const std::vector<double> z  = Slic3r::generate_object_layers(sp, plan.profile, false);
    Layers out;
    for (size_t i = 0; i + 1 < z.size(); i += 2) {
        if (printed && 0.5 * (z[i] + z[i + 1]) >= g.real_top) break;
        out.heights.push_back(z[i + 1] - z[i]);
        out.tops.push_back(z[i + 1]);
    }
    return out;
}

} // namespace

TEST_CASE("taper: the layers the slicer makes", "[unit][taper]") {
    struct Row {
        TaperGeometry g;
        TaperParams   p;
        size_t        layers;
        double        start, end, last, top;
    };
    TaperGeometry tilted = object(35.9808);
    tilted.real_top      = 30.9808;
    const Row row = GENERATE_COPY(values<Row>({
        {object(30), params(20), 172, 20, 30, 0.08, 30},
        {object(30), params(20, 27), 188, 20, 27, 0.08, 30.04},
        {object(30), params(20, {}, 0.002), 181, 20, 28.34, 0.08, 30.02},
        {object(30), params(20, 24, 0.002), 162, 20, 24.048, 0.154, 30.054},
        {object(30), params(20, {}, 0.05), 224, 20, 20.33, 0.08, 30.01},
        {object(30), params(20, 20.16), 225, 20, 20.16, 0.08, 30},
        {object(30), params(20, {}, {}, 0.1), 167, 20, 30, 0.1, 30},
        {object(30), params(0), 214, 0.2, 30, 0.08, 30},
        {object(30), params(10), 193, 10, 30, 0.08, 30},
        {object(30), params(15), 183, 15, 30, 0.08, 30},
        {object(30), params(25), 161, 25, 30, 0.08, 30},
        {object(30), params(20.05), 171, 20.2, 30, 0.08, 30},
        {object(40), params(30), 222, 30, 40, 0.08, 40},
        {object(30, 0.12), params(20), 266, 20, 30, 0.08, 30},
        {tilted, params(20), 179, 20, 30.9808, 0.08, 30.9808},
    }));
    CAPTURE(row.g.slicer_height, row.g.layer_height, row.p.from, row.p.to.value_or(-1),
            row.p.step.value_or(-1), row.p.min.value_or(-1));

    const TaperPlan plan = plan_taper(row.g, row.p);
    const Layers    got  = sliced(row.g, plan);
    REQUIRE(got.heights.size() == row.layers);
    CHECK(plan.start == Approx(row.start).margin(1e-4));
    CHECK(plan.end == Approx(row.end).margin(1e-4));
    CHECK(got.heights.back() == Approx(row.last).margin(1e-4));
    CHECK(got.tops.back() == Approx(row.top).margin(1e-4));
    for (size_t i = 1; i < got.tops.size() && got.tops[i] < row.start + 1e-4; ++i)
        CHECK(got.heights[i] == Approx(row.g.layer_height).margin(1e-6));
}

TEST_CASE("taper: steps", "[unit][taper]") {
    CHECK(plan_taper(object(30), params(20)).step == Approx(0.001659).margin(1e-6));

    // 100 layers up to z 20; the last step is cut at the minimum.
    const TaperPlan plan = plan_taper(object(30), params(20, {}, 0.05));
    CHECK(plan.step == 0.05);
    const Layers got = sliced(object(30), plan);
    REQUIRE(got.heights.size() > 103);
    CHECK(got.heights[100] == Approx(0.15).margin(1e-6));
    CHECK(got.heights[101] == Approx(0.10).margin(1e-6));
    CHECK(got.heights[102] == Approx(0.08).margin(1e-6));
}

TEST_CASE("taper: the stored list is one the slicer keeps", "[unit][taper]") {
    struct Process { double h0, min; };
    int combinations = 0, refused = 0;
    for (double height : {3.7, 12., 30., 59.95})
        for (double top : {height, height - 5.})
            for (Process process : {Process{0.2, 0.08}, {0.28, 0.08}, {0.12, 0.08}, {0.3, 0.12}})
                for (double part : {0., 1. / 3., 2. / 3., 0.9})
                    for (bool half : {false, true})
                        for (double step : {0., 0.002, 0.03}) {
                            if (top <= 1.) continue;
                            ++combinations;
                            TaperGeometry g = object(height, process.h0, process.min);
                            g.real_top      = top;
                            TaperParams p   = params(part * top);
                            if (half) p.to = 0.5 * (p.from + top);
                            if (step > 0.) p.step = step;
                            CAPTURE(height, top, process.h0, p.from, p.to.value_or(-1), step);

                            TaperPlan plan;
                            try {
                                plan = plan_taper(g, p);
                            } catch (const std::invalid_argument&) {
                                ++refused;
                                continue;
                            }
                            const std::vector<double>& list = plan.profile;
                            REQUIRE(list.size() >= 8);
                            REQUIRE(list.size() % 2 == 0);
                            CHECK(list[0] == 0.);
                            CHECK(list[1] == g.first_layer);
                            CHECK(list[list.size() - 2] == Approx(height).margin(1e-6));

                            const Layers all = sliced(g, plan, /*printed=*/false);
                            bool as_stored = true, never_thicker = true;
                            for (size_t i = 1; i < all.heights.size(); ++i) {
                                const size_t at     = 4 * i;   // two pairs per layer, after the first layer's two
                                const double stored = at + 1 < list.size() ? list[at + 1] : list.back();
                                as_stored &= std::abs(all.heights[i] - stored) <= 2e-6;
                                if (i > 1) never_thicker &= all.heights[i] <= all.heights[i - 1] + 2e-6;
                            }
                            CHECK(as_stored);
                            CHECK(never_thicker);
                            if (!p.to && !p.step)
                                CHECK(std::any_of(all.tops.begin(), all.tops.end(),
                                                  [&](double z) { return std::abs(z - top) <= 1e-4; }));
                        }
    CHECK(combinations == 672);
    CHECK(refused <= 20);
}

TEST_CASE("taper: refused values", "[unit][taper]") {
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();
    const auto refused = [](const TaperGeometry& g, const TaperParams& p, const std::string& text) {
        CAPTURE(p.from, p.to.value_or(-1), p.step.value_or(-1), p.min.value_or(-1), text);
        CHECK_THROWS_AS(plan_taper(g, p), std::invalid_argument);
        CHECK_THROWS_WITH(plan_taper(g, p), Contains(text));
    };
    refused(object(30), params(nan), "finite");
    refused(object(30), params(20, inf), "finite");
    refused(object(30), params(-1), "--taper-from");
    refused(object(30), params(30), "30");
    refused(object(30), params(20, 20), "--taper-to");
    refused(object(30), params(20, 30.01), "30");
    refused(object(30), params(20, {}, 0.), "0.0001");
    refused(object(30), params(20, {}, 0.00009), "0.0001");
    refused(object(30), params(20, {}, {}, 0.07), "0.08");
    refused(object(30), params(20, {}, {}, 0.2), "0.2");
    refused(object(30), params(20, 20.15), "no even slope");
    refused(object(30), params(20, 20.15), "--taper-step");
    refused(object(30, 0.12), params(12.2, 12.42), "no even slope");   // a gap between two layer counts
    refused(object(30), params(20.05, 20.15, 0.002), "thinner");
    refused(object(30), params(20.05, 20.15, 0.002), "20.2");
    refused(object(29.85), params(29.7, {}, 0.002), "thinner");        // the only thinner layer isn't printed
    refused(object(30), params(29.95), "thinner");                     // the start moves up to the top: no step helps
    refused(object(30), params(29.95), "z 30");

    CHECK_THROWS_WITH(check_taper_values(params(20, {}, 0.)), Contains("0.0001"));
    CHECK_NOTHROW(check_taper_values(params(20, 5, 0.002, 3)));        // needs an object to judge
}
