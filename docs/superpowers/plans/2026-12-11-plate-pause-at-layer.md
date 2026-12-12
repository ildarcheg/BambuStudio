# Plan: per-plate "pause at layer" for bambu-cli

Date: 2026-12-11. Revision 4, after three independent review rounds against the code.
Status: implemented 2026-12-11 (steps 1-9, `bambu-cli 0.3.0`); GUI sign-off (step 10) and
deploy (step 11) pending. Where the code departs from this plan, docs/cli/reference.md is
authoritative. Departures settled during implementation and review:
- Usage checks that need the plate's grid (off-grid z, z at the first-layer top, two requested
  items in one window) run after the plate lookup.
- Non-grid mode rejects z <= first-layer top + 1e-4. A missing or non-positive `layer_height`
  also blocks grid mode.
- `above_top` also covers z > Z(top) + 1e-4. list-pauses adds a `first_layer` status. Gcodes
  are stable-sorted after an add.
- The re-check also fails when a pause added in grid mode ends in non-grid mode (raft or
  layer-height override set later). `--dry-run` runs the save precheck too.
- Empty manifest `layers` / `z` arrays are shape errors. `plate.remove-pause` stops tracking
  the pauses it removes.

Goal: when composing a .3mf with bambu-cli, let the user add pauses at specific layers of
a plate, so the sliced G-code pauses there exactly as the GUI's "Add Pause" on the layer
slider does. No upstream changes (CLAUDE.md rules); everything goes through
`Model::plates_custom_gcodes` and libslic3r's own load/store.

## 1. Format and slicer facts (verified)

- Pauses are per **plate**: `Model::plates_custom_gcodes`, a
  `std::map<int, CustomGCode::Info>` keyed by 0-based plate index (Model.hpp:1799).
  Stored as `Metadata/custom_gcode_per_layer.xml`. Importer: `plate_id - 1`, no bounds
  check (bbs_3mf.cpp:3888, 3916). Exporter: writes `first + 1` and a `<plate>` block for
  every key, even empty ones (bbs_3mf.cpp:9475-9503). CLI `plate_index` == vector
  position. Nothing in `src/cli` touches the map today; GUI pauses already round-trip.
- Item: `{print_z, PausePrint, extruder, color, extra}`. The CLI writes
  `{z, PausePrint, 1, "", ""}`; emission ignores extruder for pauses.
- The exporter reads `machine_pause_gcode` (for PausePrint) and `template_custom_gcode`
  (for Template) through const `opt_string`, which null-derefs when the **key is
  missing** (empty is fine). Only item types present trigger it. The XML `gcode`
  attribute is informational; slice-time G-code comes from config (GCode.cpp:4436).
- `store_bbs_3mf` is called only from `save_project` (io.cpp:349); `save_project` runs
  outside every try block (io.cpp:37-40) and must report via `IoResult`, never throw.
- Slicer (`ToolOrdering::assign_custom_gcodes`, ToolOrdering.cpp:3791): snaps each item to
  the nearest layer, ties to the upper layer (3866-3871); one item per layer, lowest Z
  wins; ToolChange items never take a layer slot (3844); items above
  `top_print_z + EPSILON` are skipped silently; ByLayer only. The pause is emitted at the
  start of the layer.
- GUI: "Add Pause" = before this layer; stores the layer-top Z; maps back with
  `lower_bound(z - 0.0011)`; one tick per layer; clears all ticks on spiral-vase change
  and in sequential mode. GUI writes mode SingleExtruder or MultiAsSingle, never
  MultiExtruder; mode never affects pauses.
- Overrides: `spiral_mode` and `print_sequence` in `PlateData::config` override the
  project value when present (PartPlate.cpp:321-333, 378-389); `print_sequence`
  ByDefault -> project value. The CLI preserves PlateData::config through save.
- Layers (Slicing.cpp:839-877): layer 1 always exists (no raft); layer k >= 2 top =
  `first + (k-1)*h` and exists iff `first + (k-1.5)*h < H`. `first` =
  `initial_layer_print_height`, or `h` when <= 0. Per-object keys (may be in
  `ModelObject::config`): `layer_height`, `raft_layers`, `precise_z_height`. Print-wide:
  `initial_layer_print_height`, `spiral_mode`, `print_sequence`. Variable profile:
  `ModelObject::layer_height_profile`; ranges: `layer_config_ranges`.
  `multi_nozzle_diameter_mode` rescales the grid (subdivision is 1 when off).

## 2. Pre-existing bugs fixed first (separate commits)

**2a. Save crash.** Any save of a project holding a PausePrint (GUI-authored included)
whose project config lacks `machine_pause_gcode` crashes in `store_bbs_3mf`, bypassing
the JSON envelope. Same for Template / `template_custom_gcode`.
- `save_project`: before `clear_stale_scratch` (io.cpp:315), scan the map; if a needed
  key is missing return `IoResult{7, "invalid_state", "<key> missing; plate <n> has
  <type> items"}`.
- `config_unset` (project_ops.cpp:809), project-level branch only: refuse
  `machine_pause_gcode` while any PausePrint exists, and `template_custom_gcode` while
  any Template exists (InvalidStateError, exit 7). `config_set` project-level: refuse an
  empty `machine_pause_gcode` while any PausePrint exists. Covers CLI and manifest
  (single and batch forms go through these functions).

**2b. remove_plate leaves pauses on the wrong plate.** `remove_plate`
(project_ops.cpp:65) re-compacts plates but not the map. Fix: erase the removed key,
shift higher keys down by one, drop keys >= plate count. `add_plate` erases any orphan
key at the new index. Intentional divergence: GUI `delete_plate` has the same bug.

Logged to `open-items.md`, not fixed here:
- `remove_plate` doesn't erase `wipe_tower_x/y[index]` (the GUI does).
- `remove_plate` breaks later plates' thumbnails in unsliced projects (io.cpp:296-298
  reads `plate_<plate_index+1>.png` after re-index).
- A `--plate-index` option for all plate verbs (unnamed GUI plates).

## 3. Commands

```
bambu-cli plate add-pause    <in.3mf> --plate <name> [--layer N[,N...]] [--z MM[,MM...]] [--output <out>]
bambu-cli plate remove-pause <in.3mf> --plate <name> ([--layer ...] [--z ...] | --all)    [--output <out>]
bambu-cli plate list-pauses  <in.3mf> [--plate <name>]
```

Manifest ops `plate.add-pause` / `plate.remove-pause`: `plate` (string), `layers` (array
of integers, range-checked 2..INT_MAX before `get<int>`), `z` (array of finite numbers),
`all` (bool, remove only). At least one of `layers` / `z` (both allowed, union); `all` is
exclusive with them. Shape/type errors -> `ManifestFieldError` (exit 1).

Semantics:
- `--layer N`: 1-based object layer; the pause fires **before** layer N ("magnet after
  layer 12" => `--layer 13`). N >= 2. With supports or a wipe tower the GUI slider number
  can differ from N (documented).
- **Grid mode** applies when none of the `--layer` guards (section 4) fire. Then
  `Z(N) = first + (N-1)*h`, rounded to 1e-6 when stored.
- `--z MM`: must be finite and > 0. Grid mode: must be within 1e-4 of `Z(N)` for some
  N >= 2, else exit 1 listing the nearest layer tops; stored as canonical `Z(N)`.
  Non-grid mode: stored as given (rounded to 1e-6); docs say it must be a layer top read
  from the sliced preview.
- Empty `--plate ""` -> exit 1 (would silently match the first unnamed plate).

## 4. add-pause validation, in check order

1. **Usage (exit 1, std::invalid_argument):** empty `--plate`; no `--layer`/`--z`;
   N < 2; non-finite or <= 0 z; off-grid z in grid mode; z equal to the layer-1 top;
   two requested items falling in the same conflict window (repeat).
2. **Plate lookup (exit 6, std::out_of_range).**
3. **State guards (exit 7, InvalidStateError):** effective print_sequence is ByObject;
   effective spiral_mode is true; `machine_pause_gcode` missing or empty; plate has no
   printable instance.
4. **Grid guards, `--layer` only (exit 7, message "use --z"):**
   `multi_nozzle_diameter_mode_enabled`; `precise_z_height` on (project or any object on
   the plate); `raft_layers > 0` (project or any object); an object `layer_height`
   override differing from the project by > 1e-6; non-empty `layer_height_profile`;
   a `layer_config_ranges` entry setting `layer_height`.
5. **Top layer (exit 7):** H = max over printable plate instances of
   `max(0, instance_bounding_box(ii, false).max.z())` (model parts only, from z = 0; plate
   instances via the existing `collect_plate_instances`). Grid mode: top =
   max(1, last k >= 2 with `first + (k-1.5)*h < H`); reject N > top. Non-grid mode:
   reject z > H + h_max/2, h_max = largest layer height in play. A pointed top may lose
   its last layer in the real slice (documented).
6. **Conflicts with existing items:** grid mode window `-h/2 - 1e-9 <= z_e - Z < h/2`
   (matches the slicer's tie-to-upper); non-grid window `|z_e - z| <= 0.0011`. Existing
   PausePrint -> exit 5 (DuplicateNameError, clear message). Any other type -> exit 7
   (stricter than the slicer for ToolChange, but matches the GUI's one tick per layer;
   documented).

Write: keep gcodes sorted by Z. New map entry gets mode SingleExtruder if
`filament_diameter.size() == 1`, else MultiAsSingle; existing entries' mode is untouched.
Use `map::find` in list/remove paths, never `operator[]`.

## 5. remove-pause

- Matches **PausePrint items only**; no on-grid, top-layer, sequence, spiral or
  pause-gcode checks (so `off_grid` / `above_top` pauses can be removed).
- `--z`: matches stored items with `|dz| <= 0.0011`. `--layer`: grid mode window; in
  non-grid mode -> exit 7 ("use --z").
- Every item in a window is removed. A requested target matching nothing -> exit 6.
- `--all` on a plate with no pauses: success no-op.
- Erase the plate's map entry when its gcodes become empty.

## 6. Stale pauses and `project apply`

Pauses are absolute Z; later layer-height, raft, sequence, spiral, scale, orient or
remove changes can move or orphan them.
- `list-pauses` shows every item with `type`, `z`, `layer` (grid mode) and `status`, by
  precedence `above_top` > `off_grid` > `layer_unknown` > `ok`. Docs: run it after
  standalone edits.
- `project apply` tracks pauses it adds: `ProjectState::added_pauses`
  (`std::vector<AddedPause{PlateData* plate; double z; int step_index;}>`). ProjectState
  is required because handlers are `void(ProjectState&, const json&)`
  (project_apply_internal.hpp:33).
  - `run_apply` records `added_pauses.size()` before `entry->fn` and stamps `step_index`
    on new entries after it (project_apply.cpp ~443).
  - `remove_plate` erases entries with its pointer **before** `delete pd` (it is the only
    PlateData deleter in src/cli), so no dangling or reused-address compare.
  - `recheck_added_pauses(ProjectState&)`, declared in project_apply_internal.hpp, runs
    after the op loop and before save (also on `--dry-run`). For each entry: drop it if
    its plate is gone; drop it if no PausePrint within 1e-6 of z remains at that plate's
    current index; else run the z-based checks (on-grid in grid mode, top layer,
    sequence, spiral, pause G-code), skipping the repeat and conflict checks. Failures
    throw InvalidStateError (exit 7: the arguments were valid; the state changed), with
    the add step's `step` and `op`. Nothing is written.
  - Pre-existing (GUI) pauses are never re-checked.

## 7. Output

- `run_mutation` (mutation_runner.hpp) gets an overload whose mutator returns
  `MutationOutput{std::string message; nlohmann::json data;}`; `emit_ok` already accepts
  data. add-pause data: `{"plate": name, "pauses": [{"layer": N|null, "z": z}]}`.
- list-pauses data: `{"plate_count": <plates listed>, "plates": [{"plate": name,
  "index": i (1-based), "pause_count": k, "items": [{"type":
  "pause"|"custom"|"template"|"color_change"|"tool_change"|"unknown", "z", "layer",
  "status"}]}]}`.
- `inspect`: add `pause_count` (PausePrint items under keys < plate count).

## 8. Implementation steps

1. Bug 2a (save precheck, unset/empty-set refusals) with tests.
2. Bug 2b (re-key, orphan drop) with a failing test first; open-items entries.
3. `project_ops`: grid/top-layer helpers and add/remove/list pause functions, placed after
   `collect_plate_instances` (project_ops.cpp:1143) and declared in project_ops.hpp.
4. `run_mutation` overload; subcommands in commands/plate.cpp.
5. Manifest handlers, `added_pauses` tracking, `recheck_added_pauses`.
6. `inspect` pause_count.
7. Tests, registered in tests/cli/CMakeLists.txt. Inject items straight into
   `state.model.plates_custom_gcodes` and save via `save_project`; no new binary fixture.
   - unit: Z mapping (first <= 0, 1e-6 rounding), each validation row in check order,
     top-layer rule (k = 1, k >= 2, non-grid tolerance), both conflict windows incl. the
     tie boundary, override resolution, mode of new entries, re-key and orphan drop,
     empty-entry erase, NaN/inf rejection, `recheck_added_pauses` (removed plate,
     removed pause, address reuse via remove then add plate).
   - roundtrip: add/save/reload; injected custom/template/color items survive.
   - save precheck (in-process): inject PausePrint, erase `machine_pause_gcode`, call
     `save_project` -> IoResult 7 and no `.tmp.3mf` left; same for Template.
   - e2e: exit codes and `--json` shapes for all three verbs; unset/empty-set refusal
     (single and batch).
   - manifest: shapes, union of layers and z, post-loop re-check: two objects of
     different heights, a pause between their tops, then `object.remove` of the tall one
     -> exit 7, nothing written; `config.set print_sequence "by object"` after add-pause
     -> exit 7; same under `--dry-run`.
8. Docs: reference.md, 3mf-from-stl-guide.md, manual-test.md, status.md entry,
   open-items.md (orca-cli parity pending, plus the logged items).
9. Bump to bambu-cli 0.3.0 (src/cli/main.cpp:86); build `bambu-cli` and `cli_tests` in
   build_v20902; run the suite.
10. GUI sign-off: open a CLI-made file, slice, confirm the pause at the intended layer and
    the pause G-code; save from the GUI and diff its XML against the CLI's.
11. Deploy to bambu-cli-bin after sign-off; keep 0.2.0 for rollback.

## 9. Design decisions

- Arithmetic layer mapping with guards rather than running libslic3r's layer generator;
  `--z` is the escape hatch.
- Flat verbs (`plate add-pause`) keep CLI verbs and manifest ops one-to-one.
- No `object add --pause-at-layer`: pauses are plate-level.
- Cut as over-engineering in review: a DuplicatePauseError subclass, Undef-mode
  normalisation, a binary GUI fixture for tests, a `project info` change.
