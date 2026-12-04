# Making Bambu Studio .3mf projects from STL files

How this project turns STL parts into ready-to-print Bambu Studio project
files (`.3mf`):

* named plates;
* parts placed on the bed;
* filament slots;
* print settings;
* project title, description and pictures.

The method is the one the abox ammo-box project has shipped for over a
thousand kits. Copy its builder and adapt it; don't re-derive it.

* Module: `source_boxgen_v2/foundation/threemf_builder.py` (about 290 lines,
  plain python3, no Blender). Tests: `tests/test_threemf_builder.py`.
* abox is at `~/Documents/abox` on both machines:
  `/Users/ildarcheg/Documents/abox` on the Mac,
  `C:\Users\ildar\Documents\abox` on Windows.
* The module imports `bambu_cli_path()` from `foundation/paths.py`. Copy that
  function too, with the two default-path constants it returns
  (`_BAMBU_CLI_MACOS_LINUX`, `_BAMBU_CLI_WINDOWS`).
* The module has abox's settings built in:
  `PROJECT_OVERRIDES = {"wall_generator": "arachne"}`. That was abox's owner's
  decision. Replace it with this project's owner's choice, or with nothing.

## The tool: bambu-cli

* **What it is.** A custom command-line tool built from a fork of Bambu
  Studio 02.09.02.62. It loads and saves through Bambu's own 3MF code, so the
  output is a real Bambu Studio project: plates, filament slots and
  per-object settings survive.
* **Where it is.** `~/Documents/bambu-cli-bin/bambu-cli` on the Mac,
  `bambu-cli.exe` in the same folder on Windows. The copied
  `bambu_cli_path()` lets a `BAMBU_CLI` environment variable override the
  path; that is the builder's convention, not a CLI option.
  `bambu-cli --version` prints `bambu-cli 0.2.0`. If it prints `0.1.0`,
  the binary predates the 2026-12-04 fixes this guide assumes: parts are
  placed wrongly, `--json` output can be broken by a log line, and non-ASCII
  arguments fail on Windows. Ask the owner to update it.
* **Discovering it.** Every subcommand has `--help`. The groups are
  `project`, `plate`, `object`, `config` and `inspect`.
* **Machine-readable output.** Put `--json` before the group:
  `bambu-cli --json inspect out.3mf`. After the group it is a usage error.
  * Success prints one JSON object on stdout with `"status": "ok"` and a
    `data` object.
  * Failure prints one on stderr with `"status": "error"` and a `code`. For
    `apply` it also has the failing `step` number and `op`.
* **Don't hand-build projects.** Don't hand-write 3MF XML or zips, and don't
  build Bambu projects with trimesh or lib3mf. Those produce a plain 3MF with
  no plates, slots or settings. Use them only to read STLs for checks.
* **Logging.** stdout carries only the command's own output, so
  `json.loads(stdout)` works. Bambu's internal log is off by default.
  `--verbose` (before the group, like `--json`) prints it to stderr, as lines
  starting `bambu-cli: [`. Some of those lines say `[error]` on a successful
  run (for example `plate.arrange` reports a missing `filament_info.json`):
  judge success by the exit code only.

## Templates: settings live in a file the owner makes

Every `.3mf` starts as a clone of a template made by hand in Bambu Studio.
The template carries the printer, nozzle, process and filament slots, so code
never re-creates those settings.

To make a template (the owner does this once per printer):

1. Create a new project in Bambu Studio.
2. Pick the printer and nozzle (for example Bambu Lab A1, 0.4 nozzle) and the
   process (for example 0.20mm Standard).
3. Set up the filament slots you'll use.
4. Add a cube primitive and rename it exactly `Cube_To_Be_Deleted`.
5. Leave the plate name blank. The manifest renames it with `"from": ""`.
6. Save it as `templates/<printer>_template.3mf` (a few tens of KB; abox's is
   26 KB) and commit it.

Rules:

* One template per printer model. The bed size and profiles differ.
* Don't hard-code the bed size. Read it from the template: `printable_area`
  (the bed corners) and `printable_height`. For reference, the A1, P1S and
  X1C beds are 256 × 256 mm; the A1 mini bed is 180 × 180 mm.
* An agent never creates or edits a template. If one is missing or wrong,
  ask the owner.
* Read a template's settings with the CLI. This works on both machines and
  needs no unzip:

  ```
  bambu-cli config list <template>.3mf
  ```

  It prints every `key=value`, one per line. Per-slot lists of numbers are
  joined with `,` (`cool_plate_temp=35,35,35,35`). Lists of strings are
  joined with `;`, and an item with a space is in double quotes:
  `filament_colour=#00AE42;#FFFF00;…`,
  `filament_settings_id="Bambu PLA Basic @BBL A1";"…"`. `printable_area` is
  the bed's corner points: `0x0,256x0,256x256,0x256`. The useful keys:
  * `printer_settings_id`
  * `print_settings_id`
  * `filament_settings_id`
  * `filament_colour`
  * `nozzle_diameter`
  * `printable_area`
  * `printable_height`

  The abox template reads:
  * printer `Bambu Lab A1 0.4 nozzle`, process `0.20mm Standard @BBL A1`;
  * four slots of `Bambu PLA Basic @BBL A1` (green, yellow, red, blue);
  * 15% infill, a 256 × 256 bed, and `wall_generator=classic`.

## Composing: one `project apply` call with a JSON manifest

Build the whole project in a single load and save. Write a manifest, then
run:

```
bambu-cli project apply <template>.3mf --manifest <manifest.json> --output <out>.3mf
```

* Always pass `--output`. Without it, `apply` edits the input in place and
  destroys the template.
* `apply` is all-or-nothing. If any step fails, nothing is written and the
  template is untouched.
* The manifest is strict. Unknown ops, unknown or misspelled fields, and
  setting values that aren't strings are all rejected.
* Run `--dry-run` first when you use an operation for the first time. It
  applies everything in memory and reports the same errors, without saving.

Example manifest (tested 2026-12-04; every part ends up on the bed and on
its own plate):

```
{"version": 1, "operations": [
  {"op": "object.remove", "name": "Cube_To_Be_Deleted"},
  {"op": "plate.rename", "from": "", "to": "Frame left"},
  {"op": "object.add", "plate": "Frame left", "stl": "/abs/path/frame_left.stl", "name": "frame_left", "filament": 1},
  {"op": "config.set", "object": "frame_left", "values": {"wall_loops": "3"}},
  {"op": "plate.add", "name": "Corners"},
  {"op": "object.add", "plate": "Corners", "stl": "/abs/path/corner.stl", "name": "corner_a"},
  {"op": "object.add", "plate": "Corners", "stl": "/abs/path/corner.stl", "name": "corner_b",
   "rotate": {"x": 180}, "translate": {"x": 128, "y": 128}},

  {"op": "object.auto-orient", "name": "frame_left"},
  {"op": "plate.center", "plate": "Frame left"},
  {"op": "object.auto-orient", "name": "corner_a"},
  {"op": "plate.drop-to-bed", "plate": "Corners"},
  {"op": "plate.arrange", "plate": "Corners"},

  {"op": "config.set", "values": {"wall_generator": "arachne"}}
]}
```

The ops:
* `plate.`: `add`, `remove`, `rename`, `center`, `drop-to-bed`, `arrange`,
  `auto-orient`.
* `object.`: `add`, `remove`, `set-filament`, `auto-orient`,
  `split-to-parts`, `merge-parts`.
* `config.`: `set`, `unset`.

`object.add` takes `plate`, `stl`, `name`, `filament`, `count`, `translate`,
`rotate` and `scale`.

### Order matters

1. Geometry first:
   * Remove the placeholder.
   * Rename the template's blank plate to your first plate.
   * For each later plate: `plate.add`, its `object.add`s, then any
     per-object `config.set`.
2. Placement after every plate exists. Plates sit on a grid with
   `ceil(sqrt(plate count))` columns, so a plate's position depends on the
   final total.
   * A part's position is computed from the plate count at the moment it is
     placed. Placing parts before all plates exist puts them off their
     plates.
   * In a 5-plate test, plate 3's part was centred before plates 4 and 5
     were added, and it ended up off its plate.
   * Every plate therefore needs its own placement op after the last
     `plate.add`, even when its parts look fine.
3. Project-level `config.set` last.

### Placement

Where `object.add` puts a part. The STL's own origin doesn't matter: a part
modelled at a corner, or far above z=0, is placed the same way as a centred
one.

* **No `rotate`, `translate` or `scale`:** the part keeps the orientation it
  has in the STL, rests on the bed (lowest point at z=0) and is centred on
  its plate.
* **Any of `rotate`, `translate` or `scale`** puts `add` in manual mode:
  * `translate` is where the centre of the part's bounding box goes, in mm
    from the plate's corner. `z` is the height of that centre.
  * `rotate` (degrees, any of `x`, `y`, `z`) and `scale` turn and size the
    part about that centre.
  * A missing `z` is 0, which sinks the part halfway into the bed: follow
    with `plate.drop-to-bed`.
  * Without `translate` the centre goes to the plate's corner and `add`
    fails with `placement_failure` (exit 9). Use the bed centre:
    `{x: 128, y: 128}` on a 256 mm bed, `{x: 90, y: 90}` on the A1 mini.
  * `add` checks that the part is on the bed, using its scaled footprint
    before rotation, centred on `translate`. At the bed centre this passes
    for any part whose unrotated footprint fits the bed.

Then, for each plate, after the last `plate.add` (see "Order matters"):

1. **Orientation**, one of:
   * The STL's own: nothing to do.
   * `object.auto-orient`. It picks the orientation and rests the part on
     the bed.
     * It may flip a part; in abox it turned one 180° about X.
     * It does **not** centre the part.
   * Manual: `rotate` and `translate` on the part's `object.add` (in the
     geometry step), then `plate.drop-to-bed` for its plate here. Don't
     auto-orient the part afterwards; that would re-pick the orientation.
2. **Put it on its plate**:
   * One part on the plate: `plate.center` (moves it in XY only).
   * Several parts: `plate.arrange`, like the GUI's Arrange button. Never use
     `plate.center` here: it centres each part separately, so they all end
     up stacked in one spot.
   * `plate.arrange` may rotate parts about Z and keeps their height. If the
     parts don't fit, it fails with `placement_failure`.
   * abox ships one part per plate. Multi-part plates with `plate.arrange`
     built cleanly in a 2026-12-04 test, but nobody has looked at one in
     Bambu Studio yet. Check it there before relying on it.

Other placement notes:

* **Copies.** `"count": N` adds N copies with the same name, all in one spot.
  Follow it with `plate.arrange`. Any op that names them then acts on all
  the copies.
* **Paths.** Make STL paths absolute, with forward slashes
  (`Path(p).as_posix()`).
  * A relative path is resolved against the manifest's folder, which is a
    temp folder here.
  * Forward slashes also avoid JSON backslash escaping, and the same manifest
    then works on the Mac and on Windows.
* **The manifest file.** Write it to a temp file and delete it afterwards. If
  `apply` fails, print the manifest in the error message.

## Settings

* Values are always JSON strings: `"3"`, `"20%"`, `"arachne"`. A number is
  rejected (exit 1).
* Key names are Bambu Studio's own; `bambu-cli config list <template>.3mf`
  lists them. An unknown key or an invalid value fails with `bad_config`
  (exit 4), and the error names the key.
* **Project-wide:** `config.set` with no `object`.
  * Use it for process (print) settings only, such as `wall_generator` or
    `sparse_infill_density`.
  * The CLI only marks process-tab keys as user changes. Filament and printer
    keys set this way are untested in Bambu Studio; put those in the
    template instead.
  * abox sets `wall_generator=arachne` for every kit. That was abox's
    owner's decision.
* **Per part:** `config.set` with `"object": "<name>"`. It overrides the
  project value for that part only, for example `wall_loops` or
  `sparse_infill_density`. It applies to every object with that name.
* **Filament slot:** `"filament": N` on `object.add`, 1-based.
  * The slot must exist in the template; out of range is exit 1.
  * Without `filament`, the part uses slot 1.
* Don't invent print settings. The owner decides them; record each decision
  in this project's notes.

## Project metadata (separate calls, after `apply`)

* **Project info:**
  `bambu-cli project info set <out>.3mf --title "…" --description "…" --license "…" --copyright "…" --cover <image>`
* **Profile:**
  `bambu-cli project profile set <out>.3mf --title "…" --description "…" --cover <image>`
* **Covers** must be PNG or JPEG. `--cover` also stores the image in Model
  Pictures (or Profile Pictures) under its own file name.
* **Extra gallery pictures:**
  `bambu-cli project aux add <out>.3mf --folder model-pictures --file <image> --name <filename> --force`
  * The `--folder` values are `model-pictures`, `profile-pictures`,
    `bill-of-materials`, `assembly-guide` and `others`. `aux list` shows them
    with underscores.
  * Give gallery pictures names that differ from the cover's file name. With
    `--force`, a gallery picture that has the cover's name replaces the
    cover.
  * Re-adding an identical file is always fine. Without `--force`, a
    different file under an existing name fails (exit 5).
* **The description** renders as HTML in Bambu Studio's Project tab, after
  sanitising. Use `<p>`, `<ul><li>`, `<b>`, `<h3>` and similar.
  * Write a literal ampersand as `&amp;`.
  * `project info show` returns exactly the string you passed, so tests can
    assert it without opening the program.
* **Non-ASCII text** works everywhere: in command-line arguments (title,
  description, license, copyright), in file and folder paths, and in
  manifest names. Pass it as ordinary Unicode strings; the CLI stores UTF-8.
* **Missing images.** The CLI fails on a missing or non-PNG/JPEG image
  (exit 4). Check that each image exists before passing it. If it doesn't,
  warn, skip it and carry on. That is abox's policy: metadata never blocks a
  build.

## Verify every build

1. Before composing, check each STL:
   * it exists;
   * it is in mm (a part a few hundredths of a mm across was exported in
     metres);
   * it is manifold, meaning every edge is shared by exactly two triangles;
   * it fits the printer's bed, height included (`printable_area` and
     `printable_height` from the template).
2. After composing:
   * `bambu-cli --json inspect <out>.3mf` gives `data.plate_count`,
     `data.object_count` and `data.filament_count`. Assert the plate and
     object counts equal what you built. Without `--json` it prints
     `plates: N  objects: M  filaments: F`.
   * `bambu-cli --json object list <out>.3mf` gives `data.objects`, each with
     `name`, `plate` and `extruder` (the slot). Check names, plates and
     slots.
   * `bambu-cli config list <out>.3mf --object <name>` shows that part's
     overrides (plus `extruder`). Without `--object` it shows all the
     project settings.
     * `--changed-only` lists the keys that differ from Bambu's built-in
       defaults: about 270 on a fresh template, not just the keys you set.
       A key you set to its built-in default drops out of that list:
       `wall_generator=arachne` is one, since Arachne is the default.
     * To check your own keys, look them up by name in the full list.
   * No CLI command reports where parts sit. The Bambu Studio check below is
     what catches a part that is off the bed or off its plate.
3. The first build from a new template, or any new kind of layout, gets
   opened in Bambu Studio and sliced before anyone calls it done. Check:
   * every part sits on the bed, inside its plate, not sunk or floating;
   * plate names, filament colours, settings and the Project tab are right.

   If you can't open the program yourself, ask the owner to.

## Errors

Exit codes:

| Code | Name | Typical cause |
|---|---|---|
| 0 | `ok` | |
| 1 | `usage_error` | bad manifest, unknown op or field, non-string value, filament slot out of range |
| 2 | `file_not_found` | template, manifest or STL missing |
| 3 | `parse_failure` | manifest is not valid JSON; 3MF unreadable |
| 4 | `bad_config` | unknown setting key, invalid value, bad or missing cover image |
| 5 | `duplicate_name` | plate name already used; aux picture name clash |
| 6 | `unknown_reference` | plate or object name not found |
| 7 | `invalid_state` | e.g. removing a plate that still has parts |
| 8 | `invariant_violation` | the save would have produced a broken file; nothing written |
| 9 | `placement_failure` | manual `object.add` off the bed; `plate.arrange` can't fit the parts |

On failure, raise with the exit code, the command, stdout, stderr and the
manifest, as abox's `_run` does.

## Rules

* **Never overwrite a template.** Always pass `--output`, and keep output
  files in an output folder, not next to the templates.
* **Names:** give each part one stable, unique name. Use it as both the
  object name and the plate name (or a plate name derived from it).
  * Rebuilds then produce the same structure every time.
  * The CLI does not reject a duplicate object name. Two parts with one name
    are silently treated as a group by every later op.
* **Time out each call.** abox allows 600 s per call. A real `apply` or
  `inspect` takes a few seconds, so a hang means something is wrong.
* **Parallel runs:** builds of different output files can run at the same
  time; each run stages its files in its own temp folder. Never run two
  calls against the same file.
* **Rebuilds:** a rebuild is a fresh `apply` from the template, never a patch
  on top of an old output.
