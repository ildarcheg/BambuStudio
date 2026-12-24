#include "../exit_codes.hpp"
#include "../io.hpp"
#include "../json_output.hpp"
#include "../project_ops.hpp"
#include "../project_state.hpp"
#include "../extern/CLI11/CLI11.hpp"
#include "mutation_runner.hpp"
#include "taper_output.hpp"

#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <numeric>
#include <optional>
#include <sstream>
#include <typeindex>
#include <vector>

namespace bambu_cli {

// Parse one full token as a finite double. Rejects empty tokens, trailing
// garbage ("10x"), and out-of-range values ("1e999") — stod-based parsing
// silently truncated the former and threw std::out_of_range (exit 6,
// wrong class) on the latter. Never throws.
static bool parse_double_strict(const std::string& tok, double& out) {
    if (tok.empty()) return false;
    errno = 0;
    char* end = nullptr;
    const double v = std::strtod(tok.c_str(), &end);
    if (end != tok.c_str() + tok.size()) return false;
    if (errno == ERANGE || !std::isfinite(v)) return false;
    out = v;
    return true;
}

// Parse "x,y[,z]" or uniform "s" into three doubles.
// z_default is used when only 2 values are provided (translate/rotate use 0,
// scale uses 1).
// Returns false if the string is malformed. Never throws — the caller owns
// the contextual invalid_argument ("bad --translate: ...").
static bool parse_triple(const std::string& s, double& x, double& y, double& z,
                         double z_default) {
    if (s.empty()) return false;
    std::vector<double> v;
    std::string cur;
    double parsed = 0.0;
    for (char c : s) {
        if (c == ',') {
            if (!parse_double_strict(cur, parsed)) return false;
            v.push_back(parsed); cur.clear();
        }
        else cur += c;
    }
    if (!cur.empty()) {
        if (!parse_double_strict(cur, parsed)) return false;
        v.push_back(parsed);
    }
    if (v.size() == 1) { x = y = z = v[0]; return true; }   // uniform (e.g. scale)
    if (v.size() == 2) { x = v[0]; y = v[1]; z = z_default; return true; }
    if (v.size() == 3) { x = v[0]; y = v[1]; z = v[2]; return true; }
    return false;
}

// --taper-*, shared by `object add` and `object set-taper`.
struct TaperArgs {
    double       from = 0., to = 0., step = 0., min = 0.;
    CLI::Option *from_opt = nullptr, *to_opt = nullptr, *step_opt = nullptr, *min_opt = nullptr;
};

static void add_taper_options(CLI::App& cmd, TaperArgs& a) {
    a.from_opt = cmd.add_option("--taper-from", a.from,
                                "mm above the bed: from here up, each layer is slightly thinner than the one below");
    a.to_opt   = cmd.add_option("--taper-to", a.to, "mm above the bed: thinning ends here (default: the object's top)");
    a.step_opt = cmd.add_option("--taper-step", a.step,
                                "mm each layer is thinner (default: what reaches the minimum at --taper-to)");
    a.min_opt  = cmd.add_option("--taper-min", a.min, "thinnest layer, mm (default: the printer's minimum)");
}

// nullopt: no slope asked for.
static std::optional<TaperParams> to_taper(const TaperArgs& a) {
    if (a.from_opt->count() == 0) {
        if (a.to_opt->count() + a.step_opt->count() + a.min_opt->count() != 0)
            throw std::invalid_argument("--taper-to, --taper-step and --taper-min need --taper-from");
        return std::nullopt;
    }
    TaperParams p;
    p.from = a.from;
    if (a.to_opt->count() != 0) p.to = a.to;
    if (a.step_opt->count() != 0) p.step = a.step;
    if (a.min_opt->count() != 0) p.min = a.min;
    return p;
}

static MutationOutput with_tapers(std::string message, const std::vector<TaperReport>& reports) {
    MutationOutput out;
    for (const std::string& line : taper_lines(reports)) message += "\n" + line;
    out.message = std::move(message);
    for (const TaperReport& r : reports) out.data["tapers"].push_back(taper_json(r));
    return out;
}

struct ObjectAddArgs {
    std::string in_path;
    std::string plate;
    std::string stl;
    std::string name;
    std::string out_path;
    int         filament  = -1;  // -1 = not specified; 1..N = 1-based extruder slot
    int         count     = 1;
    std::string translate; // "x,y[,z]" in mm
    std::string rotate;    // "rx,ry[,rz]" in degrees
    std::string scale;     // uniform "s" OR per-axis "x,y[,z]"
    TaperArgs   taper;
};

struct ObjectAddTextArgs {
    std::string in_path, plate, text, font, font_file, name = "Text", out_path;
    std::string fit, at, align = "center", valign = "middle";
    double      size = 0., cap_height = 0., thickness = 0., rotate = 0., char_gap = 0., line_gap = 0.;
    bool        mirror = false, bold = false, italic = false, dry_run = false;
    int         filament = -1;
    CLI::Option *size_opt = nullptr, *cap_opt = nullptr, *fit_opt = nullptr, *at_opt = nullptr;
};

// "<a><sep><b>", both finite numbers.
static bool parse_pair(const std::string& s, char sep, double& a, double& b) {
    const size_t pos = s.find(sep);
    return pos != std::string::npos && parse_double_strict(s.substr(0, pos), a) &&
           parse_double_strict(s.substr(pos + 1), b);
}

static AddTextParams to_params(const ObjectAddTextArgs& a) {
    AddTextParams p;
    p.plate     = a.plate;
    p.text      = unescape_text_option(a.text);
    p.font      = a.font;
    p.font_file = a.font_file;
    p.name      = a.name;
    if (a.size_opt->count() + a.cap_opt->count() + a.fit_opt->count() != 1)
        throw std::invalid_argument("give exactly one of --size, --cap-height and --fit");
    if (a.size_opt->count() != 0) {
        p.style.size_mm = a.size;
    } else if (a.cap_opt->count() != 0) {
        p.size_by       = AddTextParams::SizeBy::CapHeight;
        p.cap_height_mm = a.cap_height;
    } else {
        p.size_by = AddTextParams::SizeBy::Box;
        if (!parse_pair(a.fit, 'x', p.box_w_mm, p.box_h_mm))
            throw std::invalid_argument("bad --fit: " + a.fit + " (want <W>x<H> in mm, like 60x20)");
    }
    p.style.thickness_mm = a.thickness;
    p.style.char_gap_mm  = a.char_gap;
    p.style.line_gap_mm  = a.line_gap;
    p.style.bold         = a.bold;
    p.style.italic       = a.italic;
    p.style.halign       = parse_text_halign(a.align);
    p.style.valign       = parse_text_valign(a.valign);
    p.has_at             = a.at_opt->count() != 0;
    if (p.has_at && !parse_pair(a.at, ',', p.at_x, p.at_y))
        throw std::invalid_argument("bad --at: " + a.at + " (want x,y in mm)");
    p.rotate_deg = a.rotate;
    p.mirror     = a.mirror;
    p.filament   = a.filament;
    return p;
}

static double round4(double v) { return std::round(v * 1e4) / 1e4; }

static nlohmann::json added_text_json(const AddedText& t, bool dry_run) {
    const auto point = [](const Slic3r::Vec3d& v) {
        return nlohmann::json::array({round4(v.x()), round4(v.y()), round4(v.z())});
    };
    return {{"name", t.name},
            {"plate", t.plate},
            {"text", t.text},
            {"font", t.face},
            {"font_installed", t.font_installed ? nlohmann::json(*t.font_installed) : nlohmann::json(nullptr)},
            {"size", round4(t.size_mm)},
            {"cap_height", t.cap_height_mm ? nlohmann::json(round4(*t.cap_height_mm)) : nlohmann::json(nullptr)},
            {"width", round4(t.width_mm)},
            {"height", round4(t.height_mm)},
            {"anchor", nlohmann::json::array({round4(t.anchor.x()), round4(t.anchor.y())})},
            {"bbox", {{"min", point(t.bbox.min)}, {"max", point(t.bbox.max)}}},
            {"rotate", t.rotate_deg},
            {"mirror", t.mirror},
            {"notes", t.notes},
            {"dry_run", dry_run}};
}

// The text as --text takes it: one line, line breaks as \n.
static std::string escape_text(const std::string& text) {
    std::string out;
    for (char c : text) {
        if (c == '\n') out += "\\n";
        else if (c == '\\') out += "\\\\";
        else out += c;
    }
    return out;
}

struct ObjectListArgs {
    std::string in_path;
    std::string only_plate;
};

void register_object_subcommands(CLI::App& app, OutputMode* mode_out) {
    auto* object = app.add_subcommand("object", "object-level operations");

    // --- object add ---------------------------------------------------
    auto* add = object->add_subcommand("add", "add an STL as an object on a named plate");
    auto a = std::make_shared<ObjectAddArgs>();
    add->add_option("in",        a->in_path,  "input .3mf")->required();
    add->add_option("--plate",   a->plate,    "target plate name")->required();
    add->add_option("--stl",     a->stl,      "STL file to add")->required();
    add->add_option("--name",    a->name,     "explicit object name (default: stem of --stl)");
    add->add_option("--output",  a->out_path, "output .3mf (defaults to in-place)");
    add->add_option("--filament",  a->filament,  "1-based extruder/filament slot");
    add->add_option("--count",     a->count,     "number of copies (default 1)");
    add->add_option("--translate", a->translate,
                    "x,y[,z] plate-local mm: where the centre of the part's bounding "
                    "box goes (z=0 sinks it halfway; follow with plate drop-to-bed)");
    add->add_option("--rotate",    a->rotate,    "rx,ry[,rz] in degrees, about the part's centre");
    add->add_option("--scale",     a->scale,     "uniform s OR per-axis x,y[,z], about the part's centre");
    add_taper_options(*add, a->taper);
    add->callback([a, mode_out]() {
        OutputMode mode = (mode_out && *mode_out == OutputMode::Json) ? OutputMode::Json : OutputMode::Text;
        const std::string& out = a->out_path.empty() ? a->in_path : a->out_path;

        // CLI-arg parsing (independent of project state). Bad input throws
        // std::invalid_argument which run_mutation's default map routes to
        // usage_error (exit 1). Run this inside the mutator so the run_mutation
        // envelope handles the error path too.
        ObjectRef ref;
        run_mutation(mode, a->in_path, out, [&](ProjectState& state) {
            ManualTransform tf;
            if (!a->translate.empty()) {
                tf.has_translate = true;
                if (!parse_triple(a->translate, tf.tx, tf.ty, tf.tz, 0.0))
                    throw std::invalid_argument("bad --translate: " + a->translate);
            }
            if (!a->rotate.empty()) {
                tf.has_rotate = true;
                if (!parse_triple(a->rotate, tf.rx, tf.ry, tf.rz, 0.0))
                    throw std::invalid_argument("bad --rotate: " + a->rotate);
            }
            if (!a->scale.empty()) {
                tf.has_scale = true;
                if (!parse_triple(a->scale, tf.sx, tf.sy, tf.sz, 1.0))
                    throw std::invalid_argument("bad --scale: " + a->scale);
            }
            const ManualTransform* tf_ptr =
                (tf.has_translate || tf.has_rotate || tf.has_scale) ? &tf : nullptr;

            const std::optional<TaperParams> taper = to_taper(a->taper);

            const int first = static_cast<int>(state.model.objects.size());
            add_object_to_plate(state, a->plate, a->stl, a->name,
                                a->filament, tf_ptr, a->count, &ref);
            const std::string message = "object added: " + ref.object_name + " -> " + out;
            if (!taper) return MutationOutput{message, nullptr};
            std::vector<int> added(state.model.objects.size() - static_cast<size_t>(first));
            std::iota(added.begin(), added.end(), first);
            return with_tapers(message, taper_objects(state, added, *taper));
        });
    });

    // --- object set-taper / remove-taper --------------------------------
    // Group-by-name, as set-filament.
    struct SetTaperArgs { std::string in, name, out; TaperArgs taper; };
    auto* stp = object->add_subcommand("set-taper",
                                       "print the upper part of an object with thinner and thinner layers");
    auto sta = std::make_shared<SetTaperArgs>();
    stp->add_option("in",       sta->in,   "input .3mf")->required();
    stp->add_option("--name",   sta->name, "object name (all copies updated)")->required();
    add_taper_options(*stp, sta->taper);
    sta->taper.from_opt->required();
    stp->add_option("--output", sta->out,  "output .3mf (defaults to in-place)");
    stp->callback([sta, mode_out]() {
        OutputMode mode = (mode_out && *mode_out == OutputMode::Json) ? OutputMode::Json : OutputMode::Text;
        const std::string& out = sta->out.empty() ? sta->in : sta->out;
        run_mutation(mode, sta->in, out, [&](ProjectState& state) {
            return with_tapers("taper set: " + sta->name, set_object_taper(state, sta->name, *to_taper(sta->taper)));
        });
    });

    struct RemoveTaperArgs { std::string in, name, out; };
    auto* rtp = object->add_subcommand("remove-taper",
                                       "clear an object's variable layer heights, also ones made in Bambu Studio");
    auto rta = std::make_shared<RemoveTaperArgs>();
    rtp->add_option("in",       rta->in,   "input .3mf")->required();
    rtp->add_option("--name",   rta->name, "object name (all copies updated)")->required();
    rtp->add_option("--output", rta->out,  "output .3mf (defaults to in-place)");
    rtp->callback([rta, mode_out]() {
        OutputMode mode = (mode_out && *mode_out == OutputMode::Json) ? OutputMode::Json : OutputMode::Text;
        const std::string& out = rta->out.empty() ? rta->in : rta->out;
        run_mutation(mode, rta->in, out, [&](ProjectState& state) {
            const bool any = remove_object_taper(state, rta->name) > 0;
            return (any ? "taper removed: " : "no variable layer heights on: ") + rta->name;
        });
    });

    // --- object add-text ----------------------------------------------
    auto* at = object->add_subcommand("add-text",
                                      "add a text that stays editable in Bambu Studio's Text shape tool");
    auto t = std::make_shared<ObjectAddTextArgs>();
    at->add_option("in",           t->in_path,   "input .3mf")->required();
    at->add_option("--plate",      t->plate,     "target plate name")->required();
    at->add_option("--text",       t->text,      "the text; \\n starts a new line, \\\\ is a backslash")->required();
    at->add_option("--font",       t->font,      "installed font, by the name Bambu Studio lists (Windows only)");
    at->add_option("--font-file",  t->font_file, "font file (regular style) instead of --font");
    t->size_opt = at->add_option("--size", t->size, "Bambu Studio's font size, mm");
    t->cap_opt  = at->add_option("--cap-height", t->cap_height, "size it so that a capital H is at most this high, mm");
    t->fit_opt  = at->add_option("--fit", t->fit, "size it to fit <W>x<H> mm, along x across the text");
    at->add_option("--thickness",  t->thickness, "height of the letters above the bed, mm")->required();
    t->at_opt   = at->add_option("--at", t->at, "x,y plate-local mm of the text's anchor (default: plate middle)");
    at->add_option("--rotate",     t->rotate,    "degrees counter-clockwise, -180..180");
    at->add_flag("--mirror",       t->mirror,    "mirror along the reading direction, before the turn");
    at->add_option("--align",      t->align,     "left, center or right of the anchor (default center)");
    at->add_option("--valign",     t->valign,    "top, middle or bottom at the anchor (default middle)");
    at->add_option("--char-gap",   t->char_gap,  "extra space between letters, mm");
    at->add_option("--line-gap",   t->line_gap,  "extra space between lines, mm");
    at->add_flag("--bold",         t->bold,      "the tool's B button");
    at->add_flag("--italic",       t->italic,    "the tool's I button");
    at->add_option("--name",       t->name,      "object name (default Text)");
    at->add_option("--filament",   t->filament,  "1-based extruder/filament slot");
    at->add_flag("--dry-run",      t->dry_run,   "report sizes and position; write nothing");
    at->add_option("--output",     t->out_path,  "output .3mf (defaults to in-place)");
    at->callback([t, mode_out]() {
        OutputMode mode = (mode_out && *mode_out == OutputMode::Json) ? OutputMode::Json : OutputMode::Text;
        const std::string& out = t->out_path.empty() ? t->in_path : t->out_path;
        run_mutation(mode, t->in_path, out, [&](ProjectState& state) {
            const AddedText added = add_text_object(state, to_params(*t));
            std::ostringstream msg;
            if (t->dry_run)
            {
                msg << "dry-run: " << added.name << ": size " << round4(added.size_mm) << ", ";
                if (added.cap_height_mm) msg << "capital height " << round4(*added.cap_height_mm) << ", ";
                msg << round4(added.width_mm) << " x " << round4(added.height_mm) << " mm";
            }
            else
                msg << "text added: " << added.name << " -> " << out;
            if (mode == OutputMode::Text)
                for (const std::string& note : added.notes) msg << "\nnote: " << note;
            return MutationOutput{msg.str(), added_text_json(added, t->dry_run)};
        }, {}, /*save=*/!t->dry_run);
    });

    // --- object list --------------------------------------------------
    auto* lst = object->add_subcommand("list", "list objects (optionally per plate)");
    auto l = std::make_shared<ObjectListArgs>();
    lst->add_option("in",        l->in_path,    "input .3mf")->required();
    lst->add_option("--plate",   l->only_plate, "filter to one plate");
    lst->callback([l, mode_out]() {
        OutputMode mode = (mode_out && *mode_out == OutputMode::Json) ? OutputMode::Json : OutputMode::Text;
        ProjectState state;
        IoResult lr = load_project(l->in_path, state);
        if (!lr.ok) { emit_error(mode, lr.error_code, lr.error_message); std::exit(lr.exit_code); }

        std::vector<ListedObject> objs = list_objects(state, l->only_plate);
        emit_list_response<ListedObject>(
            mode, "object list", "object_count", "objects", objs,
            [](const ListedObject& o) -> nlohmann::json {
                nlohmann::json j = {
                    {"plate",    o.plate_name},
                    {"name",     o.object_name},
                    {"extruder", o.extruder},
                };
                if (o.text)
                    j["text"] = {{"text", o.text->text}, {"font", o.text->font}, {"size", round4(o.text->size)}};
                if (o.layer_heights) {
                    const ListedLayerHeights& h = *o.layer_heights;
                    j["layer_heights"] = {
                        {"min", round4(h.min)},
                        {"max", round4(h.max)},
                        {"layers", h.layers ? nlohmann::json(*h.layers) : nlohmann::json(nullptr)},
                        {"applies", h.applies ? nlohmann::json(*h.applies) : nlohmann::json(nullptr)}};
                }
                return j;
            },
            [](std::size_t, const ListedObject& o) {
                std::ostringstream s;
                s << "[" << o.plate_name << "] " << o.object_name
                  << " (extruder=" << o.extruder << ")";
                if (o.text)
                    s << " text=\"" << escape_text(o.text->text) << "\" font=\"" << o.text->font
                      << "\" size=" << round4(o.text->size);
                if (o.layer_heights) {
                    const ListedLayerHeights& h = *o.layer_heights;
                    s << " layer-heights=";
                    if (h.applies == false) s << "ignored";
                    else s << round4(h.min) << "-" << round4(h.max);
                    if (h.layers) s << " layers=" << *h.layers;
                }
                s << "\n";
                return s.str();
            });
    });

    // --- object remove ------------------------------------------------
    // Removes ALL ModelObjects whose name matches (group-by-name semantics).
    struct ORmArgs { std::string in, name, out; };
    auto* orm = object->add_subcommand("remove", "remove all objects with the given name");
    auto ora = std::make_shared<ORmArgs>();
    orm->add_option("in",       ora->in,   "input .3mf")->required();
    orm->add_option("--name",   ora->name, "object name (all copies removed)")->required();
    orm->add_option("--output", ora->out,  "output .3mf (defaults to in-place)");
    orm->callback([ora, mode_out]() {
        OutputMode mode = (mode_out && *mode_out == OutputMode::Json) ? OutputMode::Json : OutputMode::Text;
        const std::string& out = ora->out.empty() ? ora->in : ora->out;
        run_mutation(mode, ora->in, out, [&](ProjectState& state) {
            remove_object(state, ora->name);
            return "object removed: " + ora->name;
        });
    });

    // --- object set-filament ------------------------------------------
    // Stamps extruder=N on ALL ModelObjects with the given name (group-by-name).
    // Applies Bug B retrofit guard before setting the extruder key.
    struct SFArgs { std::string in, name, out, part_name; int filament = 0; };
    auto* sf = object->add_subcommand("set-filament", "retrofit filament slot on all objects with the given name");
    auto sa = std::make_shared<SFArgs>();
    sf->add_option("in",         sa->in,        "input .3mf")->required();
    sf->add_option("--name",     sa->name,      "object name (all copies updated)")->required();
    sf->add_option("--filament", sa->filament,  "1-based filament slot")->required();
    sf->add_option("--part",     sa->part_name, "volume name (omit for object-level)");
    sf->add_option("--output",   sa->out,       "output .3mf (defaults to in-place)");
    sf->callback([sa, mode_out]() {
        OutputMode mode = (mode_out && *mode_out == OutputMode::Json) ? OutputMode::Json : OutputMode::Text;
        const std::string& out = sa->out.empty() ? sa->in : sa->out;
        run_mutation(mode, sa->in, out, [&](ProjectState& state) {
            set_object_filament(state, sa->name, sa->filament, sa->part_name);
            if (!sa->part_name.empty())
                return "set-filament: " + sa->name + " part '" + sa->part_name +
                       "' -> " + std::to_string(sa->filament);
            return "set-filament: " + sa->name + " -> " + std::to_string(sa->filament);
        });
    });

    // --- object split-to-parts -------------------------------------------
    // First-match semantics: --name selects the FIRST matching ModelObject.
    // Not group-by-name — splitting across a clone-group is ambiguous (which
    // clone do we split?). Per Phase D prompt (2026-05-22) and Orca report §10.
    struct SplitArgs { std::string in, name, out; };
    auto* spt = object->add_subcommand("split-to-parts",
                                       "split a single-volume object into multiple parts by mesh components");
    auto spa = std::make_shared<SplitArgs>();
    spt->add_option("in",       spa->in,   "input .3mf")->required();
    spt->add_option("--name",   spa->name, "object name (first match)")->required();
    spt->add_option("--output", spa->out,  "output .3mf (defaults to in-place)");
    spt->callback([spa, mode_out]() {
        OutputMode mode = (mode_out && *mode_out == OutputMode::Json)
                          ? OutputMode::Json : OutputMode::Text;
        const std::string& out = spa->out.empty() ? spa->in : spa->out;
        // Mesh-state errors throw typed InvalidStateError (exit 7 via the
        // built-in dispatch ladder); no override map needed.
        run_mutation(mode, spa->in, out, [&](ProjectState& state) {
            size_t parts = split_object_to_parts(state, spa->name);
            return "split-to-parts: " + spa->name + " -> " +
                   std::to_string(parts) + " parts.";
        });
    });

    // --- object merge-parts -----------------------------------------------
    // First-match semantics: --name selects the FIRST matching ModelObject.
    // Not group-by-name — merging across a clone-group is ambiguous (which
    // clone's volumes do we merge?). Per Phase D prompt (2026-05-22) and Orca §10.
    struct MergeArgs { std::string in, name, parts_str, into, out; int filament = -1; };
    auto* mpt = object->add_subcommand("merge-parts",
                                       "merge named volumes of an object into a single new volume");
    auto mpa = std::make_shared<MergeArgs>();
    mpt->add_option("in",          mpa->in,        "input .3mf")->required();
    mpt->add_option("--name",      mpa->name,      "object name (first match)")->required();
    mpt->add_option("--parts",     mpa->parts_str, "comma-separated volume names to merge")->required();
    mpt->add_option("--into",      mpa->into,      "name for the merged result volume")->required();
    mpt->add_option("--filament",  mpa->filament,  "1-based filament slot for merged volume");
    mpt->add_option("--output",    mpa->out,       "output .3mf (defaults to in-place)");
    mpt->callback([mpa, mode_out]() {
        OutputMode mode = (mode_out && *mode_out == OutputMode::Json)
                          ? OutputMode::Json : OutputMode::Text;
        const std::string& out = mpa->out.empty() ? mpa->in : mpa->out;

        // Parse --parts CSV (step a: empty list -> exit 1 before entering run_mutation)
        std::vector<std::string> parts;
        {
            std::istringstream ss(mpa->parts_str);
            std::string tok;
            while (std::getline(ss, tok, ',')) {
                if (!tok.empty()) parts.push_back(tok);
            }
        }
        if (parts.empty()) {
            emit_error(mode, "usage_error", "merge-parts: --parts must not be empty");
            std::exit(to_int(ExitCode::usage_error));
        }

        // Mesh-state errors throw typed InvalidStateError (exit 7 via the
        // built-in dispatch ladder); usage errors (bad --filament) throw
        // invalid_argument (exit 1). No override map needed.
        run_mutation(mode, mpa->in, out, [&](ProjectState& state) {
            MergePartsParams p;
            p.parts    = parts;
            p.into     = mpa->into;
            p.filament = mpa->filament;
            return merge_object_parts(state, mpa->name, p);
        });
    });

    // --- object auto-orient -----------------------------------------------
    // Group-by-name semantics: orients all instances of every ModelObject
    // whose name matches. Each instance drops to bed after orient.
    {
        struct A { std::string in, name, out; };
        auto* sc = object->add_subcommand("auto-orient",
            "auto-orient an object (all clones if group-by-name) and drop to bed");
        auto a = std::make_shared<A>();
        sc->add_option("in", a->in, "input .3mf")->required();
        sc->add_option("--name", a->name, "object name (all clones oriented)")->required();
        sc->add_option("--output", a->out, "output .3mf (defaults to in-place)");
        sc->callback([a, mode_out]() {
            OutputMode mode = (mode_out && *mode_out == OutputMode::Json)
                              ? OutputMode::Json : OutputMode::Text;
            const std::string& out = a->out.empty() ? a->in : a->out;
            MutationExceptionMap overrides = {
                {std::type_index(typeid(std::runtime_error)),
                 {7, "invalid_state"}}
            };
            run_mutation(mode, a->in, out, [&](ProjectState& s) {
                object_auto_orient(s, a->name);
                return "object auto-oriented: " + a->name;
            }, overrides);
        });
    }
}

} // namespace bambu_cli
