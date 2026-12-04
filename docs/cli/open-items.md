# bambu-cli — open items and known gaps

Current state, not history. When an item is resolved, remove it here and
record the resolution as a dated entry in `status.md`. Created
2026-12-04 from the root `CLAUDE.md` "Open items" section and the Mac's
auto memory.

## Bambu Studio sign-off (Layer-2 smoke gates)

- The `status.md` smoke-gate checkboxes are still `[ ]` for M1–M10 and
  Phases B/C/D. None of those milestones' 3MFs were signed off in
  Bambu Studio against their own recipe.
- Signed off (from the pre-port 2.7-era lineage): Phase G (manual GUI
  smoke 2026-05-27), M11 (2026-05-30), M12 (2026-06-01).
- **`v02.08.02.61` port (2026-08-24):** `bcli_smoke.3mf` opened and
  SLICED in Bambu Studio 02.08.02.61, the same version the CLI was built
  against. The slice is the load-bearing part: it drives config
  resolution and geometry through the full BS pipeline, not just the 3MF
  parser. It covers the Step 15 final-state check only, not the per-step
  intermediate visuals. The `v02.07.01.62` port never got a sign-off and
  never will, having been superseded.
- **`v02.09.02.62` port (2026-12-03):** signed off the same way, in
  Bambu Studio 02.09.02.62. Its artifacts in
  `C:\Users\ildar\Documents\bambu-cli-signoff\v02.09.02.62\` also hold
  per-step snapshots (`step02_*` … `step07_*.3mf`), so the intermediate
  visuals are now checkable. **Not yet reviewed.**
- **macOS, 2026-05-28** (until 2026-12-04 recorded only in the Mac's
  auto memory): the user opened a CLI-built 3MF in Bambu Studio on macOS
  arm64 (`project init` + `plate add` + 2× `object add` cube/cone +
  `config set` `layer_height` / `wall_loops` / `process_notes`) and
  confirmed everything was correct. An earlier May 2026 Mac check had
  confirmed `layer_height`, `wall_loops` and `top_shell_layers` in
  Process → Quality. The memory note called this a clearing of the
  M1–M10 open item "for these verbs". It is not recorded against any
  milestone checkbox in `status.md`; whether it counts is the user's
  call.
- **`bambu-cli 0.2.0` (2026-12-04)** changed `object add` placement. Its
  `status.md` entry records unit, e2e, guide and abox A/B checks, but no
  Bambu Studio open + slice.

## Deployment

What the Windows `bambu-cli-bin` (the downstream consumer) holds is
tracked only in the root `CLAUDE.md` "Downstream consumer" block and in
`status.md`. It is deliberately not repeated here, so it cannot go
stale here.

## Known gaps

- 2.08 mixed (virtual) filaments, `PlateData::mixed_filaments_info` and
  `ams_list`, are neither read nor written by the CLI. They survive a
  load/store round trip untouched. Teaching the CLI about them is a
  FEATURE, not port scope.
- No per-stage progress output of the CLI's own (the Phase F.1
  deferral). Since 0.2.0, `--verbose` only shows libslic3r's log on
  stderr at info level.
- No `config get`. Read keys with `config list` (`--object <name>` for a
  part's overrides) or straight from `Metadata/project_settings.config`
  in the 3MF.

## Usage notes not (yet) in the agent guide

Candidates for `3mf-from-stl-guide.md`. Moved from the Mac's auto
memory, where they were verified on macOS arm64.

- `description` is not a `print_config_def` key. Free-text notes go in
  `process_notes`, which Bambu Studio shows under Process settings →
  Others → "Notes" (Advanced mode only; the `new_optgroup(L("Notes"))`
  block in `src/slic3r/GUI/Tab.cpp`). That is NOT the Project tab.
- `infill_density` is not a key; the key is `sparse_infill_density`.
- Project-tab metadata is CLI-settable (an older note wrongly said it was
  not):
  - `project info {show,set,clear}`: `--title --description --license
    --copyright --cover --cover-name`. Stored as `<metadata
    name="Title|Description|License|Copyright">` in `3D/3dmodel.model`,
    where the Project tab reads them.
  - `project profile {show,set,clear}`: `--title --description --cover
    --cover-name`.
  - `project aux {list,add,remove,export}` for auxiliary files.
  - The positional argument is `file`; `--output/-o` defaults to in
    place. `set` needs at least one field. `--cover` and `--cover-name`
    are mutually exclusive.
- Checking placement without Bambu Studio: compute each build item's
  world bbox from the saved 3MF (item transform × component transform ×
  `3D/Objects/*.model` vertices). Plates come from
  `Metadata/model_settings.config`. The plate grid has
  `ceil(sqrt(n))` columns, a stride of bed size × 1.2, and rows that go
  −Y. The guide's working copy has a `check_positions()` that does this
  (uncommitted on 2026-12-04).
