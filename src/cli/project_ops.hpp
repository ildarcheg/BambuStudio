#pragma once

#include "exit_codes.hpp"
#include "project_state.hpp"
#include "text_layout.hpp"

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace bambu_cli {

// Result of a project_ops mutation. Pure — no I/O.
struct OpResult {
    bool        ok           = false;
    int         exit_code    = 0;
    std::string error_code;
    std::string error_message;
};

// Add a new empty plate to <state>. <name> must be unique among existing
// plate names — otherwise exit 5 (duplicate_name).
OpResult add_plate(ProjectState& state, const std::string& name);

// Remove an existing plate from <state>. The plate must exist (else exit 6).
// If the plate contains any objects/instances, removal is refused (exit 6).
OpResult remove_plate(ProjectState& state, const std::string& name);

// Rename an existing plate from <from> to <to>. <to> must be non-empty (else
// exit 1). <to> must not already be in use (else exit 5). <from> must exist
// (else exit 6).
OpResult rename_plate(ProjectState& state,
                      const std::string& from,
                      const std::string& to);

// Get all plate names in order.
std::vector<std::string> list_plate_names(const ProjectState& state);

// Object handle returned by add_object_to_plate. Owns nothing; just an alias.
struct ObjectRef {
    int object_idx   = -1;
    int instance_idx = -1;
    std::string object_name;
};

// Optional per-call transform for add_object_to_plate (M6).
// When any of has_translate/has_rotate/has_scale is true, auto-arrange is
// skipped and T·R·S is applied (in that order: scale, then rotate, then
// translate). Off-bed AABB check runs on every instance.
// Rotation values are in degrees (converted to radians in project_ops.cpp).
struct ManualTransform {
    bool   has_translate = false;
    bool   has_rotate    = false;
    bool   has_scale     = false;
    double tx = 0, ty = 0, tz = 0;
    double rx = 0, ry = 0, rz = 0;       // degrees
    double sx = 1, sy = 1, sz = 1;       // per-axis (uniform sets all three to s)
};

// Add <count> copies of an STL as separate ModelObjects on the named plate.
// Each copy is a deep-clone (add_object(const ModelObject&)) so it gets a
// distinct internal ObjectID and 3MF object_id on save — required for the BBS
// 3MF obj_inst_map to round-trip correctly (the loader keys on 3MF object_id;
// duplicate keys collapse to one entry, breaking objects_and_instances rebuild).
//
// Stamps vol->source.input_file (G/Bug-B fix) on every volume of every copy.
// Calls clear_instances() after each deep-copy (load_stl preserves the STL's
// own instance vector; leaving it causes off-by-one in count).
//
// Auto-arrange uses a sqrt-grid layout (cell_size = max(bbox+margin, 20mm);
// cols = ceil(sqrt(N)) derived from total count, not per-iteration).
// Manual transforms use stacking mode (all N copies at the same pose).
//
// Off-bed AABB check (manual only) uses scale-only, rotation excluded —
// matching the GUI's own off-bed approximation.
// Multi-plate placement applies BBS stride (bed × 1.2) to the plate world
// origin so objects land at correct world coords on plate > 1.
//
// <filament_idx>: -1 = not specified (skip extruder assignment); 1..N = 1-based
// extruder slot. Out-of-range → exit_code 1 (usage_error); state rolled back.
// <count>: clamped to max(1, count). Off-bed → exit_code 9 (placement_failure).
OpResult add_object_to_plate(ProjectState& state,
                             const std::string& plate_name,
                             const std::string& stl_path,
                             const std::string& object_name,
                             int filament_idx                = -1,
                             const ManualTransform* tf       = nullptr,
                             int count                       = 1,
                             ObjectRef* out_ref              = nullptr);

// List objects per plate (returns flat list of {plate_name, object_name}).
struct ListedText { std::string text; std::string font; double size = 0.; };
struct ListedObject {
    std::string plate_name;
    std::string object_name;
    int         extruder;
    std::optional<ListedText> text;   // set for a text object
    std::optional<ListedLayerHeights> layer_heights;   // set for an object with variable layer heights
};
std::vector<ListedObject> list_objects(const ProjectState& state,
                                       const std::string& only_plate = {});

// ---- Layer height taper (layer_taper.hpp) ---------------------------------

// Put a slope on each of the objects, all or none. Replaces the variable layer
// heights they had. Records the slopes in state.set_tapers and what the user
// should know in state.notes.
// Error codes: 1 (a value that doesn't fit), 7 (an object or project that
// doesn't allow a slope).
std::vector<TaperReport> taper_objects(ProjectState& state, const std::vector<int>& object_indices,
                                       const TaperParams& p);

// The same for objects just added, from index <first> to the last one. If they
// don't rest on the bed, the error says how to add them: they aren't saved.
std::vector<TaperReport> taper_added_objects(ProjectState& state, int first, const TaperParams& p);

// The same for every object with that name. Exit 6 if there is none.
std::vector<TaperReport> set_object_taper(ProjectState& state, const std::string& name, const TaperParams& p);

// Clear the variable layer heights of every object with that name, also ones
// made in Bambu Studio. Returns how many objects had any. Exit 6 if no object
// has that name.
int remove_object_taper(ProjectState& state, const std::string& name);

// The layer heights in the project that the slicer would use now.
std::vector<LayerHeightFacts> snapshot_layer_heights(const ProjectState& state);

// One note for each object of the snapshot whose layer heights no longer fit.
// Objects that are gone, or whose heights were set or removed since, don't count.
std::vector<std::string> layer_height_notes(const std::vector<LayerHeightFacts>& before, const ProjectState& state);

// ---- M9: object remove + object set-filament ------------------------------

// Remove ALL ModelObjects whose name == <object_name> from the project.
// Detaches them from all plates (obj_inst_map + objects_and_instances), then
// deletes them from the model and renumbers remaining object-index references.
// Group-by-name semantics: if N ModelObjects share the same name (e.g., from
// `object add --count N`), all N are removed in one call.
// Error codes:
//   exit 6 (unknown_reference) — no matching object found
OpResult remove_object(ProjectState& state, const std::string& object_name);

// Stamp extruder=N on ALL ModelObjects whose name == <object_name>.
// Group-by-name semantics (same N-object logic as remove_object above).
// Also applies the Bug B retrofit guard: if any volume's source.input_file is
// empty, it is populated from obj->input_file before setting the extruder key.
//
// <part_name>: "" (default) = object-level (write to ModelObject::config for
//              every matching object).
//              non-empty    = per-volume by name: scans ALL volumes across all
//              matched objects and sets extruder on every volume whose
//              vol->name == part_name. Throws std::out_of_range (exit 6) if no
//              volume with that name is found across all matched objects.
//              Error message: "part name '<NAME>' not found across <K> matching
//              object(s)".
//
// Error codes:
//   exit 6 (unknown_reference) — no matching object found
//                                OR part_name not found in any matched object
//   exit 1 (usage_error)       — filament_idx out of range [1, slot_count]
OpResult set_object_filament(ProjectState& state,
                             const std::string& object_name,
                             int filament_idx,
                             const std::string& part_name = "");

// ---- M7: config set / unset / list ----------------------------------------

// A single key-value config entry (used by config_list).
struct ConfigEntry {
    std::string key;
    std::string value;
};

// Set a config key on the project-level config (empty object_name) or on the
// per-object config of the first matching ModelObject.
// Error codes:
//   exit 4 (bad_config)        — unknown key or set_deserialize parse failure
//   exit 6 (unknown_reference) — object_name not found
OpResult config_set(ProjectState& state,
                    const std::string& object_name,
                    const std::string& key,
                    const std::string& value);

// Remove a config key from the project-level config or per-object config.
// Error codes:
//   exit 4 (bad_config)        — unknown key in print_config_def
//   exit 6 (unknown_reference) — object_name not found, OR key not set on target
OpResult config_unset(ProjectState& state,
                      const std::string& object_name,
                      const std::string& key);

// List config entries. If only_changed is true, only keys whose value differs
// from libslic3r defaults are returned. Otherwise, all keys currently set on
// the target are returned.
// Error codes (in OpResult, but config_list returns the list directly):
//   If object_name is provided and not found, returns empty vector.
// NOTE: for project_config against libslic3r defaults, many keys may differ
//   because the printer preset sets them — that's expected.
std::vector<ConfigEntry> config_list(const ProjectState& state,
                                     const std::string& object_name,
                                     bool only_changed);

// ---- D1: object split-to-parts --------------------------------------------

// Split the FIRST ModelObject whose name == <name> into multiple volumes by
// disconnected mesh components. First-match semantics — does NOT operate on
// all objects sharing the name (unlike remove_object / set_object_filament).
//
// Design decision: first-match, not group-by-name, because it is ambiguous
// which clone to split when N copies share the same name. Per Phase D prompt
// (2026-05-22) and OrcaSlicer CLI report §10 — both defer the group case.
//
// Throws:
//   std::out_of_range    if name not found in state.model.objects  (-> exit 6)
//   std::invalid_argument if:
//     - the object has != 1 volume                                  (-> exit 7 via override)
//     - that volume is not ModelVolumeType::MODEL_PART              (-> exit 7 via override)
//     - it is a text, which would no longer be editable             (-> exit 7)
//     - the mesh has only 1 connected component                     (-> exit 7 via override)
//
// Returns the number of resulting volumes (always >= 2 on success).
size_t split_object_to_parts(ProjectState& state, const std::string& name);

// Plate origin formula in world coordinates, mirroring BBS PartPlateList
// stride: stride_xy = bed_extent * (1 + LOGICAL_PART_PLATE_GAP) with
// LOGICAL_PART_PLATE_GAP = 1.0/5.0 = 0.2. Plate 1 (1-based) returns (0,0,0).
//
// Column count is derived from <total_plates> (matches the GUI helper
// PartPlate.cpp:4776 compute_colum_count(m_plate_count)). Deriving cols
// from plate_index_1based gives wrong x/y for any plate past the first
// row of a layout with more plates than the index -- e.g. plate 3 in a
// 5-plate layout. Sibling parity: OrcaSlicer src/cli/placement.cpp::
// plate_origin_offset uses the same total_plates input.
//
// Exposed for unit/regression testing of the multi-plate stride.
Slic3r::Vec3d plate_world_origin(int plate_index_1based, int total_plates,
                                 double bed_width, double bed_height);

// ---- Layout operations (2026-05-29) ---------------------------------------

// Center every instance on <plate_name> to the plate-bed centroid in XY.
// Z unchanged on each instance. Empty plate: success no-op.
// Errors:
//   exit 6 (unknown_reference) — plate not found
OpResult plate_center(ProjectState& state, const std::string& plate_name);

// Drop every instance on <plate_name> so its world-space mesh min-Z equals 0.
// XY unchanged on each instance. Computes per-volume world matrix
// (instance × volume) and iterates the volume's convex hull only, NOT
// the full mesh — same algorithm as the GUI's
// GLVolume::world_matrix() + ModelVolume::get_convex_hull() at
// slic3r/GUI/Gizmos/GizmoObjectManipulation.cpp:36-50. Empty plate:
// success no-op.
// Errors:
//   exit 6 (unknown_reference) — plate not found
OpResult plate_drop_to_bed(ProjectState& state, const std::string& plate_name);

// Auto-orient every instance on <plate_name> using
// orientation::orient(ModelInstance*) (libslic3r/Orient.hpp:163), then
// implicitly drop every instance to bed (Z translation, hull-based).
// Empty plate: success no-op.
// Errors:
//   exit 6 (unknown_reference) — plate not found
//   exit 7 (invalid_state)     — orient engine failure (propagated)
OpResult plate_auto_orient(ProjectState& state, const std::string& plate_name);

// Auto-orient every instance of every ModelObject whose name matches
// <object_name> (group-by-name semantics — same as remove_object and
// set_object_filament), then drop each instance to bed independently.
// Per-instance operation; plate membership is irrelevant here.
// Errors:
//   exit 6 (unknown_reference) — no matching object found
//   exit 7 (invalid_state)     — orient engine failure (propagated)
OpResult object_auto_orient(ProjectState& state, const std::string& object_name);

// Arrange every instance on <plate_name> via arrangement::arrange()
// with parameters pulled from state.project_config (via
// update_arrange_params + update_selected_items_inflation +
// get_shrink_bedpts in libslic3r/Arrange.hpp). Bed shape and excludes
// constructed from project_config; bed_exclude_area parsed as
// consecutive groups of 4 rectangular points.
//
// Translation is normalized to plate-local before arrange() (since
// get_instance_arrange_poly returns world-coord translation per
// Model.cpp:4240) and re-added after via plate_world_origin.
//
// Empty plate: success no-op.
// Errors:
//   exit 1 (usage_error)        — printable_area missing/degenerate, or
//                                 bed_exclude_area point count not multiple of 4
//   exit 6 (unknown_reference)  — plate not found
//   exit 9 (placement_failure)  — one or more items did not fit (bed_idx != 0)
OpResult plate_arrange(ProjectState& state, const std::string& plate_name);

// ---- Plate lock (2026-12-23) -----------------------------------------------

// Set or clear the plate's lock, the format's own `locked` attribute. Bambu
// Studio's Arrange and Auto-orient skip a locked plate. Here plate_center,
// plate_arrange, plate_auto_orient and object_auto_orient refuse one with
// InvalidStateError (exit 7) before they move anything; adding objects and
// plate_drop_to_bed still work.
// Errors:
//   exit 6 (unknown_reference) — plate not found
OpResult plate_set_locked(ProjectState& state, const std::string& plate_name, bool locked);

// Names of the locked plates, in plate order.
std::vector<std::string> list_locked_plate_names(const ProjectState& state);

// ---- Text objects (2026-12-23) --------------------------------------------

struct AddTextParams {
    enum class SizeBy { Size, CapHeight, Box };

    std::string plate;
    std::string text;               // UTF-8
    std::string font;               // face name; exactly one of font / font_file
    std::string font_file;
    std::string name = "Text";      // object and part name
    SizeBy      size_by       = SizeBy::Size;   // Size: style.size_mm
    double      cap_height_mm = 0.;             // CapHeight
    double      box_w_mm = 0., box_h_mm = 0.;   // Box
    TextStyle   style;
    bool        has_at = false;     // false: the middle of the plate
    double      at_x = 0., at_y = 0.;           // plate-local, where the anchor goes
    double      rotate_deg = 0.;    // counter-clockwise from above, -180..180
    bool        mirror   = false;   // along the reading direction, before the turn
    int         filament = -1;      // -1: not specified; else a 1-based slot
};

struct AddedText {
    std::string           name, plate, text, face;
    std::optional<bool>   font_installed;       // nullopt: can't tell on this system
    double                size_mm = 0.;
    std::optional<double> cap_height_mm;        // nullopt: the font has no capital H
    double                width_mm = 0., height_mm = 0.;   // along / across the reading direction
    Slic3r::Vec2d         anchor = Slic3r::Vec2d::Zero();  // plate-local
    Slic3r::BoundingBoxf3 bbox;                            // plate-local, mirrored and turned
    double                rotate_deg = 0.;
    bool                  mirror = false;
    std::vector<std::string> notes;             // things the user should know
};

// Add the kind of object Bambu Studio's "Text shape" tool makes when nothing
// is selected, so that it can be retyped there. Everything is checked before
// <state> changes.
//
// The mesh keeps its own origin (the anchor) and is never mirrored; turn and
// mirror are in the instance. The filament goes on the object: the tool
// stamps one on the part, which would beat a later `object set-filament`.
//
// Throws:
//   std::invalid_argument  a bad value, or no size fits        (-> exit 1)
//   FileNotFoundError      font_file not readable              (-> exit 2)
//   BadConfigError         font or character not usable        (-> exit 4)
//   std::out_of_range      no such plate                       (-> exit 6)
//   PlacementFailure       the turned letters leave the plate  (-> exit 9)
AddedText add_text_object(ProjectState& state, const AddTextParams& params);

// ---- D2: object merge-parts -----------------------------------------------

// Parameters for merge_object_parts. --parts must be non-empty (validated by
// the caller before calling this function).
struct MergePartsParams {
    std::vector<std::string> parts;   // volume names to merge (non-empty)
    std::string              into;    // name for the resulting merged volume
    int                      filament = -1;  // 1-based extruder slot, -1 = auto
};

// Merge named volumes of FIRST-MATCHING object <name> into a single new volume.
// First-match semantics -- NOT group-by-name. Splitting across a clone-group is
// ambiguous (which clone's volumes do we merge?). Per Phase D prompt (2026-05-22)
// and OrcaSlicer CLI report §10 -- both defer the group case.
//
// 8-step deterministic validation (fail-fast, must run in this exact order):
//   b. First-match on <name>. Unknown -> std::out_of_range           (exit 6)
//   c. Each part by name in obj.volumes. Unknown -> std::out_of_range (exit 6)
//   d. --into must not exist. Collision -> DuplicateNameError          (exit 5)
//   e. --filament range [1, slot_count]. Out of range -> std::out_of_range (exit 6)
//   f. Each source must be MODEL_PART. Not -> std::invalid_argument    (exit 7 via override)
//      ... and not a text, which would no longer be editable           (exit 7)
//   g. Each source mesh non-empty. Empty -> std::invalid_argument      (exit 7 via override)
//   h. Filament agreement (if --filament not given). Disagree -> std::invalid_argument (exit 7)
//   i. Per-volume config: only "extruder" allowed. Other key -> std::invalid_argument (exit 7)
//
// (Step a -- empty --parts -- is validated in the CLI callback BEFORE run_mutation,
//  so it exits 1 directly without hitting this function.)
//
// On success: places merged volume at the lowest-indexed source slot (deterministic
// under --parts reordering), deletes source volumes, returns success message.
std::string merge_object_parts(ProjectState& state,
                               const std::string& name,
                               const MergePartsParams& p);

// ---- Plate pauses and custom G-code (plans 2026-12-11-plate-pause-at-layer,
// 2026-12-16-plate-custom-gcode-at-layer) -----------------------------------
//
// Pauses live in Model::plates_custom_gcodes, keyed by the 0-based plate
// index, as CustomGCode::PausePrint items {print_z, PausePrint, 1, "", ""}.
// Custom G-code items share the map as {print_z, Custom, 1, "", text}. Both
// go through the same checks; the differences are noted on each function.
//
// "Grid mode" applies when none of the --layer grid guards fire
// (multi_nozzle_diameter_mode on; precise_z_height or raft_layers > 0 on the
// project or any object on the plate; an object layer_height override that
// differs from the project's; a variable layer_height_profile; a
// layer_config_ranges entry that sets layer_height; a missing or
// non-positive project layer_height). In grid mode layer N has its top at
//   Z(N) = first + (N-1)*h
// with h = project layer_height and first = initial_layer_print_height
// (h when <= 0), stored rounded to 1e-6.

// One pause point. layer is the 1-based object layer, 0 when unknown
// (non-grid mode, or off the grid). z is the stored print_z in mm.
// grid is true when the point was resolved in grid mode (add_pauses: the
// add ran in grid mode, whether from --layer or --z).
struct PausePoint {
    int    layer = 0;
    double z     = 0.0;
    bool   grid  = false;
};

// Why the plate at 0-based <plate_index> is not in grid mode (the first
// --layer grid guard that fires, e.g. "raft_layers > 0"), or "" when it is.
// Throws std::out_of_range for a bad plate_index.
std::string plate_grid_blocker(const ProjectState& state, int plate_index);

// A z for text output and messages: rounded to 1e-6, fixed notation, no
// trailing zeros or trailing '.' (100.1375 -> "100.1375", 2.6 -> "2.6",
// 3.0 -> "3"). Round-trips as --z.
std::string format_z(double z);

// Where the first per-plate custom G-code item of <type> sits, for error
// messages. found is false when there is none. A map key that is a plate
// index reads "plate N ('name')" (1-based N); a key with no plate (the
// importer reads keys unchecked, the exporter writes them all) reads
// "custom G-code map key K (no such plate)". remove_hint says how to get
// rid of the items, e.g. "remove the pauses (`plate remove-pause <in.3mf>
// --plate \"P\" --all`)".
struct CustomGCodeHolder {
    bool        found = false;
    std::string where;
    std::string remove_hint;
};
CustomGCodeHolder first_custom_gcode_holder(const ProjectState& state,
                                            Slic3r::CustomGCode::Type type);

// Add PausePrint items to <plate_name>. <layers> are 1-based object layers
// (the pause fires before layer N); <zs> are print_z values in mm. Either or
// both may be given (union). All-or-nothing: everything is validated before
// the map is touched. Check order (plan section 4):
//   1. usage (std::invalid_argument, exit 1): empty plate name; no targets;
//      N < 2; repeated N; non-finite or <= 0 z;
//   2. plate lookup (std::out_of_range, exit 6);
//   1'. grid-dependent usage (std::invalid_argument, exit 1): off-grid z in
//      grid mode; z at the layer-1 top (non-grid: at or below it); two
//      requested items in one window.
//      These need the plate's objects, so they run after the lookup;
//   3. state guards (InvalidStateError, exit 7): effective print_sequence
//      by-object; effective spiral_mode; machine_pause_gcode missing/empty;
//      no printable instance on the plate;
//   4. grid guards, --layer only (InvalidStateError, exit 7, "use --z");
//   5. top layer (InvalidStateError, exit 7);
//   6. conflicts with existing items: PausePrint -> DuplicateNameError
//      (exit 5); any other item type -> InvalidStateError (exit 7).
// A new map entry gets mode SingleExtruder when the project has exactly one
// filament_diameter, else MultiAsSingle; an existing entry keeps its mode.
// Returns the added pauses in ascending z.
std::vector<PausePoint> add_pauses(ProjectState& state,
                                   const std::string& plate_name,
                                   const std::vector<int>& layers,
                                   const std::vector<double>& zs);

// The z-based checks add_pauses runs for one pause at <z> on the plate at
// 0-based <plate_index>: state guards (print_sequence, spiral_mode,
// machine_pause_gcode, printable instance), on-grid in grid mode (layer
// >= 2) or above the first layer top in non-grid mode, and the top layer. No repeat or conflict checks. Every failure,
// off-grid included, throws InvalidStateError (exit 7): the arguments were
// valid when the pause was added; the project state changed since.
// Throws std::out_of_range for a bad plate_index. For project apply's
// post-loop re-check of the pauses it added.
void check_pause_z(const ProjectState& state, int plate_index, double z);

// check_pause_z for an item of <type> (PausePrint or Custom): a Custom item
// skips the machine_pause_gcode check, and messages name the type.
void check_layer_item_z(const ProjectState& state, int plate_index, double z,
                        Slic3r::CustomGCode::Type type);

// How messages name an item of <type>: "pause" or "custom G-code".
const char* layer_item_name(Slic3r::CustomGCode::Type type);

// Remove PausePrint items from <plate_name> (plan section 5). Only PausePrint
// items match; no on-grid / top-layer / sequence / spiral / pause-gcode
// checks. --z matches stored items with |dz| <= 0.0011; --layer N matches
// the grid window of Z(N) (InvalidStateError, exit 7, in non-grid mode).
// Every item in a window is removed. A target matching nothing ->
// std::out_of_range (exit 6). <all> removes every pause (no pauses: success
// no-op) and is exclusive with <layers>/<zs> (std::invalid_argument). The
// plate's map entry is erased when its gcodes become empty. Returns the
// removed pauses in ascending z.
std::vector<PausePoint> remove_pauses(ProjectState& state,
                                      const std::string& plate_name,
                                      const std::vector<int>& layers,
                                      const std::vector<double>& zs,
                                      bool all);

// ---- Custom G-code text (plan 2026-12-16 section 3) ------------------------

// The largest custom G-code text, in bytes after normalization: Bambu
// Studio's custom G-code editor holds 1023 bytes (IMSlider.hpp
// m_custom_gcode[1024]) and truncates longer text when edited.
inline constexpr std::size_t kMaxCustomGCodeBytes = 1023;

// Where a custom G-code item's text comes from. Exactly one of <text> and
// <file> must be set. <unescape> C-unescapes <text> (--gcode: \n newline,
// \r carriage return, \\ backslash, \x -> x); the manifest's 'gcode' is
// taken verbatim. <file> is a UTF-8 path, read verbatim.
struct CustomGCodeSource {
    std::optional<std::string> text;
    std::optional<std::string> file;
    bool                       unescape = false;
};

// The text a custom G-code item stores. Both or neither source ->
// std::invalid_argument; a trailing lone backslash under <unescape> ->
// std::invalid_argument. A file that cannot be opened or read, or is a
// directory -> FileNotFoundError (exit 2); one over 64 KiB or starting with
// a UTF-16 BOM -> std::invalid_argument; a leading UTF-8 BOM is dropped.
// Then CRLF and CR become LF and trailing spaces, tabs and LFs are
// removed. Refused (std::invalid_argument, exit 1), first match wins:
// empty text; invalid UTF-8 (strict), U+FFFE or U+FFFF; a C0 control other
// than tab and LF; more than kMaxCustomGCodeBytes; lines
// the slicer reads as its own markers or commands (GCodeProcessor tags and
// ";V" commands, GCodeEditor markers; up to five named); a G0-G3 move with
// an axis and an F word after G91, which GCodeEditor can drop.
std::string resolve_custom_gcode(const CustomGCodeSource& src);

// <s> with every invalid UTF-8 sequence (maximal subpart) replaced by
// U+FFFD, so nlohmann::json can dump it.
std::string sanitize_utf8(const std::string& s);

// The first line of <s> and how many lines follow it. Lines end at LF, CRLF
// or CR; trailing line breaks do not count.
struct GCodeTextSummary {
    std::string first_line;
    int         more_lines = 0;
};
GCodeTextSummary summarize_gcode_text(const std::string& s);

// ---- Custom G-code items ----------------------------------------------------

struct AddedCustomGCodes {
    std::vector<PausePoint> points;   // ascending z
    std::string             gcode;    // the stored text (resolve_custom_gcode)
};

// Add Custom items, all with the same text, to <plate_name>: add_pauses'
// targets and check order (plan 2026-12-16 section 4), except that
//   - after the usage checks of step 1 the text is resolved
//     (resolve_custom_gcode: exit 1, or exit 2 for a file), before the
//     plate lookup;
//   - the state guards do not check machine_pause_gcode;
//   - an existing Custom item in a target's window -> DuplicateNameError
//     (exit 5); any other type, pauses included -> InvalidStateError
//     (exit 7).
AddedCustomGCodes add_custom_gcodes(ProjectState& state,
                                    const std::string& plate_name,
                                    const std::vector<int>& layers,
                                    const std::vector<double>& zs,
                                    const CustomGCodeSource& src);

// remove_pauses for Custom items: only Custom items match, and a target
// matching none -> std::out_of_range "no custom G-code at ...".
std::vector<PausePoint> remove_custom_gcodes(ProjectState& state,
                                             const std::string& plate_name,
                                             const std::vector<int>& layers,
                                             const std::vector<double>& zs,
                                             bool all);

// One per-plate custom G-code item as list-pauses reports it.
//   type:   "pause" | "custom" | "template" | "color_change" | "tool_change"
//           | "unknown"
//   layer:  1-based layer in grid mode when on the grid, else 0 (null)
//   status: "above_top" > "first_layer" > "off_grid" > "layer_unknown" > "ok"
//           (precedence; non-grid plates give "layer_unknown" for any item
//           that is neither above_top nor first_layer)
//   gcode:  custom items only: the stored text, invalid UTF-8 replaced by
//           U+FFFD (sanitize_utf8); empty for every other type
struct ListedPlateItem {
    std::string type;
    double      z     = 0.0;
    int         layer = 0;
    std::string status;
    std::string gcode;
};

struct ListedPlatePauses {
    std::string                  plate;
    int                          index = 0;         // 1-based
    int                          pause_count = 0;   // PausePrint items
    std::vector<ListedPlateItem> items;             // every item, by z
};

// Per-plate custom G-code items for every plate, or only <only_plate> when
// non-empty (std::out_of_range, exit 6, when it does not exist). Map keys
// with no plate are not listed. Read-only.
std::vector<ListedPlatePauses> list_pauses(const ProjectState& state,
                                           const std::string& only_plate = {});

// PausePrint items under map keys < plate count (inspect's pause_count).
int project_pause_count(const ProjectState& state);

} // namespace bambu_cli
