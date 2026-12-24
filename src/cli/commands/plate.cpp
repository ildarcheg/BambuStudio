#include "../io.hpp"
#include "../json_output.hpp"
#include "../plate_pictures.hpp"
#include "../project_ops.hpp"
#include "../project_state.hpp"
#include "../extern/CLI11/CLI11.hpp"
#include "mutation_runner.hpp"

#include <cctype>
#include <cerrno>
#include <climits>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <typeindex>
#include <vector>

namespace bambu_cli {

// Split a comma list strictly: no empty elements (",,", leading or
// trailing comma, empty string) and no surrounding whitespace in a token.
static std::vector<std::string> split_list_strict(const std::string& s,
                                                  const std::string& opt) {
    std::vector<std::string> out;
    std::string cur;
    auto push = [&]() {
        if (cur.empty() || std::isspace(static_cast<unsigned char>(cur.front())) ||
            std::isspace(static_cast<unsigned char>(cur.back())))
            throw std::invalid_argument("bad " + opt + " list: '" + s + "'");
        out.push_back(cur);
        cur.clear();
    };
    for (char ch : s) {
        if (ch == ',') push();
        else cur += ch;
    }
    push();
    return out;
}

// "N[,N...]" -> ints. Rejects junk, out-of-int-range values and empty
// elements (std::invalid_argument -> exit 1). Range rules (N >= 2) belong to
// project_ops.
static std::vector<int> parse_int_list(const std::string& s, const std::string& opt) {
    std::vector<int> out;
    for (const std::string& tok : split_list_strict(s, opt)) {
        errno = 0;
        char* end = nullptr;
        const long long v = std::strtoll(tok.c_str(), &end, 10);
        if (end != tok.c_str() + tok.size() || errno == ERANGE ||
            v < INT_MIN || v > INT_MAX)
            throw std::invalid_argument("bad " + opt + " value: '" + tok + "'");
        out.push_back(static_cast<int>(v));
    }
    return out;
}

// "MM[,MM...]" -> finite doubles. Rejects junk, NaN / inf, overflow and
// empty elements (std::invalid_argument -> exit 1).
static std::vector<double> parse_double_list(const std::string& s, const std::string& opt) {
    std::vector<double> out;
    for (const std::string& tok : split_list_strict(s, opt)) {
        errno = 0;
        char* end = nullptr;
        const double v = std::strtod(tok.c_str(), &end);
        if (end != tok.c_str() + tok.size() || errno == ERANGE || !std::isfinite(v))
            throw std::invalid_argument("bad " + opt + " value: '" + tok + "'");
        out.push_back(v);
    }
    return out;
}

static nlohmann::json pause_points_json(const std::vector<PausePoint>& pts) {
    nlohmann::json arr = nlohmann::json::array();
    for (const PausePoint& p : pts)
        arr.push_back({{"layer", p.layer > 0 ? nlohmann::json(p.layer) : nlohmann::json(nullptr)},
                       {"z", p.z}});
    return arr;
}

static std::string pause_points_text(const std::vector<PausePoint>& pts) {
    std::ostringstream s;
    for (size_t i = 0; i < pts.size(); ++i) {
        if (i) s << ", ";
        if (pts[i].layer > 0) s << "layer " << pts[i].layer << " (z " << format_z(pts[i].z) << ")";
        else                  s << "z " << format_z(pts[i].z);
    }
    return s.str();
}

struct PlateAddArgs {
    std::string in_path;
    std::string name;
    std::string out_path;   // empty -> in-place
};

struct PlateListArgs {
    std::string in_path;
};

struct PlateRemoveArgs {
    std::string in_path;
    std::string name;
    std::string out_path;   // empty -> in-place
};

struct PlateRenameArgs {
    std::string in_path;
    std::string from;
    std::string to;
    std::string out_path;   // empty -> in-place
};

void register_plate_subcommands(CLI::App& app, OutputMode* mode_out) {
    auto* plate = app.add_subcommand("plate", "plate-level operations");

    // --- plate add ----------------------------------------------------
    auto* add = plate->add_subcommand("add", "append a new empty plate");
    auto a = std::make_shared<PlateAddArgs>();
    add->add_option("in", a->in_path, "input .3mf")->required();
    add->add_option("--name", a->name, "new plate name")->required();
    add->add_option("--output", a->out_path, "output .3mf (defaults to in-place)");
    add->callback([a, mode_out]() {
        OutputMode mode = (mode_out && *mode_out == OutputMode::Json) ? OutputMode::Json : OutputMode::Text;
        const std::string& out = a->out_path.empty() ? a->in_path : a->out_path;
        run_mutation(mode, a->in_path, out, [&](ProjectState& state) {
            add_plate(state, a->name);
            return "plate added: " + a->name + " -> " + out;
        });
    });

    // --- plate remove -------------------------------------------------
    auto* rem = plate->add_subcommand("remove", "remove an empty plate");
    auto rm = std::make_shared<PlateRemoveArgs>();
    rem->add_option("in", rm->in_path, "input .3mf")->required();
    rem->add_option("--name", rm->name, "plate to remove")->required();
    rem->add_option("--output", rm->out_path, "output .3mf (defaults to in-place)");
    rem->callback([rm, mode_out]() {
        OutputMode mode = (mode_out && *mode_out == OutputMode::Json) ? OutputMode::Json : OutputMode::Text;
        const std::string& out = rm->out_path.empty() ? rm->in_path : rm->out_path;
        run_mutation(mode, rm->in_path, out, [&](ProjectState& state) {
            remove_plate(state, rm->name);
            return "plate removed: " + rm->name + " -> " + out;
        });
    });

    // --- plate rename -------------------------------------------------
    auto* ren = plate->add_subcommand("rename", "rename an existing plate");
    auto rn = std::make_shared<PlateRenameArgs>();
    ren->add_option("in", rn->in_path, "input .3mf")->required();
    ren->add_option("--from", rn->from, "current plate name")->required();
    ren->add_option("--to",   rn->to,   "new plate name")->required();
    ren->add_option("--output", rn->out_path, "output .3mf (defaults to in-place)");
    ren->callback([rn, mode_out]() {
        OutputMode mode = (mode_out && *mode_out == OutputMode::Json) ? OutputMode::Json : OutputMode::Text;
        const std::string& out = rn->out_path.empty() ? rn->in_path : rn->out_path;
        run_mutation(mode, rn->in_path, out, [&](ProjectState& state) {
            rename_plate(state, rn->from, rn->to);
            return "plate renamed: " + rn->from + " -> " + rn->to + " in " + out;
        });
    });

    // --- plate list ---------------------------------------------------
    auto* lst = plate->add_subcommand("list", "list plate names");
    auto l = std::make_shared<PlateListArgs>();
    lst->add_option("in", l->in_path, "input .3mf")->required();
    lst->callback([l, mode_out]() {
        OutputMode mode = (mode_out && *mode_out == OutputMode::Json) ? OutputMode::Json : OutputMode::Text;
        ProjectState state;
        IoResult lr = load_project(l->in_path, state);
        if (!lr.ok) { emit_error(mode, lr.error_code, lr.error_message); std::exit(lr.exit_code); }

        std::vector<std::string> names = list_plate_names(state);
        emit_list_response<std::string>(
            mode, "plate list", "plate_count", "plates", names,
            [](const std::string& n) -> nlohmann::json { return n; },
            [](std::size_t i, const std::string& n) {
                std::ostringstream s;
                s << (i + 1) << "  " << n << "\n";
                return s.str();
            },
            {{"locked", list_locked_plate_names(state)}});
    });

    // --- plate lock / unlock ------------------------------------------
    for (const bool lock : {true, false}) {
        struct A { std::string in, plate, out; };
        auto* sc = plate->add_subcommand(lock ? "lock" : "unlock",
            lock ? "lock a plate: arrange, center and auto-orient leave it alone"
                 : "unlock a plate");
        auto a = std::make_shared<A>();
        sc->add_option("in", a->in, "input .3mf")->required();
        sc->add_option("--plate", a->plate, "target plate name")->required();
        sc->add_option("--output", a->out, "output .3mf (defaults to in-place)");
        sc->callback([a, mode_out, lock]() {
            OutputMode mode = (mode_out && *mode_out == OutputMode::Json)
                              ? OutputMode::Json : OutputMode::Text;
            const std::string& out = a->out.empty() ? a->in : a->out;
            run_mutation(mode, a->in, out, [&](ProjectState& s) {
                plate_set_locked(s, a->plate, lock);
                return (lock ? "plate locked: " : "plate unlocked: ") + a->plate;
            });
        });
    }

    // --- plate center -------------------------------------------------
    {
        struct A { std::string in, plate, out; };
        auto* sc = plate->add_subcommand("center",
            "center every instance on a plate in XY (Z unchanged)");
        auto a = std::make_shared<A>();
        sc->add_option("in", a->in, "input .3mf")->required();
        sc->add_option("--plate", a->plate, "target plate name")->required();
        sc->add_option("--output", a->out, "output .3mf (defaults to in-place)");
        sc->callback([a, mode_out]() {
            OutputMode mode = (mode_out && *mode_out == OutputMode::Json)
                              ? OutputMode::Json : OutputMode::Text;
            const std::string& out = a->out.empty() ? a->in : a->out;
            run_mutation(mode, a->in, out, [&](ProjectState& s) {
                plate_center(s, a->plate);
                return "plate centered: " + a->plate;
            });
        });
    }

    // --- plate drop-to-bed --------------------------------------------
    {
        struct A { std::string in, plate, out; };
        auto* sc = plate->add_subcommand("drop-to-bed",
            "drop every instance on a plate to z=0 (XY unchanged)");
        auto a = std::make_shared<A>();
        sc->add_option("in", a->in, "input .3mf")->required();
        sc->add_option("--plate", a->plate, "target plate name")->required();
        sc->add_option("--output", a->out, "output .3mf (defaults to in-place)");
        sc->callback([a, mode_out]() {
            OutputMode mode = (mode_out && *mode_out == OutputMode::Json)
                              ? OutputMode::Json : OutputMode::Text;
            const std::string& out = a->out.empty() ? a->in : a->out;
            run_mutation(mode, a->in, out, [&](ProjectState& s) {
                plate_drop_to_bed(s, a->plate);
                return "plate dropped-to-bed: " + a->plate;
            });
        });
    }

    // --- plate arrange ------------------------------------------------
    {
        struct A { std::string in, plate, out; };
        auto* sc = plate->add_subcommand("arrange",
            "arrange objects on a plate (mimics the GUI per-plate Arrange button)");
        auto a = std::make_shared<A>();
        sc->add_option("in", a->in, "input .3mf")->required();
        sc->add_option("--plate", a->plate, "target plate name")->required();
        sc->add_option("--output", a->out, "output .3mf (defaults to in-place)");
        sc->callback([a, mode_out]() {
            OutputMode mode = (mode_out && *mode_out == OutputMode::Json)
                              ? OutputMode::Json : OutputMode::Text;
            const std::string& out = a->out.empty() ? a->in : a->out;
            // PlacementFailure (exit 9) is already mapped by run_mutation's
            // default exception table -- no override needed here.
            run_mutation(mode, a->in, out, [&](ProjectState& s) {
                plate_arrange(s, a->plate);
                return "plate arranged: " + a->plate;
            });
        });
    }

    // --- plate auto-orient --------------------------------------------
    {
        struct A { std::string in, plate, out; };
        auto* sc = plate->add_subcommand("auto-orient",
            "auto-orient every object on a plate and drop to bed");
        auto a = std::make_shared<A>();
        sc->add_option("in", a->in, "input .3mf")->required();
        sc->add_option("--plate", a->plate, "target plate name")->required();
        sc->add_option("--output", a->out, "output .3mf (defaults to in-place)");
        sc->callback([a, mode_out]() {
            OutputMode mode = (mode_out && *mode_out == OutputMode::Json)
                              ? OutputMode::Json : OutputMode::Text;
            const std::string& out = a->out.empty() ? a->in : a->out;
            // std::runtime_error from orient engine -> exit 7 (invalid_state).
            MutationExceptionMap overrides = {
                {std::type_index(typeid(std::runtime_error)),
                 {7, "invalid_state"}}
            };
            run_mutation(mode, a->in, out, [&](ProjectState& s) {
                plate_auto_orient(s, a->plate);
                return "plate auto-oriented: " + a->plate;
            }, overrides);
        });
    }

    // --- plate set-thumbnail ------------------------------------------
    // Exit codes: 1 usage, 2 file not found, 4 unusable picture, 6 plate
    // not found.
    {
        struct A { std::string in, plate, file, out; };
        auto* sc = plate->add_subcommand("set-thumbnail",
            "use a PNG as a plate's picture");
        auto a = std::make_shared<A>();
        sc->add_option("in", a->in, "input .3mf")->required();
        sc->add_option("--plate", a->plate, "target plate name")->required();
        sc->add_option("--file", a->file,
            "square PNG with a side that is a multiple of 128 (512x512 recommended)")
            ->required();
        sc->add_option("--output", a->out, "output .3mf (defaults to in-place)");
        sc->callback([a, mode_out]() {
            OutputMode mode = (mode_out && *mode_out == OutputMode::Json)
                              ? OutputMode::Json : OutputMode::Text;
            const std::string& out = a->out.empty() ? a->in : a->out;
            run_mutation(mode, a->in, out, [&](ProjectState& s) {
                const unsigned int side = set_plate_thumbnail(s, a->plate, a->file);
                MutationOutput r;
                r.message = "thumbnail set on plate '" + a->plate + "': " +
                            std::to_string(side) + "x" + std::to_string(side) +
                            " -> " + out;
                r.data = {{"plate", a->plate}, {"width", side}, {"height", side}};
                return r;
            });
        });
    }

    // --- plate add-pause ----------------------------------------------
    // Pause before layer N (--layer) or at a layer-top height (--z).
    // Exit codes: 1 usage, 5 pause already there, 6 plate not found,
    // 7 state / grid / top-layer refusal (plan 2026-12-11 section 4).
    {
        struct A { std::string in, plate, layers, zs, out; };
        auto* sc = plate->add_subcommand("add-pause",
            "add pauses to a plate: before layer N (--layer) or at a layer-top z (--z)");
        auto a = std::make_shared<A>();
        sc->add_option("in", a->in, "input .3mf")->required();
        sc->add_option("--plate", a->plate, "target plate name")->required();
        auto* o_layer = sc->add_option("--layer", a->layers,
            "1-based object layers N[,N...] (N >= 2); the pause fires before layer N");
        auto* o_z = sc->add_option("--z", a->zs,
            "layer-top heights MM[,MM...] in mm");
        sc->add_option("--output", a->out, "output .3mf (defaults to in-place)");
        sc->callback([a, mode_out, o_layer, o_z]() {
            OutputMode mode = (mode_out && *mode_out == OutputMode::Json)
                              ? OutputMode::Json : OutputMode::Text;
            const std::string& out = a->out.empty() ? a->in : a->out;
            const bool has_layer = o_layer->count() > 0;
            const bool has_z     = o_z->count() > 0;
            run_mutation(mode, a->in, out, [&](ProjectState& s) {
                std::vector<int>    layers;
                std::vector<double> zs;
                if (has_layer) layers = parse_int_list(a->layers, "--layer");
                if (has_z)     zs     = parse_double_list(a->zs, "--z");
                const auto added = add_pauses(s, a->plate, layers, zs);
                MutationOutput r;
                r.message = "pauses added to plate '" + a->plate + "': " +
                            pause_points_text(added) + " -> " + out;
                r.data = {{"plate", a->plate}, {"pauses", pause_points_json(added)}};
                return r;
            });
        });
    }

    // --- plate remove-pause -------------------------------------------
    // Exit codes: 1 usage, 6 plate not found or a target matched no pause,
    // 7 --layer in non-grid mode (plan 2026-12-11 section 5).
    {
        struct A { std::string in, plate, layers, zs, out; bool all = false; };
        auto* sc = plate->add_subcommand("remove-pause",
            "remove pauses from a plate (--layer, --z, or --all)");
        auto a = std::make_shared<A>();
        sc->add_option("in", a->in, "input .3mf")->required();
        sc->add_option("--plate", a->plate, "target plate name")->required();
        auto* o_layer = sc->add_option("--layer", a->layers,
            "1-based object layers N[,N...] whose pauses to remove");
        auto* o_z = sc->add_option("--z", a->zs,
            "stored pause heights MM[,MM...] (matched within 0.0011 mm)");
        sc->add_flag("--all", a->all, "remove every pause on the plate");
        sc->add_option("--output", a->out, "output .3mf (defaults to in-place)");
        sc->callback([a, mode_out, o_layer, o_z]() {
            OutputMode mode = (mode_out && *mode_out == OutputMode::Json)
                              ? OutputMode::Json : OutputMode::Text;
            const std::string& out = a->out.empty() ? a->in : a->out;
            const bool has_layer = o_layer->count() > 0;
            const bool has_z     = o_z->count() > 0;
            run_mutation(mode, a->in, out, [&](ProjectState& s) {
                std::vector<int>    layers;
                std::vector<double> zs;
                if (has_layer) layers = parse_int_list(a->layers, "--layer");
                if (has_z)     zs     = parse_double_list(a->zs, "--z");
                const auto removed = remove_pauses(s, a->plate, layers, zs, a->all);
                MutationOutput r;
                r.message = removed.empty()
                    ? "no pauses on plate '" + a->plate + "'"
                    : "pauses removed from plate '" + a->plate + "': " +
                      pause_points_text(removed) + " -> " + out;
                r.data = {{"plate", a->plate}, {"removed", pause_points_json(removed)}};
                return r;
            });
        });
    }

    // --- plate add-gcode ----------------------------------------------
    // Custom G-code at the start of layer N (--layer) or at a layer-top
    // height (--z), the GUI slider's "Add custom G-code". Exit codes: 1
    // usage or bad text, 2 --gcode-file not readable, 5 custom G-code
    // already there, 6 plate not found, 7 state / grid / top-layer refusal
    // or another item on that layer (plan 2026-12-16 sections 2-4). Both or
    // neither text option is checked in the mutator, not by CLI11, so the
    // usage checks run in the documented order.
    {
        struct A { std::string in, plate, layers, zs, gcode, gcode_file, out; };
        auto* sc = plate->add_subcommand("add-gcode",
            "add custom G-code to a plate: before layer N (--layer) or at a layer-top z (--z)");
        auto a = std::make_shared<A>();
        sc->add_option("in", a->in, "input .3mf")->required();
        sc->add_option("--plate", a->plate, "target plate name")->required();
        auto* o_layer = sc->add_option("--layer", a->layers,
            "1-based object layers N[,N...] (N >= 2); the G-code runs before layer N");
        auto* o_z = sc->add_option("--z", a->zs,
            "layer-top heights MM[,MM...] in mm");
        auto* o_gcode = sc->add_option("--gcode", a->gcode,
            "the G-code text; \\n is a newline, \\\\ a backslash");
        auto* o_file = sc->add_option("--gcode-file", a->gcode_file,
            "read the G-code text from this file (verbatim)");
        sc->add_option("--output", a->out, "output .3mf (defaults to in-place)");
        sc->callback([a, mode_out, o_layer, o_z, o_gcode, o_file]() {
            OutputMode mode = (mode_out && *mode_out == OutputMode::Json)
                              ? OutputMode::Json : OutputMode::Text;
            const std::string& out = a->out.empty() ? a->in : a->out;
            const bool has_layer = o_layer->count() > 0;
            const bool has_z     = o_z->count() > 0;
            CustomGCodeSource src;
            if (o_gcode->count() > 0) { src.text = a->gcode; src.unescape = true; }
            if (o_file->count() > 0)  src.file = a->gcode_file;
            run_mutation(mode, a->in, out, [&](ProjectState& s) {
                std::vector<int>    layers;
                std::vector<double> zs;
                if (has_layer) layers = parse_int_list(a->layers, "--layer");
                if (has_z)     zs     = parse_double_list(a->zs, "--z");
                const auto added = add_custom_gcodes(s, a->plate, layers, zs, src);
                MutationOutput r;
                r.message = "custom G-code added to plate '" + a->plate + "': " +
                            pause_points_text(added.points) + " -> " + out;
                r.data = {{"plate", a->plate},
                          {"custom_gcodes", pause_points_json(added.points)},
                          {"line_count", 1 + summarize_gcode_text(added.gcode).more_lines}};
                return r;
            });
        });
    }

    // --- plate remove-gcode -------------------------------------------
    // Exit codes: 1 usage, 6 plate not found or a target matched no custom
    // G-code, 7 --layer in non-grid mode (plan 2026-12-16 section 4).
    {
        struct A { std::string in, plate, layers, zs, out; bool all = false; };
        auto* sc = plate->add_subcommand("remove-gcode",
            "remove custom G-code from a plate (--layer, --z, or --all)");
        auto a = std::make_shared<A>();
        sc->add_option("in", a->in, "input .3mf")->required();
        sc->add_option("--plate", a->plate, "target plate name")->required();
        auto* o_layer = sc->add_option("--layer", a->layers,
            "1-based object layers N[,N...] whose custom G-code to remove");
        auto* o_z = sc->add_option("--z", a->zs,
            "stored custom G-code heights MM[,MM...] (matched within 0.0011 mm)");
        sc->add_flag("--all", a->all, "remove every custom G-code item on the plate");
        sc->add_option("--output", a->out, "output .3mf (defaults to in-place)");
        sc->callback([a, mode_out, o_layer, o_z]() {
            OutputMode mode = (mode_out && *mode_out == OutputMode::Json)
                              ? OutputMode::Json : OutputMode::Text;
            const std::string& out = a->out.empty() ? a->in : a->out;
            const bool has_layer = o_layer->count() > 0;
            const bool has_z     = o_z->count() > 0;
            run_mutation(mode, a->in, out, [&](ProjectState& s) {
                std::vector<int>    layers;
                std::vector<double> zs;
                if (has_layer) layers = parse_int_list(a->layers, "--layer");
                if (has_z)     zs     = parse_double_list(a->zs, "--z");
                const auto removed = remove_custom_gcodes(s, a->plate, layers, zs, a->all);
                MutationOutput r;
                r.message = removed.empty()
                    ? "no custom G-code on plate '" + a->plate + "'"
                    : "custom G-code removed from plate '" + a->plate + "': " +
                      pause_points_text(removed) + " -> " + out;
                r.data = {{"plate", a->plate}, {"removed", pause_points_json(removed)}};
                return r;
            });
        });
    }

    // --- plate list-pauses --------------------------------------------
    // Read-only. Lists every per-plate custom G-code item (pauses and the
    // GUI's other item types) with its status (plan section 6).
    {
        struct A { std::string in, plate; };
        auto* sc = plate->add_subcommand("list-pauses",
            "list per-plate pauses (and other custom G-code items) with their status");
        auto a = std::make_shared<A>();
        sc->add_option("in", a->in, "input .3mf")->required();
        auto* o_plate = sc->add_option("--plate", a->plate, "only this plate");
        sc->callback([a, mode_out, o_plate]() {
            OutputMode mode = (mode_out && *mode_out == OutputMode::Json)
                              ? OutputMode::Json : OutputMode::Text;
            ProjectState state;
            IoResult lr = load_project(a->in, state);
            if (!lr.ok) { emit_error(mode, lr.error_code, lr.error_message); std::exit(lr.exit_code); }

            std::vector<ListedPlatePauses> plates;
            try {
                if (o_plate->count() > 0 && a->plate.empty())
                    throw std::invalid_argument("--plate must be non-empty");
                plates = list_pauses(state, a->plate);
            } catch (const std::exception& e) {
                auto d = exception_dispatch::dispatch(e);
                emit_error(mode, d.code, d.message);
                std::exit(d.exit_code);
            }

            emit_list_response<ListedPlatePauses>(
                mode, "plate list-pauses", "plate_count", "plates", plates,
                [](const ListedPlatePauses& p) -> nlohmann::json {
                    nlohmann::json items = nlohmann::json::array();
                    for (const auto& it : p.items) {
                        nlohmann::json item = {
                            {"type",   it.type},
                            {"z",      it.z},
                            {"layer",  it.layer > 0 ? nlohmann::json(it.layer)
                                                    : nlohmann::json(nullptr)},
                            {"status", it.status},
                        };
                        // Custom items carry their text (plan 2026-12-16
                        // section 5), already valid UTF-8.
                        if (it.type == "custom") item["gcode"] = it.gcode;
                        items.push_back(std::move(item));
                    }
                    return {
                        {"plate",       p.plate},
                        {"index",       p.index},
                        {"pause_count", p.pause_count},
                        {"items",       items},
                    };
                },
                [](std::size_t, const ListedPlatePauses& p) {
                    std::ostringstream s;
                    s << p.index << "  " << p.plate << "  pauses: " << p.pause_count << "\n";
                    for (const auto& it : p.items) {
                        s << "    " << it.type << "  z=" << format_z(it.z);
                        if (it.layer > 0) s << "  layer=" << it.layer;
                        s << "  " << it.status;
                        // A custom item's first line, JSON-quoted, and how
                        // many lines follow it.
                        if (it.type == "custom") {
                            const GCodeTextSummary g = summarize_gcode_text(it.gcode);
                            s << "  " << nlohmann::json(g.first_line).dump();
                            if (g.more_lines > 0)
                                s << " (+" << g.more_lines << " more line"
                                  << (g.more_lines == 1 ? "" : "s") << ")";
                        }
                        s << "\n";
                    }
                    return s.str();
                });
        });
    }
}

} // namespace bambu_cli
