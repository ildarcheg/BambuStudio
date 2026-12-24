# bambu-cli — architecture notes

Moved out of the root `CLAUDE.md` on 2026-12-04. Most of this can be read
from the code; it is kept for the rationale and the pointers. The full
Round-0 audit (every file, every feature, every integration point) is
`notes/2026-05-22-bambu-cli-audit.md`; it predates M11 and M12.

## Shape

- `bambu_cli_core` is a static lib holding all logic. Both the
  `bambu-cli` exe and the `cli_tests` Catch2 binary link it, so they
  cannot drift.
- All mutations go through libslic3r's own `load_bbs_3mf` /
  `store_bbs_3mf` / `Model` / `DynamicPrintConfig` / `PlateData` /
  `print_config_def`. No upstream monkey-patching, no `#ifdef`s; the
  only hooks are `add_subdirectory(cli)` in `src/CMakeLists.txt` and
  `tests/CMakeLists.txt` (the rest of the carried delta is build
  portability, see `porting.md`).
- **Save path:** a `.bak`-swap atomic pattern, ported from OrcaSlicer
  M11: the shared `bak_swap` helper in `src/cli/io.cpp`, used by
  `save_project` (step 5) and `atomic_copy`. After the write a
  three-check invariant guard (`invariant_guard.cpp`) verifies rels
  target resolution, per-plate thumbnails and the vector-config round
  trip. Before any scratch file is touched, `check_custom_gcode_keys`
  (step 0, since 2026-12-11) refuses a project whose pause / template
  items lack `machine_pause_gcode` / `template_custom_gcode`, which
  `store_bbs_3mf` would dereference as null. It is public (`io.hpp`) so
  `project apply --dry-run` runs it too.
- **Link surface** is narrowed on purpose:
  `src/cli/stubs_for_libslic3r.cpp` no-ops the `Slic3r::Http` and
  `BBL_Encrypt` symbols that libslic3r's `LogSink.cpp` pulls in. Do not
  remove the stubs (see "Sibling-fork divergences" in `CLAUDE.md`).
- **Layout ops** (`plate center` / `drop-to-bed` / `arrange` /
  `auto-orient` and `object auto-orient`, M11) reuse libslic3r's own
  `arrangement::arrange` + `update_arrange_params` +
  `update_selected_items_inflation` + `get_shrink_bedpts`
  (`src/libslic3r/Arrange.hpp`) and `orientation::orient`
  (`src/libslic3r/Orient.hpp`). No new `libslic3r_gui` link surface.
  Drop-to-bed uses the hull, not the mesh:
  `notes/2026-05-29-drop-to-bed-hull-vs-mesh.md`.
- **`project apply`** (M12) dispatches a JSON manifest of mutations
  against the same `project_ops` functions in a single load/save cycle,
  via a `HandlerRegistry` of `HandlerEntry{ fn, overrides }` (one entry
  per op). Since 2026-12-11 `plate.add-pause` records what it adds in
  `ProjectState::added_pauses`, and `recheck_added_pauses` re-checks
  those pauses after the op loop, before save.
- **Data-returning mutations:** `commands/mutation_runner.hpp` has two
  `run_mutation` overloads. A mutator returning `std::string` gives the
  message only; one returning `MutationOutput{message, data}` (the pause
  verbs) also fills the JSON `data`.
- **Exit codes** (`exit_codes.hpp`, 0–9) come from
  `exception_dispatch::dispatch`. Schema-shape errors throw
  `ManifestFieldError` (a `std::invalid_argument` subclass), which
  `dispatch` short-circuits to exit 1 *before* the per-op override
  lookup. Since 2026-07-15, split-to-parts / merge-parts mesh-state
  errors throw a typed `InvalidStateError` → exit 7 via the built-in
  ladder, and those verbs' `invalid_argument → 7` override maps are
  gone. Merge's bad `--filament` is exit 1 like every other verb.
  auto-orient's `runtime_error → 7` override is the only one left.
  Record: `notes/2026-07-15-port-isolation-audit.md`.
- **Plate pictures** (`plate_pictures.hpp`, 0.5.0) sit in their
  `PlateData`, so they follow the plate. `load_project` reads each
  `plate_N.png` and records what the plate shows (`PlateView`: volume ids,
  poses, colours) in `ProjectState::picture_views`. `save_project` compares
  that with the plate as it is now; a plate that looks different is stored
  through a copy that names no pictures, with the gray placeholder. So no
  operation has to remember to drop pictures, and one that changes nothing
  keeps them. The plate picture travels as decoded RGBA through
  `store_bbs_3mf`'s own thumbnail path, which also makes `plate_N_small.png`
  (`docs/superpowers/specs/2026-07-15-thumbnail-passthrough-refactor.md`);
  the other pictures are copied from the files the loader extracted.
  The colours of `pick_N.png` are the objects' `identify_id`s, so
  `save_project` stores with `SaveStrategy::UseLoadedId`, which keeps them.

- **Closing a project.** `~ProjectState` removes the model's temp folder
  itself. Left to `~Model`, libslic3r's backup thread would do it while the
  process exits, and `_BBS_Backup_Manager`'s destructor (`bbs_3mf.cpp`) then
  sometimes destroyed the mutex that thread was using: exit code `0xC0000409`
  after a good save. Don't let a `Slic3r::Model` that has a backup path be
  destroyed any other way.
- **Text objects** (0.6.0). `text_font` finds and checks the font,
  `text_layout` turns text and settings into the Text tool's own mesh and
  `TextInfo`, and `add_text_object` in `project_ops` places it. The mesh is
  never centred or mirrored: its origin is the anchor, and turn and mirror are
  in the instance. A mirrored instance is scaled by `TEXT_MIRROR_SCALE`
  (1.00001) along the mirrored axis, because Bambu Studio finds the axis of an
  exact mirror by rounding noise and then damages the text
  (`docs/superpowers/specs/2026-12-23-add-text-object-design.md`).
- **Layer height taper** (0.7.0). `layer_taper` works out the layers
  (`plan_taper`, no project needed), checks them on an object with libslic3r's
  own functions (`make_taper`) and says when stored heights stopped fitting
  (`layer_heights_conflict`). A tilted object has two heights: the slicer's
  (`bounding_box().max.z()`, the turned box) and the real top (`get_max_z()`).
  The last stored pair must be at the first, or the slicer drops the whole list;
  everything the user sees uses the second. `run_mutation` and `run_apply`
  compare each object's facts before and after
  (`docs/superpowers/specs/2026-12-24-layer-height-taper-design.md`).

## File layout

- `src/cli/`: entry `main.cpp`; `io`, `project_ops`, `project_tab_ops`,
  `text_font`, `text_layout`, `plate_pictures`, `invariant_guard`, `json_output`,
  `custom_gcode_text.cpp` (0.4.0: the
  `add-gcode` text rules, declared in `project_ops.hpp`),
  `exception_dispatch` (M12: the exception → exit-code table with the
  `ManifestFieldError` short circuit), `apply_helpers` (M12:
  `require_only`, `parse_filament`,
  `parse_transform`, `ConfigBatchError`); `exit_codes.hpp`,
  `exceptions.hpp`, `project_state.hpp`; `stubs_for_libslic3r.cpp`,
  `nanosvg_impl.cpp`; `commands/` (one TU per top-level verb;
  `project_apply.cpp` + `project_apply_internal.hpp` host the
  `HandlerRegistry`); `extern/CLI11/CLI11.hpp` (vendored).
- `tests/cli/`: `unit/`, `e2e/`, `roundtrip/`; fixtures in
  `tests/cli/fixtures/` (including `test_reference.3mf`,
  `reference.3mf`, `stls/`, and `text/`, saved by Bambu Studio's Text tool) and `tests/cli/fixtures/local/` (including
  `temp_project_for_bambu_studio.3mf`, `stls/`).
- `docs/cli/`: see the table in the root `CLAUDE.md`.
- `docs/superpowers/specs/` and `plans/`: design docs and plans,
  including the 4,835-line mega-plan `plans/2026-05-19-bambu-cli.md`.
  The two plan files the audit mentions
  (`2026-05-20-cli-audit-followups.md`,
  `2026-05-21-cli-sibling-parity.md`) are not in the tree; their work
  landed via the Phase A–F and convergence commits.

## Design references

- `notes/2026-05-22-cross-project-convergence-log.md`: what each Round-1
  and Round-2 convergence item did and why, including the
  stubs-removal investigation.
- `notes/2026-05-21-bbs-profile-storage.md`: why Bambu's profile storage
  differs from Orca's.
- `notes/2026-05-26-aux-folder-canonical-layout.md`: the canonical aux
  folder names.
- `docs/superpowers/specs/2026-05-31-project-apply-batch-design.md`
  (M12 spec, 1001 lines) and
  `docs/superpowers/plans/2026-05-31-project-apply-batch.md` (M12
  27-task TDD plan, 2699 lines).
- Port spec and plan: see `porting.md`.
