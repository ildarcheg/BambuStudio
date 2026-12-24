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
- **`bambu-cli 0.3.0` plate pauses (2026-12-11): partly signed off.**
  `manual-test.md` Step 25 checks A (slider tick at the intended layer on
  each plate) and D (`plate remove` keeps each plate's pause) passed in
  Bambu Studio on 2026-12-11. Still open: check B (`; PAUSE_PRINTING` /
  `M400 U1` right after layer 13's `; CHANGE_LAYER` in exported G-code)
  and check C (a GUI "Save As" whose
  `Metadata/custom_gcode_per_layer.xml` matches the CLI's). Plan
  `docs/superpowers/plans/2026-12-11-plate-pause-at-layer.md`, steps 10
  and 11.
- **`bambu-cli 0.4.0` plate custom G-code (2026-12-16): not signed off.**
  `manual-test.md` Step 26 (slider ticks with their text, the text after
  the layer change in exported G-code, the sliced plate counting the
  recipe's `M400 U1` as a pause, GUI Save As XML) has not been run, nor
  the printer test of the guide's bed-drop recipe: whether the firmware
  moves anything on its own during an `M400 U1` pause is unverified. Plan
  `docs/superpowers/plans/2026-12-16-plate-custom-gcode-at-layer.md`,
  steps 9 and 10.

- **`bambu-cli 0.5.0` plate pictures and Designer: signed off 2026-12-18.**
  Both checks of `manual-test.md` Step 27 passed in Bambu Studio on the Mac,
  with files built on Windows. Built and tested on macOS with 0.5.1 on
  2026-12-21: 651 cases / 8138 assertions, the same as Windows.

- **`bambu-cli 0.5.1` `--designer-id` (2026-12-18): MakerWorld not tested.**
  Nothing documents whether an upload checks the id against the uploading
  account. To settle it, upload a project with a preset id as a private
  model, download it again, and compare `DesignerUserId` in
  `3D/3dmodel.model`. It needs the owner's account.

## Deployment

What the Windows `bambu-cli-bin` (the downstream consumer) holds is
tracked only in the root `CLAUDE.md` "Downstream consumer" block and in
`status.md`. It is deliberately not repeated here, so it cannot go
stale here.

## `object add-text` (0.6.0): what is still to check

- **Options waiting for a file from Bambu Studio.** Our letters are proven
  equal to the program's only for one centred, regular line without gaps
  (`tests/cli/fixtures/text/mirrored_45.3mf`). Two lines, left / right
  alignment, both gaps, bold and italic follow the program's source but
  are not compared with it yet. The user makes `text-one-line.3mf`,
  `text-two-lines.3mf` and `text-styled.3mf` (two lines, left aligned, text gap
  0.5, line gap 1, bold, italic); blank the `DesignerUserId`, put
  them into that folder, and the `[text_layout]` test checks them without a
  code change. 0.6.0 is installed since 2026-12-24 (the user's
  decision, for the exit fix); don't use those options for real orders before
  that. Save
  `text-styled.3mf` in the session that made the text, without opening the text
  again: a reopened text gets a few font units more between its letters, which
  can exceed the test's 0.02 mm. (The review recomputed 162 layouts of 1 to 3
  lines with every alignment and gaps from the font files: at most 0.000004 mm
  off. Bold was only read.)
- **`--valign top` / `bottom` can't be compared with such a file.** Bambu
  Studio 2.9.2's Text panel has no vertical alignment: its buttons are
  commented out in `GLGizmoText.cpp`. The project stores the setting and the
  layout code still reads it. Every setting the panel shows for a text on its
  own has an option, except the Boldness and Skew sliders under "Advanced
  settings" (`--bold` and `--italic` set the values of the **B** and **I**
  buttons).
- **Manual test step 28**, save and reopen. The user reported the checks OK on
  2026-12-24, but the test files on disk are unchanged, so that part is only
  known from the spike file (retyped and saved on 2026-12-23).
- `--font` by name on macOS needs a CoreText lookup; `--font-file` works there.
- Not built or run on the Mac yet. A font whose name table has no
  Windows-platform names is refused as "not usable"; try some of macOS's own
  fonts with `--font-file`.

## Known gaps

- **A failed command leaves its temp folder behind**
  (`<temp>/bamboo_model/<day>/<time>#<pid>#<id>`, about 100 KB for a small
  project). Commands that succeed remove theirs since 2026-12-24. A failure
  ends in `std::exit` inside the command, which skips `~ProjectState`.
- **Old temp folders.** Before 2026-12-24 every command left one or two.
  Nothing clears them, and Bambu Studio keeps its own crash-recovery folders in
  the same place, so close it before deleting `bamboo_model`.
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
- `plate remove` does not erase the removed plate's entry in the
  per-plate `wipe_tower_x` / `wipe_tower_y` vectors, so later plates
  inherit the wrong wipe-tower position. The GUI's
  `PartPlateList::delete_plate` does erase `values[index]`
  (`src/slic3r/GUI/PartPlate.cpp`). Logged 2026-12-11 (pause-at-layer
  plan, section 2), not fixed.
- The CLI can't draw plate pictures. Reusing Bambu Studio's renderer was
  rejected on 2026-12-18: `GLCanvas3D::render_thumbnail_framebuffer` needs
  most of the GUI library and an OpenGL context. A small software renderer
  (the plate, no-light, top and pick views from the meshes) would be a
  FEATURE of its own. Until then: `plate set-thumbnail`, or Bambu Studio's
  `--export-3mf` (the guide's "Plate pictures").
- A project that 0.4.0 or earlier saved may hold a wrong or upside-down
  plate picture, or a picking map with outdated object ids, behind a valid
  metadata entry. Nothing in the file shows that, so 0.5.0 keeps it until
  the plate changes. Rebuild the project, or use `plate set-thumbnail` (it
  replaces the plate picture only).
- Plate verbs address plates only by name (`--plate <name>`). A
  GUI-authored project can have unnamed plates, which no plate verb can
  then target (an empty name would silently match the first unnamed
  one). Wanted: a `--plate-index N` (1-based) alternative on every plate
  verb and manifest op. Logged 2026-12-11.
- orca-cli parity for plate pauses and per-layer custom G-code
  (`add-gcode` / `remove-gcode`, the `list-pauses` `gcode` field) is
  pending. As far as is known, `orca-cli` has no `add-pause` /
  `remove-pause` / `list-pauses` and no matching manifest ops, and
  nobody has checked whether OrcaSlicer's `plates_custom_gcodes` and
  `custom_gcode_per_layer.xml` handling allows the same design. Re-clone
  the sibling before comparing (see `CLAUDE.md`). Logged 2026-12-11,
  extended 2026-12-16.

## Intentional divergences from the GUI

- `plate remove` re-keys `Model::plates_custom_gcodes` (pauses, color
  changes, custom G-code per layer): the removed plate's entry is
  erased, higher keys shift down by one, and keys no plate owns are
  dropped; `plate add` erases an orphan entry at the new plate's index.
  The GUI's `delete_plate` has the same bug the CLI fixed (it leaves the
  map keyed by the old indices, so a later plate's pauses land on the
  wrong plate). Since 2026-12-11.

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
