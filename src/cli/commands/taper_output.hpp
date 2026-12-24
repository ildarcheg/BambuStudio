#pragma once

// How a slope is reported, by the object verbs and by `project apply`.

#include "../layer_taper.hpp"
#include "../project_ops.hpp"   // format_z

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace bambu_cli {

inline nlohmann::json taper_json(const TaperReport& r) {
    const auto round4 = [](double v) { return std::round(v * 1e4) / 1e4; };
    return {{"name", r.name},
            {"from", round4(r.from)},
            {"to", round4(r.to)},
            {"layer_height", round4(r.layer_height)},
            {"end_height", round4(r.end_height)},
            {"step", round4(r.step)},
            {"layers", r.layers},
            {"top", round4(r.top)}};
}

inline std::string taper_line(const TaperReport& r) {
    const auto mm = [](double v) { return format_z(std::round(v * 1e4) / 1e4); };
    return "taper: " + std::to_string(r.layers) + " layers; " + mm(r.layer_height) + " mm up to z " + mm(r.from) +
           ", then about " + mm(r.step) + " mm thinner per layer up to z " + mm(r.to) +
           "; the last layer is " + mm(r.end_height) + " mm";
}

// One line per slope; copies of an object give the same line once.
inline std::vector<std::string> taper_lines(const std::vector<TaperReport>& reports) {
    std::vector<std::string> out;
    for (const TaperReport& r : reports) {
        const std::string line = taper_line(r);
        if (std::find(out.begin(), out.end(), line) == out.end()) out.push_back(line);
    }
    return out;
}

} // namespace bambu_cli
