// bambu-cli `project apply` — batch manifest verb.
// See docs/superpowers/specs/2026-05-31-project-apply-batch-design.md.

#include "../apply_helpers.hpp"
#include "../exception_dispatch.hpp"
#include "../exceptions.hpp"
#include "../io.hpp"
#include "../json_output.hpp"
#include "../plate_pictures.hpp"
#include "../project_ops.hpp"
#include "../project_state.hpp"
#include "../extern/CLI11/CLI11.hpp"
#include "project_apply_internal.hpp"
#include "taper_output.hpp"

#include <boost/filesystem.hpp>
#include <boost/nowide/fstream.hpp>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace bambu_cli {

namespace fs = boost::filesystem;
using nlohmann::json;

// ---------- manifest header validation ----------

void parse_and_validate_manifest(const json& m)
{
    if (!m.is_object())
        throw ManifestFieldError("manifest: top-level value must be an object");

    if (!m.contains("version"))
        throw ManifestFieldError("manifest: missing required key 'version'");
    if (!m["version"].is_number_integer())
        throw ManifestFieldError("manifest: 'version' must be an integer");
    int version = m["version"].get<int>();
    if (version != 1)
        throw ManifestFieldError(
            "manifest: unsupported manifest version: " + std::to_string(version));

    if (!m.contains("operations"))
        throw ManifestFieldError("manifest: missing required key 'operations'");
    if (!m["operations"].is_array())
        throw ManifestFieldError("manifest: 'operations' must be an array");

    for (auto it = m.begin(); it != m.end(); ++it) {
        const std::string& key = it.key();
        if (key != "version" && key != "operations")
            throw ManifestFieldError("manifest: unknown top-level key '" + key + "'");
    }

    if (m["operations"].size() > MAX_MANIFEST_OPS) {
        std::ostringstream os;
        os << "manifest exceeds maximum of " << MAX_MANIFEST_OPS
           << " operations (got " << m["operations"].size() << ")";
        throw ManifestFieldError(os.str());
    }

    // Per-step minimum shape: must be object with a non-empty string "op".
    std::size_t i = 0;
    for (const auto& step : m["operations"]) {
        ++i;
        if (!step.is_object())
            throw ManifestFieldError(
                "step " + std::to_string(i) + ": must be a JSON object");
        if (!step.contains("op"))
            throw ManifestFieldError(
                "step " + std::to_string(i) + ": missing required field 'op'");
        if (!step["op"].is_string())
            throw ManifestFieldError(
                "step " + std::to_string(i) + ": 'op' must be a string");
        if (step["op"].get<std::string>().empty())
            throw ManifestFieldError(
                "step " + std::to_string(i) + ": 'op' must be non-empty");
    }
}

// ---------- manifest directory for object.add ----------

// Per-call manifest directory, set by run_apply before dispatch and read
// by object.add. Thread-local so future parallel invocations remain safe.
static thread_local std::string g_manifest_dir;

// ---------- plate pause field parsing ----------

namespace {

struct PauseTargets {
    bool                has_layers = false;
    bool                has_z      = false;
    std::vector<int>    layers;
    std::vector<double> zs;
};

// Required, non-empty string 'plate' (an empty name would match the first
// unnamed plate).
std::string parse_pause_plate(const json& step, const char* op)
{
    if (!step.contains("plate") || !step["plate"].is_string())
        throw ManifestFieldError(std::string(op) + ": missing or non-string 'plate'");
    std::string plate = step["plate"].get<std::string>();
    if (plate.empty())
        throw ManifestFieldError(std::string(op) + ": 'plate' must be non-empty");
    return plate;
}

// Optional 'layers' (non-empty array of integers in 2..INT_MAX, range-
// checked on the JSON number before narrowing) and 'z' (non-empty array of
// finite numbers). Floats, bools and strings are rejected. <fires> ends the
// range message: "the pause fires" / "the custom G-code runs" (before layer N).
PauseTargets parse_pause_targets(const json& step, const char* op,
                                 const char* fires = "the pause fires")
{
    PauseTargets t;
    if (step.contains("layers")) {
        const json& ls = step["layers"];
        if (!ls.is_array() || ls.empty())
            throw ManifestFieldError(std::string(op) +
                                     ": 'layers' must be a non-empty array of integers");
        for (const json& v : ls) {
            if (!v.is_number_integer())
                throw ManifestFieldError(std::string(op) + ": 'layers' entry " +
                                         v.dump() + " is not an integer");
            const bool in_range = v.is_number_unsigned()
                ? v.get<std::uint64_t>() >= 2 &&
                  v.get<std::uint64_t>() <= static_cast<std::uint64_t>(INT_MAX)
                : v.get<std::int64_t>() >= 2 &&
                  v.get<std::int64_t>() <= static_cast<std::int64_t>(INT_MAX);
            if (!in_range)
                throw ManifestFieldError(std::string(op) + ": 'layers' entry " +
                                         v.dump() + " is out of range (2.." +
                                         std::to_string(INT_MAX) + "; " + fires +
                                         " before layer N)");
            t.layers.push_back(v.get<int>());
        }
        t.has_layers = true;
    }
    if (step.contains("z")) {
        const json& zs = step["z"];
        if (!zs.is_array() || zs.empty())
            throw ManifestFieldError(std::string(op) +
                                     ": 'z' must be a non-empty array of numbers");
        for (const json& v : zs) {
            if (!v.is_number())
                throw ManifestFieldError(std::string(op) + ": 'z' entry " +
                                         v.dump() + " is not a number");
            const double z = v.get<double>();
            if (!std::isfinite(z))
                throw ManifestFieldError(std::string(op) + ": 'z' entry " +
                                         v.dump() + " is not finite");
            t.zs.push_back(z);
        }
        t.has_z = true;
    }
    return t;
}

// Optional boolean 'all' of a remove op, exclusive with 'layers' / 'z'; one
// of them is required.
bool parse_remove_all(const json& step, const char* op, const PauseTargets& t)
{
    bool all = false;
    if (step.contains("all")) {
        if (!step["all"].is_boolean())
            throw ManifestFieldError(std::string(op) + ": 'all' must be a boolean");
        all = step["all"].get<bool>();
    }
    if (all && (t.has_layers || t.has_z))
        throw ManifestFieldError(std::string(op) +
                                 ": 'all' is exclusive with 'layers' / 'z'");
    if (!all && !t.has_layers && !t.has_z)
        throw ManifestFieldError(std::string(op) +
                                 ": give 'layers', 'z' or \"all\": true");
    return all;
}

// ---------- object.add-text field parsing ----------

constexpr const char* ADD_TEXT_OP = "object.add-text";

[[noreturn]] void add_text_error(const std::string& what)
{
    throw ManifestFieldError(std::string(ADD_TEXT_OP) + ": " + what);
}

// Each reads one optional field; <fallback> if it is absent.
std::string text_string(const json& step, const char* key, const std::string& fallback = {})
{
    if (!step.contains(key)) return fallback;
    if (!step[key].is_string()) add_text_error(std::string("'") + key + "' must be a string");
    return step[key].get<std::string>();
}
double text_number(const json& step, const char* key, double fallback = 0.)
{
    if (!step.contains(key)) return fallback;
    if (!step[key].is_number()) add_text_error(std::string("'") + key + "' must be a number");
    return step[key].get<double>();
}
bool text_flag(const json& step, const char* key)
{
    if (!step.contains(key)) return false;
    if (!step[key].is_boolean()) add_text_error(std::string("'") + key + "' must be true or false");
    return step[key].get<bool>();
}
void text_pair(const json& step, const char* key, double& a, double& b)
{
    const json& v = step[key];
    if (!v.is_array() || v.size() != 2 || !v[0].is_number() || !v[1].is_number())
        add_text_error(std::string("'") + key + "' must be an array of two numbers");
    a = v[0].get<double>();
    b = v[1].get<double>();
}

AddTextParams parse_add_text(const json& step, const std::string& manifest_dir)
{
    require_only(step, {"op", "plate", "text", "font", "font_file", "size", "cap_height", "fit", "thickness", "at",
                        "rotate", "mirror", "align", "valign", "char_gap", "line_gap", "bold", "italic", "name",
                        "filament"});
    for (const char* key : {"plate", "text", "thickness"})
        if (!step.contains(key)) add_text_error(std::string("missing required field '") + key + "'");
    if (step.contains("size") + step.contains("cap_height") + step.contains("fit") != 1)
        add_text_error("give exactly one of 'size', 'cap_height' and 'fit'");
    if (step.contains("font") == step.contains("font_file"))
        add_text_error("give exactly one of 'font' and 'font_file'");

    AddTextParams p;
    p.plate     = text_string(step, "plate");
    p.text      = text_string(step, "text");   // JSON has done the escapes
    p.font      = text_string(step, "font");
    p.font_file = text_string(step, "font_file");
    if (!p.font_file.empty()) {   // relative to the manifest, as object.add's 'stl'
        fs::path file = p.font_file;
        if (!file.is_absolute() && !manifest_dir.empty()) file = fs::path(manifest_dir) / file;
        p.font_file = file.string();
    }
    p.name          = text_string(step, "name", p.name);
    p.style.size_mm = text_number(step, "size", p.style.size_mm);
    if (step.contains("cap_height")) {
        p.size_by       = AddTextParams::SizeBy::CapHeight;
        p.cap_height_mm = text_number(step, "cap_height");
    } else if (step.contains("fit")) {
        p.size_by = AddTextParams::SizeBy::Box;
        text_pair(step, "fit", p.box_w_mm, p.box_h_mm);
    }
    p.style.thickness_mm = text_number(step, "thickness");
    p.style.char_gap_mm  = text_number(step, "char_gap");
    p.style.line_gap_mm  = text_number(step, "line_gap");
    p.style.bold         = text_flag(step, "bold");
    p.style.italic       = text_flag(step, "italic");
    try {
        p.style.halign = parse_text_halign(text_string(step, "align", "center"));
        p.style.valign = parse_text_valign(text_string(step, "valign", "middle"));
    } catch (const ManifestFieldError&) {
        throw;
    } catch (const std::invalid_argument& e) {
        add_text_error(e.what());
    }
    p.has_at = step.contains("at");
    if (p.has_at) text_pair(step, "at", p.at_x, p.at_y);
    p.rotate_deg = text_number(step, "rotate");
    p.mirror     = text_flag(step, "mirror");
    if (step.contains("filament")) p.filament = parse_filament(step, "filament");
    return p;
}

// First plate named <name>, or nullptr.
Slic3r::PlateData* find_plate(ProjectState& s, const std::string& name)
{
    for (Slic3r::PlateData* p : s.plate_data)
        if (p && p->plate_name == name) return p;
    return nullptr;
}

// Stop tracking the items of <type> this manifest added on <plate> and a
// remove op has now removed, so a later re-add at the same z is attributed
// to its own step. Only entries of <type> match: a pause and a custom item
// never share a z within 1e-6 through ops, so this is defensive.
void untrack_removed(ProjectState& s, const std::string& plate,
                     const std::vector<PausePoint>& removed,
                     Slic3r::CustomGCode::Type type)
{
    Slic3r::PlateData* pd = find_plate(s, plate);
    auto& ap = s.added_pauses;
    ap.erase(std::remove_if(ap.begin(), ap.end(), [&](const AddedPause& a) {
                 if (a.plate != pd || a.type != type) return false;
                 for (const PausePoint& p : removed)
                     if (std::abs(p.z - a.z) <= 1e-6) return true;
                 return false;
             }),
             ap.end());
}

} // namespace

// ---------- post-loop re-check of added pauses and custom G-code ----------

namespace {

// The op that adds items of <type>, for the re-check's error report.
const char* add_op_of(Slic3r::CustomGCode::Type type)
{
    return type == Slic3r::CustomGCode::Custom ? ADD_GCODE_OP : ADD_PAUSE_OP;
}

} // namespace

void recheck_added_pauses(ProjectState& state)
{
    std::vector<AddedPause> kept;
    for (const AddedPause& a : state.added_pauses) {
        const auto pit = std::find(state.plate_data.begin(), state.plate_data.end(), a.plate);
        if (a.plate == nullptr || pit == state.plate_data.end())
            continue;                                   // plate removed
        const int index = static_cast<int>(pit - state.plate_data.begin());
        const auto& map = state.model.plates_custom_gcodes;
        const auto mit  = map.find(index);
        if (mit == map.end())
            continue;                                   // item removed
        const bool present = std::any_of(
            mit->second.gcodes.begin(), mit->second.gcodes.end(),
            [&](const Slic3r::CustomGCode::Item& it) {
                return it.type == a.type && std::abs(it.print_z - a.z) <= 1e-6;
            });
        if (!present)
            continue;                                   // item removed
        kept.push_back(a);
    }
    std::stable_sort(kept.begin(), kept.end(),
                     [](const AddedPause& x, const AddedPause& y) {
                         return x.step_index < y.step_index;
                     });
    for (const AddedPause& a : kept) {
        const auto pit = std::find(state.plate_data.begin(), state.plate_data.end(), a.plate);
        const int index = static_cast<int>(pit - state.plate_data.begin());
        // An item added in grid mode was placed by layer arithmetic. If the
        // plate has left grid mode since (a raft, a layer_height override,
        // ...), the object layers moved under it although the height may
        // still pass the non-grid checks.
        const std::string name = layer_item_name(a.type);
        if (a.added_in_grid) {
            const std::string blocker = plate_grid_blocker(state, index);
            if (!blocker.empty())
                throw AddedPauseRecheckError(
                    name + " at z " + format_z(a.z) + " on plate '" +
                    state.plate_data[static_cast<size_t>(index)]->plate_name +
                    "': layer mapping changed since the " + name + " was added: " +
                    blocker + "; re-add it with --z (re-checked after the last step)",
                    a.step_index, add_op_of(a.type));
        }
        try {
            check_layer_item_z(state, index, a.z, a.type);
        } catch (const InvalidStateError& e) {
            throw AddedPauseRecheckError(
                std::string(e.what()) + " (re-checked after the last step)",
                a.step_index, add_op_of(a.type));
        }
    }
    state.added_pauses = std::move(kept);
}

void recheck_tapers(ProjectState& state)
{
    std::vector<SetTaper> kept;
    for (const SetTaper& t : state.set_tapers) {
        const auto& objects = state.model.objects;
        const auto  it      = std::find_if(objects.begin(), objects.end(), [&](const Slic3r::ModelObject* object) {
            return object && object->id().id == t.facts.object_id;
        });
        if (it == objects.end()) continue;                          // object removed
        const auto now = layer_height_facts(**it, state.project_config);
        if (!now) continue;                                         // heights removed
        if (const auto conflict = layer_heights_conflict(t.facts, *now))
            throw TaperRecheckError("object '" + (*it)->name + "': " + *conflict +
                                        (now->applies ? "; set the slope after the step that changes this" : "") +
                                        " (re-checked after the last step)",
                                    t.step_index, t.op);
        kept.push_back(t);
        update_report(kept.back(), **it, state.project_config);     // a later precise_z_height changes the numbers
    }
    state.set_tapers = std::move(kept);
}

// ---------- handler registry ----------

HandlerRegistry::HandlerRegistry()
{
    // ---------- plate ops ----------
    m_handlers["plate.add"].fn = [](ProjectState& s, const json& step) {
        require_only(step, {"op", "name"});
        if (!step.contains("name"))
            throw ManifestFieldError("plate.add: missing required field 'name'");
        if (!step["name"].is_string())
            throw ManifestFieldError("plate.add: 'name' must be a string");
        add_plate(s, step["name"].get<std::string>());
    };

    m_handlers["plate.remove"].fn = [](ProjectState& s, const json& step) {
        require_only(step, {"op", "name"});
        if (!step.contains("name") || !step["name"].is_string())
            throw ManifestFieldError("plate.remove: missing or non-string 'name'");
        remove_plate(s, step["name"].get<std::string>());
    };

    m_handlers["plate.rename"].fn = [](ProjectState& s, const json& step) {
        require_only(step, {"op", "from", "to"});
        if (!step.contains("from") || !step["from"].is_string())
            throw ManifestFieldError("plate.rename: missing or non-string 'from'");
        if (!step.contains("to") || !step["to"].is_string())
            throw ManifestFieldError("plate.rename: missing or non-string 'to'");
        rename_plate(s, step["from"].get<std::string>(), step["to"].get<std::string>());
    };

    m_handlers["plate.center"].fn = [](ProjectState& s, const json& step) {
        require_only(step, {"op", "plate"});
        if (!step.contains("plate") || !step["plate"].is_string())
            throw ManifestFieldError("plate.center: missing or non-string 'plate'");
        plate_center(s, step["plate"].get<std::string>());
    };

    m_handlers["plate.drop-to-bed"].fn = [](ProjectState& s, const json& step) {
        require_only(step, {"op", "plate"});
        if (!step.contains("plate") || !step["plate"].is_string())
            throw ManifestFieldError("plate.drop-to-bed: missing or non-string 'plate'");
        plate_drop_to_bed(s, step["plate"].get<std::string>());
    };

    m_handlers["plate.arrange"].fn = [](ProjectState& s, const json& step) {
        require_only(step, {"op", "plate"});
        if (!step.contains("plate") || !step["plate"].is_string())
            throw ManifestFieldError("plate.arrange: missing or non-string 'plate'");
        plate_arrange(s, step["plate"].get<std::string>());
    };

    for (const bool lock : {true, false}) {
        const std::string op = lock ? "plate.lock" : "plate.unlock";
        m_handlers[op].fn = [op, lock](ProjectState& s, const json& step) {
            require_only(step, {"op", "plate"});
            if (!step.contains("plate") || !step["plate"].is_string())
                throw ManifestFieldError(op + ": missing or non-string 'plate'");
            plate_set_locked(s, step["plate"].get<std::string>(), lock);
        };
    }

    m_handlers["plate.auto-orient"].fn = [](ProjectState& s, const json& step) {
        require_only(step, {"op", "plate"});
        if (!step.contains("plate") || !step["plate"].is_string())
            throw ManifestFieldError("plate.auto-orient: missing or non-string 'plate'");
        plate_auto_orient(s, step["plate"].get<std::string>());
    };
    m_handlers["plate.auto-orient"].overrides = {
        { std::type_index(typeid(std::runtime_error)), {7, "invalid_state"} },
    };

    // A relative 'file' resolves against the manifest's directory, as
    // object.add's 'stl' does. A later step that changes the plate's parts
    // makes the picture stale, so this op goes after them.
    m_handlers["plate.set-thumbnail"].fn = [](ProjectState& s, const json& step) {
        require_only(step, {"op", "plate", "file"});
        const char* op = "plate.set-thumbnail";
        const std::string plate = parse_pause_plate(step, op);
        if (!step.contains("file") || !step["file"].is_string())
            throw ManifestFieldError(std::string(op) + ": missing or non-string 'file'");
        fs::path p = step["file"].get<std::string>();
        if (!p.is_absolute() && !g_manifest_dir.empty())
            p = fs::path(g_manifest_dir) / p;
        set_plate_thumbnail(s, plate, p.string());
    };

    // plate.add-pause / plate.remove-pause (plan 2026-12-11 section 3).
    // Shape and type errors are ManifestFieldError (exit 1); semantic
    // errors come from add_pauses / remove_pauses unchanged.
    m_handlers[ADD_PAUSE_OP].fn = [](ProjectState& s, const json& step) {
        require_only(step, {"op", "plate", "layers", "z"});
        const char* op = ADD_PAUSE_OP;
        const std::string plate = parse_pause_plate(step, op);
        const PauseTargets t = parse_pause_targets(step, op);
        if (!t.has_layers && !t.has_z)
            throw ManifestFieldError(std::string(op) +
                                     ": give 'layers', 'z' or both");
        const auto added = add_pauses(s, plate, t.layers, t.zs);
        // add_pauses succeeded, so the plate exists; it resolves names to
        // the first match, as find_plate does here.
        Slic3r::PlateData* pd = find_plate(s, plate);
        for (const PausePoint& p : added)
            s.added_pauses.push_back({pd, p.z, 0, p.grid});   // step_index: run_apply
    };

    m_handlers["plate.remove-pause"].fn = [](ProjectState& s, const json& step) {
        require_only(step, {"op", "plate", "layers", "z", "all"});
        const char* op = "plate.remove-pause";
        const std::string plate = parse_pause_plate(step, op);
        const PauseTargets t = parse_pause_targets(step, op);
        const bool all = parse_remove_all(step, op, t);
        const auto removed = remove_pauses(s, plate, t.layers, t.zs, all);
        untrack_removed(s, plate, removed, Slic3r::CustomGCode::PausePrint);
    };

    // plate.add-gcode / plate.remove-gcode (plan 2026-12-16 section 2).
    // Shape and type errors are ManifestFieldError (exit 1); everything
    // else comes from add_custom_gcodes / remove_custom_gcodes unchanged.
    // 'gcode' is taken verbatim (JSON has its own escapes); a relative
    // 'gcode_file' resolves against the manifest's directory, as
    // object.add's 'stl' does.
    m_handlers[ADD_GCODE_OP].fn = [](ProjectState& s, const json& step) {
        require_only(step, {"op", "plate", "layers", "z", "gcode", "gcode_file"});
        const char* op = ADD_GCODE_OP;
        const std::string plate = parse_pause_plate(step, op);
        const PauseTargets t = parse_pause_targets(step, op, "the custom G-code runs");
        if (!t.has_layers && !t.has_z)
            throw ManifestFieldError(std::string(op) +
                                     ": give 'layers', 'z' or both");
        const bool has_text = step.contains("gcode");
        const bool has_file = step.contains("gcode_file");
        if (has_text && has_file)
            throw ManifestFieldError(std::string(op) +
                                     ": give 'gcode' or 'gcode_file', not both");
        if (!has_text && !has_file)
            throw ManifestFieldError(std::string(op) + ": give 'gcode' or 'gcode_file'");
        CustomGCodeSource src;
        if (has_text) {
            if (!step["gcode"].is_string())
                throw ManifestFieldError(std::string(op) + ": 'gcode' must be a string");
            src.text = step["gcode"].get<std::string>();
        } else {
            if (!step["gcode_file"].is_string())
                throw ManifestFieldError(std::string(op) + ": 'gcode_file' must be a string");
            fs::path p = step["gcode_file"].get<std::string>();
            if (!p.is_absolute() && !g_manifest_dir.empty())
                p = fs::path(g_manifest_dir) / p;
            src.file = p.string();
        }
        const AddedCustomGCodes added = add_custom_gcodes(s, plate, t.layers, t.zs, src);
        Slic3r::PlateData* pd = find_plate(s, plate);
        for (const PausePoint& p : added.points)
            s.added_pauses.push_back({pd, p.z, 0, p.grid, Slic3r::CustomGCode::Custom});
    };

    m_handlers["plate.remove-gcode"].fn = [](ProjectState& s, const json& step) {
        require_only(step, {"op", "plate", "layers", "z", "all"});
        const char* op = "plate.remove-gcode";
        const std::string plate = parse_pause_plate(step, op);
        const PauseTargets t = parse_pause_targets(step, op, "the custom G-code runs");
        const bool all = parse_remove_all(step, op, t);
        const auto removed = remove_custom_gcodes(s, plate, t.layers, t.zs, all);
        untrack_removed(s, plate, removed, Slic3r::CustomGCode::Custom);
    };

    // ---------- object ops ----------
    m_handlers["object.add"].fn = [](ProjectState& s, const json& step) {
        require_only(step, {"op", "plate", "stl", "name",
                            "filament", "count", "translate", "rotate", "scale", "taper"});
        if (!step.contains("plate") || !step["plate"].is_string())
            throw ManifestFieldError("object.add: missing or non-string 'plate'");
        if (!step.contains("stl") || !step["stl"].is_string())
            throw ManifestFieldError("object.add: missing or non-string 'stl'");

        // STL path resolution: JSON-relative.
        fs::path stl_p = step["stl"].get<std::string>();
        if (!stl_p.is_absolute() && !g_manifest_dir.empty())
            stl_p = fs::path(g_manifest_dir) / stl_p;
        stl_p = fs::weakly_canonical(stl_p);

        std::string name;
        if (step.contains("name")) {
            if (!step["name"].is_string())
                throw ManifestFieldError("object.add: 'name' must be a string");
            name = step["name"].get<std::string>();
        }
        int         filament  = step.contains("filament") ? parse_filament(step, "filament") : -1;
        int         count     = 1;
        if (step.contains("count")) {
            if (!step["count"].is_number_integer())
                throw ManifestFieldError("object.add: 'count' must be an integer");
            count = step["count"].get<int>();
            if (count < 1)
                throw ManifestFieldError("object.add: 'count' must be >= 1");
        }

        ManualTransform tf = parse_transform(step);
        const ManualTransform* tf_ptr =
            (tf.has_translate || tf.has_rotate || tf.has_scale) ? &tf : nullptr;
        std::optional<TaperParams> taper;
        if (step.contains("taper")) taper = parse_taper(step);

        const int first = static_cast<int>(s.model.objects.size());
        add_object_to_plate(s,
                            step["plate"].get<std::string>(),
                            stl_p.string(),
                            name,
                            filament,
                            tf_ptr,
                            count,
                            nullptr);
        if (taper) taper_added_objects(s, first, *taper);
    };

    m_handlers["object.set-taper"].fn = [](ProjectState& s, const json& step) {
        require_only(step, {"op", "name", "taper"});
        if (!step.contains("name") || !step["name"].is_string())
            throw ManifestFieldError("object.set-taper: missing or non-string 'name'");
        set_object_taper(s, step["name"].get<std::string>(), parse_taper(step));
    };

    m_handlers["object.remove-taper"].fn = [](ProjectState& s, const json& step) {
        require_only(step, {"op", "name"});
        if (!step.contains("name") || !step["name"].is_string())
            throw ManifestFieldError("object.remove-taper: missing or non-string 'name'");
        remove_object_taper(s, step["name"].get<std::string>());
    };

    m_handlers[ADD_TEXT_OP].fn = [](ProjectState& s, const json& step) {
        const AddedText added = add_text_object(s, parse_add_text(step, g_manifest_dir));
        s.notes.insert(s.notes.end(), added.notes.begin(), added.notes.end());
    };

    m_handlers["object.remove"].fn = [](ProjectState& s, const json& step) {
        require_only(step, {"op", "name"});
        if (!step.contains("name") || !step["name"].is_string())
            throw ManifestFieldError("object.remove: missing or non-string 'name'");
        remove_object(s, step["name"].get<std::string>());
    };

    m_handlers["object.set-filament"].fn = [](ProjectState& s, const json& step) {
        require_only(step, {"op", "name", "filament", "part"});
        if (!step.contains("name") || !step["name"].is_string())
            throw ManifestFieldError("object.set-filament: missing or non-string 'name'");
        int filament = parse_filament(step, "filament");
        std::string part;
        if (step.contains("part")) {
            if (!step["part"].is_string())
                throw ManifestFieldError("object.set-filament: 'part' must be a string");
            part = step["part"].get<std::string>();
        }
        set_object_filament(s, step["name"].get<std::string>(), filament, part);
    };

    m_handlers["object.auto-orient"].fn = [](ProjectState& s, const json& step) {
        require_only(step, {"op", "name"});
        if (!step.contains("name") || !step["name"].is_string())
            throw ManifestFieldError("object.auto-orient: missing or non-string 'name'");
        object_auto_orient(s, step["name"].get<std::string>());
    };
    m_handlers["object.auto-orient"].overrides = {
        { std::type_index(typeid(std::runtime_error)), {7, "invalid_state"} },
    };

    m_handlers["object.split-to-parts"].fn = [](ProjectState& s, const json& step) {
        require_only(step, {"op", "name"});
        if (!step.contains("name") || !step["name"].is_string())
            throw ManifestFieldError("object.split-to-parts: missing or non-string 'name'");
        split_object_to_parts(s, step["name"].get<std::string>());
    };
    // No overrides: mesh-state errors are typed InvalidStateError (exit 7
    // via the built-in dispatch ladder).

    m_handlers["object.merge-parts"].fn = [](ProjectState& s, const json& step) {
        require_only(step, {"op", "name", "parts", "into", "filament"});
        if (!step.contains("name") || !step["name"].is_string())
            throw ManifestFieldError("object.merge-parts: missing or non-string 'name'");
        if (!step.contains("parts") || !step["parts"].is_array() || step["parts"].empty())
            throw ManifestFieldError("object.merge-parts: 'parts' must be a non-empty array of strings");
        if (!step.contains("into") || !step["into"].is_string())
            throw ManifestFieldError("object.merge-parts: missing or non-string 'into'");

        MergePartsParams p;
        for (const auto& v : step["parts"]) {
            if (!v.is_string())
                throw ManifestFieldError("object.merge-parts: 'parts' entry must be a string");
            p.parts.push_back(v.get<std::string>());
        }
        p.into     = step["into"].get<std::string>();
        p.filament = step.contains("filament") ? parse_filament(step, "filament") : -1;

        merge_object_parts(s, step["name"].get<std::string>(), p);
    };
    // No overrides: mesh-state errors are typed InvalidStateError (exit 7
    // via the built-in dispatch ladder); bad filament values are usage
    // errors (invalid_argument -> exit 1).

    // ---- config.set ----
    m_handlers["config.set"].fn = [](ProjectState& s, const json& step) {
        require_only(step, {"op", "object", "key", "value", "values"});
        std::string object_name;
        if (step.contains("object")) {
            if (!step["object"].is_string())
                throw ManifestFieldError("config.set: 'object' must be a string");
            object_name = step["object"].get<std::string>();
        }

        const bool has_single = step.contains("key") || step.contains("value");
        const bool has_batch  = step.contains("values");
        if (has_single && has_batch)
            throw ManifestFieldError("config.set: 'key'/'value' and 'values' are mutually exclusive");
        if (!has_single && !has_batch)
            throw ManifestFieldError("config.set: provide either 'key'+'value' or 'values'");

        if (has_single) {
            if (!step.contains("key") || !step["key"].is_string())
                throw ManifestFieldError("config.set: missing or non-string 'key'");
            if (!step.contains("value") || !step["value"].is_string())
                throw ManifestFieldError("config.set: missing or non-string 'value'");
            config_set(s, object_name,
                       step["key"].get<std::string>(),
                       step["value"].get<std::string>());
            return;
        }

        // Batch form.
        const auto& vs = step["values"];
        if (!vs.is_object())
            throw ManifestFieldError("config.set: 'values' must be an object");
        if (vs.empty())
            throw ManifestFieldError("config.set: 'values' must be non-empty");
        for (auto it = vs.begin(); it != vs.end(); ++it) {
            if (!it.value().is_string())
                throw ManifestFieldError(
                    "config.set: 'values' entry '" + it.key() + "' must be a string");
            try {
                config_set(s, object_name, it.key(), it.value().get<std::string>());
            } catch (const std::exception& inner) {
                throw ConfigBatchError(it.key(), exception_dispatch::dispatch(inner));
            }
        }
    };

    // ---- config.unset ----
    m_handlers["config.unset"].fn = [](ProjectState& s, const json& step) {
        require_only(step, {"op", "object", "key", "keys"});
        std::string object_name;
        if (step.contains("object")) {
            if (!step["object"].is_string())
                throw ManifestFieldError("config.unset: 'object' must be a string");
            object_name = step["object"].get<std::string>();
        }

        const bool has_single = step.contains("key");
        const bool has_batch  = step.contains("keys");
        if (has_single && has_batch)
            throw ManifestFieldError("config.unset: 'key' and 'keys' are mutually exclusive");
        if (!has_single && !has_batch)
            throw ManifestFieldError("config.unset: provide either 'key' or 'keys'");

        if (has_single) {
            if (!step["key"].is_string())
                throw ManifestFieldError("config.unset: 'key' must be a string");
            config_unset(s, object_name, step["key"].get<std::string>());
            return;
        }

        const auto& ks = step["keys"];
        if (!ks.is_array() || ks.empty())
            throw ManifestFieldError("config.unset: 'keys' must be a non-empty array");
        for (const auto& v : ks) {
            if (!v.is_string())
                throw ManifestFieldError("config.unset: 'keys' entry must be a string");
            std::string key = v.get<std::string>();
            try {
                config_unset(s, object_name, key);
            } catch (const std::exception& inner) {
                throw ConfigBatchError(key, exception_dispatch::dispatch(inner));
            }
        }
    };
}

const HandlerEntry& HandlerRegistry::lookup(const std::string& op) const
{
    auto it = m_handlers.find(op);
    if (it == m_handlers.end())
        throw ManifestFieldError("unknown op: '" + op + "'");
    return it->second;
}

// ---------- file load ----------

namespace {

json load_manifest_file(const std::string& path)
{
    if (!fs::exists(path)) {
        throw FileNotFoundError("manifest file not found: " + path);
    }
    boost::nowide::ifstream in(path);   // UTF-8 path, as main() hands it over
    if (!in) {
        throw FileNotFoundError("cannot open manifest file: " + path);
    }
    json m;
    try {
        in >> m;
    } catch (const json::parse_error& e) {
        // Re-throw as a std::runtime_error so the dispatch table maps it
        // to exit 3 (parse_failure) with nlohmann's line/column message.
        throw std::runtime_error(
            std::string("manifest JSON parse error: ") + e.what());
    }
    return m;
}

} // namespace

// ---------- CLI registration ----------

struct ApplyArgs {
    std::string in_path;
    std::string manifest_path;
    std::string out_path;     // empty = in-place
    bool        dry_run = false;
};

static void run_apply(OutputMode mode, const ApplyArgs& a);

void register_project_apply_subcommand(CLI::App* project_cmd, OutputMode* mode_out)
{
    auto* apply = project_cmd->add_subcommand(
        "apply",
        "apply a JSON manifest of mutations against the input project");
    auto a = std::make_shared<ApplyArgs>();
    apply->add_option("in",         a->in_path,       "input .3mf")->required();
    apply->add_option("--manifest", a->manifest_path, "path to manifest JSON")->required();
    apply->add_option("--output",   a->out_path,      "output .3mf (defaults to in-place)");
    apply->add_flag(  "--dry-run",  a->dry_run,
                      "validate + apply in-memory; skip save_project");
    apply->callback([a, mode_out]() {
        OutputMode mode = (mode_out && *mode_out == OutputMode::Json)
                          ? OutputMode::Json : OutputMode::Text;
        run_apply(mode, *a);
    });
}

// ---------- main flow ----------

static void run_apply(OutputMode mode, const ApplyArgs& a)
{
    // Stage 1-3: load + parse + header-validate the manifest. No .3mf touched yet.
    json manifest;
    try {
        manifest = load_manifest_file(a.manifest_path);
        parse_and_validate_manifest(manifest);
    } catch (const std::exception& e) {
        auto d = exception_dispatch::dispatch(e);
        emit_error(mode, d.code, d.message);
        std::exit(d.exit_code);
    }

    // Stage 3b: capture manifest directory for object.add STL path resolution.
    g_manifest_dir = fs::path(a.manifest_path).parent_path().string();

    // Stage 4: load the .3mf.
    ProjectState state;
    IoResult lr = load_project(a.in_path, state);
    if (!lr.ok) {
        emit_error(mode, lr.error_code, lr.error_message);
        std::exit(lr.exit_code);
    }

    // Stage 5: dispatch each op.
    static const HandlerRegistry registry;
    std::size_t step_index = 0;
    std::vector<std::string> notes;
    const std::vector<LayerHeightFacts> heights_before = snapshot_layer_heights(state);
    for (const auto& step : manifest["operations"]) {
        ++step_index;
        const std::string op = step["op"].get<std::string>();
        const HandlerEntry* entry = nullptr;
        try {
            entry = &registry.lookup(op);   // may throw ManifestFieldError
            const std::size_t tracked = state.added_pauses.size();
            entry->fn(state, step);
            // Stamp the items this step added (plate.add-pause,
            // plate.add-gcode) with the step index, for the post-loop
            // re-check's error report.
            for (std::size_t i = tracked; i < state.added_pauses.size(); ++i)
                state.added_pauses[i].step_index = static_cast<int>(step_index);
            for (SetTaper& t : state.set_tapers)
                if (t.step_index == 0) {
                    t.step_index = static_cast<int>(step_index);
                    t.op         = op;
                }
            for (const std::string& note : state.notes)
                notes.push_back("step " + std::to_string(step_index) + " (op '" + op + "'): " + note);
            state.notes.clear();
        } catch (const ConfigBatchError& cbe) {
            const auto& d = cbe.dispatched();
            json data;
            data["step"]        = step_index;
            data["op"]          = op;
            data["failing_key"] = cbe.failing_key();
            std::ostringstream msg;
            msg << "step " << step_index << " (op '" << op
                << "', failing_key '" << cbe.failing_key() << "'): " << d.message;
            emit_error(mode, d.code, msg.str(), data);
            std::exit(d.exit_code);
        } catch (const std::exception& e) {
            auto d = exception_dispatch::dispatch(
                e, entry ? entry->overrides : MutationExceptionMap{});
            json data;
            data["step"] = step_index;
            data["op"]   = op;
            std::ostringstream msg;
            msg << "step " << step_index << " (op '" << op << "'): " << d.message;
            emit_error(mode, d.code, msg.str(), data);
            std::exit(d.exit_code);
        }
    }

    // Stage 5b: re-check the pauses, custom G-code items and slopes this
    // manifest added against the final state (on --dry-run too). A failure is
    // reported as a failure of the step that added it; nothing is written.
    const auto fail_step = [&](const std::exception& e, int step, const std::string& op) {
        auto d = exception_dispatch::dispatch(e);
        json data;
        data["step"] = step;
        data["op"]   = op;
        std::ostringstream msg;
        msg << "step " << step << " (op '" << op << "'): " << d.message;
        emit_error(mode, d.code, msg.str(), data);
        std::exit(d.exit_code);
    };
    try {
        recheck_added_pauses(state);
        recheck_tapers(state);
        for (std::string& note : layer_height_notes(heights_before, state)) notes.push_back(std::move(note));
    } catch (const AddedPauseRecheckError& e) {
        fail_step(e, e.step_index(), e.op());
    } catch (const TaperRecheckError& e) {
        fail_step(e, e.step_index(), e.op());
    } catch (const std::exception& e) {
        auto d = exception_dispatch::dispatch(e);
        emit_error(mode, d.code, d.message);
        std::exit(d.exit_code);
    }

    // Stage 5c: the custom G-code pre-store check save_project runs, here
    // too so --dry-run fails exactly as the real run would (save_project
    // keeps its own call).
    {
        IoResult cr = check_custom_gcode_keys(state);
        if (!cr.ok) {
            emit_error(mode, cr.error_code, cr.error_message);
            std::exit(cr.exit_code);
        }
    }

    // Stage 6: save (skip on --dry-run).
    const std::string& out = a.out_path.empty() ? a.in_path : a.out_path;
    if (!a.dry_run) {
        IoResult sr = save_project(state, out);
        if (!sr.ok) {
            emit_error(mode, sr.error_code, sr.error_message);
            std::exit(sr.exit_code);
        }
    }

    json data;
    data["steps_applied"] = manifest["operations"].size();
    data["dry_run"] = a.dry_run;
    if (!a.dry_run) data["output"] = out;
    if (!notes.empty()) data["notes"] = notes;
    std::vector<std::string> taper_text;   // copies of an object give the same line once
    for (const SetTaper& t : state.set_tapers) {
        json entry             = taper_json(t.report);
        entry["manifest_step"] = t.step_index;
        data["tapers"].push_back(entry);
        const std::string line = "step " + std::to_string(t.step_index) + ": " + taper_line(t.report);
        if (std::find(taper_text.begin(), taper_text.end(), line) == taper_text.end()) taper_text.push_back(line);
    }

    std::string msg = (a.dry_run ? "dry-run: " : "applied ")
                    + std::to_string(manifest["operations"].size()) + " ops"
                    + (a.dry_run ? std::string{} : (" -> " + out));
    if (mode == OutputMode::Text) {
        for (const std::string& line : taper_text) msg += "\n" + line;
        for (const std::string& note : notes) msg += "\nnote: " + note;
    }
    emit_ok(mode, "ok", msg, data);
}

} // namespace bambu_cli
