# Making Bambu Studio .3mf projects from STL files

How any project turns STL parts into ready-to-print Bambu Studio project
files (`.3mf`) with `bambu-cli`:

* named plates;
* parts placed on the bed;
* filament slots;
* print settings, project-wide and per part;
* project title, description and pictures.

The last section is a tested Python module (standard library only) that does
all of this. Copy it into your project as `bambu3mf.py` and call it; the
sections before it explain what it does and why.

## The tool: bambu-cli

* **What it is.** A command-line tool built from a fork of Bambu Studio
  02.09.02.62. It loads and saves through Bambu's own 3MF code, so the
  output is a real Bambu Studio project: plates, filament slots and
  per-object settings survive.
* **Where it is.** `~/Documents/bambu-cli-bin/bambu-cli` on the Mac,
  `~/Documents/bambu-cli-bin/bambu-cli.exe` on Windows. The module below
  uses that path unless a `BAMBU_CLI` environment variable names another;
  that is the module's convention, not a CLI option.
* **Version.** `bambu-cli --version` must print `bambu-cli 0.2.0` or later.
  `0.1.0` predates fixes this guide relies on: parts are placed wrongly,
  `--json` output can be broken by a log line, and non-ASCII arguments fail
  on Windows. Pauses (see [Pauses](#pauses-magnets-nuts-inserts)) need
  `0.3.0`; correct plate pictures (see [Plate pictures](#plate-pictures))
  and `--designer` need `0.5.0`; `--designer-id` needs `0.5.1`; names that
  stay editable (see [Editable names](#editable-names)) need `0.6.0`. Ask the
  owner to update it.
* **Discovering it.** Every subcommand has `--help`. The groups are
  `project`, `plate`, `object`, `config` and `inspect`. Every command,
  option, output shape, exit code and manifest field is listed in
  [reference.md](reference.md), next to this guide.
* **Machine-readable output.** Put `--json` before the group:
  `bambu-cli --json inspect out.3mf`. After the group it is a usage error.
  * Success prints one JSON object on stdout with `"status": "ok"` and a
    `data` object.
  * Failure prints one on stderr with `"status": "error"` and a `code`. For
    `apply` it also has the failing `step` number and `op`.
* **Logging.** stdout carries only the command's own output, so
  `json.loads(stdout)` works. Bambu's internal log is off by default.
  `--verbose` (before the group, like `--json`) prints it to stderr, as lines
  starting `bambu-cli: [`. Some of those lines say `[error]` on a successful
  run (for example `plate.arrange` reports a missing `filament_info.json`):
  judge success by the exit code only.
* **Don't hand-build projects.** Don't hand-write 3MF XML or zips, and don't
  build Bambu projects with trimesh or lib3mf. Those produce a plain 3MF with
  no plates, slots or settings. Use such libraries only to read STLs for
  checks.

## Templates: settings live in a file the owner makes

Every `.3mf` starts as a clone of a template made by hand in Bambu Studio.
The template carries the printer, nozzle, process and filament slots, so code
never re-creates those settings. The CLI cannot make a project without one.

To make a template (the owner does this once per printer):

1. Create a new project in Bambu Studio.
2. Pick the printer and nozzle (for example Bambu Lab A1, 0.4 nozzle) and the
   process (for example 0.20mm Standard).
3. Set up the filament slots you'll use.
4. Add any small placeholder object, for example a cube. The build removes
   every object the template holds, so its name doesn't matter.
5. Keep exactly one plate. Its name doesn't matter either; the build renames
   it.
6. Save it in the project, for example as `templates/<printer>_template.3mf`
   (a few tens of KB), and commit it.

Rules:

* One template per printer model. The bed size and profiles differ.
* Don't hard-code the bed size. Read it from the template: `printable_area`
  (the bed corners) and `printable_height`. For reference, the A1, P1S and
  X1C beds are 256 × 256 mm; the A1 mini bed is 180 × 180 mm.
* An agent never creates or edits a template. If one is missing or wrong,
  ask the owner.
* Read a template's settings with the CLI:

  ```
  bambu-cli config list <template>.3mf
  ```

  It prints every `key=value`, one per line. Per-slot lists of numbers are
  joined with `,` (`cool_plate_temp=35,35,35,35`). Lists of strings are
  joined with `;`, and an item with a space is in double quotes:
  `filament_colour=#00AE42;#FFFF00;…`,
  `filament_settings_id="Bambu PLA Basic @BBL A1";"…"`. `printable_area` is
  the bed's corner points: `0x0,256x0,256x256,0x256`. The useful keys:
  * `printer_settings_id`, `print_settings_id`, `filament_settings_id`
  * `filament_colour`, `nozzle_diameter`
  * `printable_area`, `printable_height`
* `bambu-cli object list <template>.3mf` and `bambu-cli plate list
  <template>.3mf` show the placeholder and the plate.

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
* `--dry-run` applies everything in memory and reports the same errors,
  without writing anything. Use it when you try an operation for the first
  time.

Example manifest, for a template whose placeholder is `Cube_To_Be_Deleted`
on a blank-named plate (tested 2026-12-04; every part ends up on the bed and
on its own plate):

```
{"version": 1, "operations": [
  {"op": "object.remove", "name": "Cube_To_Be_Deleted"},
  {"op": "plate.rename", "from": "", "to": "Frame"},
  {"op": "plate.add", "name": "Corners"},
  {"op": "object.add", "plate": "Frame", "stl": "/abs/path/frame.stl", "name": "frame", "filament": 1},
  {"op": "config.set", "object": "frame", "values": {"wall_loops": "3"}},
  {"op": "object.add", "plate": "Corners", "stl": "/abs/path/corner.stl", "name": "corner_a"},
  {"op": "object.add", "plate": "Corners", "stl": "/abs/path/corner.stl", "name": "corner_b",
   "rotate": {"x": 180}, "translate": {"x": 128, "y": 128}},

  {"op": "object.auto-orient", "name": "frame"},
  {"op": "plate.center", "plate": "Frame"},
  {"op": "object.auto-orient", "name": "corner_a"},
  {"op": "plate.drop-to-bed", "plate": "Corners"},
  {"op": "plate.arrange", "plate": "Corners"},

  {"op": "config.set", "values": {"wall_generator": "arachne"}}
]}
```

The ops:
* `plate.`: `add`, `remove`, `rename`, `center`, `drop-to-bed`, `arrange`,
  `auto-orient`, `add-pause`, `remove-pause`, `add-gcode`, `remove-gcode`.
* `object.`: `add`, `remove`, `set-filament`, `auto-orient`,
  `split-to-parts`, `merge-parts`.
* `config.`: `set`, `unset`.

`object.add` takes `plate`, `stl`, `name`, `filament`, `count`, `translate`,
`rotate` and `scale`.

### Order matters

Plates sit on a grid with `ceil(sqrt(plate count))` columns, so a plate's
position depends on the final number of plates. A part's position is
computed from the plate count at the moment it is placed.

1. **Geometry:**
   * Remove the template's placeholder object(s).
   * Rename the template's plate to your first plate.
   * Add every other plate (`plate.add`) before the first `object.add`.
   * Add the parts, each followed by its per-part `config.set`, if any.
2. **Placement**, once every plate exists: one placement op per plate (see
   below), even when its parts already look right.
3. **Project-wide `config.set`** last.

If plates are added between parts instead, earlier parts end up off their
plates unless step 2 runs. In a 5-plate test, plates 3 and 4's parts landed
on other plates' cells.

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
    fails with `placement_failure` (exit 9). Use the bed centre, from
    `printable_area`: `{x: 128, y: 128}` on a 256 mm bed.
  * `add` checks that the part is on the bed, using its scaled footprint
    before rotation, centred on `translate`. At the bed centre this passes
    for any part whose unrotated footprint fits the bed.

Then, for each plate, in the placement step:

1. **Orientation**, one of:
   * The STL's own: nothing to do.
   * `object.auto-orient`. It picks the orientation and rests the part on
     the bed. It may flip a part upside down. It does **not** centre it.
   * Manual: `rotate` and `translate` on the part's `object.add`, then
     `plate.drop-to-bed` for its plate. Don't auto-orient that part; it
     would re-pick the orientation.
2. **Put it on its plate**:
   * One part on the plate: `plate.center` (moves it in XY only).
   * Several parts: `plate.arrange`, like the GUI's Arrange button. Never use
     `plate.center` here: it centres each part separately, so they all end
     up stacked in one spot.
   * `plate.arrange` may rotate parts about Z and keeps their height. If the
     parts don't fit, it fails with `placement_failure`.
   * Multi-part plates built cleanly in tests, but none has been looked at
     in Bambu Studio yet. Check the first one there.

Other placement notes:

* **Copies.** `"count": N` adds N copies with the same name, all in one spot.
  Follow it with `plate.arrange`. Any op that names them then acts on all
  the copies.
* **Paths.** Make STL paths absolute, with forward slashes
  (`Path(p).resolve().as_posix()`).
  * A relative path is resolved against the manifest's folder, not the
    current directory.
  * Forward slashes also avoid JSON backslash escaping, so the same manifest
    works on the Mac and on Windows.
* **The manifest file.** Write it to a temp file (UTF-8) and delete it
  afterwards. If `apply` fails, include the manifest in the error message.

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
* **Per part:** `config.set` with `"object": "<name>"`. It overrides the
  project value for that part only, for example `wall_loops` or
  `sparse_infill_density`. It applies to every object with that name.
  * **Per-nozzle settings** (the speeds and accelerations,
    `enable_overhang_speed`, `small_perimeter_threshold` and a few more) keep
    one value per nozzle type in the template's `print_extruder_variant`, in
    that order: 1 on an A1, 6 on an X2D, 7 on an H2D. On a part, give one
    value per nozzle type, for example `"70,70,70,70,70,70"` on an X2D. A
    single value changes only the first nozzle type; the others keep the
    process preset's value.
  * Build each printer's project from its own template. When the printer is
    switched in Bambu Studio, a part keeps its value only on nozzle types
    with the same name: an A1 part's `outer_wall_speed` reaches only "Direct
    Drive Standard" on an X2D.
* **Filament slot:** `"filament": N` on `object.add`, 1-based.
  * The slot must exist in the template; out of range is exit 1.
  * Without `filament`, the part uses slot 1.
* Don't invent print settings. The owner decides them; record each decision
  in the project's notes.

## Editable names

`object add-text` (manifest op `object.add-text`) puts a text on a plate that
the buyer can click and retype in Bambu Studio. An STL of the letters prints
too, but nobody can edit it.

The recipe for a name standing free in the open middle of a part:

1. **Measure.** Ask for the size that fits the opening. Nothing is written:

   ```
   bambu-cli --json object add-text project.3mf --plate Envelope --text "John &\nMary" \
       --font "Segoe Script" --fit 60x30 --thickness 0.8 --rotate 45 --mirror --dry-run
   ```

   `data.size` is the font size and `data.bbox` where the letters would be. A
   box that fits inside an oval is smaller than the oval.
2. **Add it** in the same `apply` as the part, after every op that moves
   things, then lock the plate:

   ```
   {"op": "plate.center", "plate": "Envelope"},
   {"op": "object.add-text", "plate": "Envelope", "name": "Name", "text": "John &\nMary",
    "font": "Segoe Script", "size": 11.65, "thickness": 0.8, "rotate": 45, "mirror": true},
   {"op": "config.set", "object": "Name", "values": {"wall_loops": "2", "brim_type": "no_brim"}},
   {"op": "plate.lock", "plate": "Envelope"}
   ```

* **The place** (`at`) is the text's anchor, which stays put when the text is
  edited. Without `at` it is the middle of the plate.
* **Mirror** a text whose first layer is the side people see.
* `plate.center` and `plate.arrange` pull the name out of the part. Lock the
  plate last; they then refuse it (exit 7), and Bambu Studio's Arrange skips it.
* **Tell the buyer** which font it is and that editing needs Bambu Studio 2.9
  or later. Without the font, Bambu Studio draws another one and gives no
  warning. Prefer a font that both Windows and macOS have.
* Prefer the regular style: Bambu Studio can lose `bold` at the first edit.

## Thinner layers towards the top

A curved or sloped top looks smoother with thin layers, but a whole part in thin
layers takes much longer. A slope keeps the normal layer height up to a height
you choose and makes each layer above it slightly thinner:

```
bambu-cli object add project.3mf --plate Main --stl tower.stl --taper-from 20
```

On a 30 mm part with 0.2 mm layers that is 100 normal layers, then 72 that go
down to the printer's minimum (0.08 mm on an A1) at the top. `--taper-to`,
`--taper-step` and `--taper-min` shape it; see the reference,
[object set-taper](reference.md#object-set-taper).

* **Set it last.** Bambu Studio silently ignores the slope if the part's height,
  the first layer height or the printer changes afterwards. The CLI gives a
  note, and `apply` fails.
* **Parts placed with `translate`** need three steps, because the part isn't on
  the bed until it is dropped:

  ```
  {"op": "object.add", "plate": "Main", "stl": "tower.stl", "name": "tower", "translate": {"x": 80, "y": 128}},
  {"op": "plate.drop-to-bed", "plate": "Main"},
  {"op": "object.set-taper", "name": "tower", "taper": {"from": 20}}
  ```

  Without `translate`, put `"taper": {"from": 20}` into `object.add` and use
  `plate.arrange` to spread the parts.
* **Pauses** come after the slope, by `z` and not by layer number.
* **Several filaments on a plate** mean a prime tower. All parts then need the
  same layers wherever they are printed at the same height: start the slope
  above the shorter parts, or give parts of the same height the same slope.

## Pauses (magnets, nuts, inserts)

A pause stops the printer between two layers so someone can drop a magnet
or a nut into a pocket, as "Add Pause" on Bambu Studio's layer slider does.
Pauses belong to a plate.

* **Pick the layer after the pocket.** `--layer N` pauses **before** layer
  N. The pocket is complete once the layer whose top is level with the
  pocket's ceiling (where the material closing it starts) is printed. If
  that is layer 12, pause before layer 13:

  ```
  bambu-cli plate add-pause <out>.3mf --plate Lid --layer 13
  ```

  In a manifest: `{"op": "plate.add-pause", "plate": "Lid", "layers": [13]}`.
  Several at once: `--layer 13,40` or `"layers": [13, 40]`.
* **Layer numbers from heights.** Layer N's top is
  `initial_layer_print_height + (N - 1) × layer_height`. With 0.2 mm
  layers (first layer 0.2 mm too), a pocket whose ceiling is 2.6 mm above
  the bed is complete after layer 13, so pass `--layer 14`.
  Read both keys from the template rather than assuming 0.2.
* **Where it goes in the manifest.** After the plate's parts, their
  per-part settings and the project-wide `config.set`. Pauses are fixed
  heights, so anything that changes heights afterwards can move them.
  `apply` re-checks the pauses it added after the last step, and fails
  (exit 7, naming the add step) if a later step made one useless.
* **When `--layer` is refused** (exit 7, "use --z"): a part with its own
  layer height, a variable layer height, a raft or precise Z height make
  the layer arithmetic unreliable. Slice in Bambu Studio, read the height
  of the layer's top in the preview, and pass that with `--z` (`"z":
  [2.6]` in a manifest).
* **Check them.** `bambu-cli --json plate list-pauses <out>.3mf` lists each
  plate's pauses with `layer`, `z` and `status`. Expect `"status": "ok"`,
  or `"layer_unknown"` for a pause added with `--z` on a plate where
  `--layer` was refused (normal there: the CLI can't number such layers).
  Run it again after any later edit to the file (settings, scaling,
  orientation, removing parts); those don't re-check pauses. `inspect`
  reports the total as `data.pause_count`.
* **`status` describes height only.** It says whether the pause still sits
  on a layer top below the top of the plate (`above_top`, `first_layer`
  and `off_grid` are the problems; `layer_unknown` only means the CLI
  can't number the layer). A plate switched to
  by-object printing or spiral vase mode, or a project whose
  `machine_pause_gcode` is empty, still lists `ok`, yet the pause will not
  work. After such edits also check `print_sequence`, `spiral_mode` and
  `machine_pause_gcode` in `bambu-cli config list <out>.3mf`.
* **The slider can show other numbers.** Supports, a raft or a wipe tower
  can make Bambu Studio's layer slider count differently from N. The
  pause is at the height, and that is what matters.
* **Other limits.** Plates printed by object or in spiral vase mode can't
  take pauses (exit 7). An unnamed plate can't be targeted: rename it
  first. Remove a pause with `plate remove-pause --layer N` (or `--z`, or
  `--all`).

## Custom G-code at a layer (lower the bed during a pause)

`plate add-gcode` puts your own G-code at the start of a layer, as "Add
custom G-code" on Bambu Studio's layer slider does. It takes the same
`--layer` / `--z` targets as `add-pause`, with the same rules, and the text
from `--gcode` or `--gcode-file` (`"gcode"` / `"gcode_file"` in a manifest).
The reference lists the text rules; the main ones: at most 1023 bytes, no
lines starting with the slicer's own markers (`; CHANGE_LAYER`, ...), and no
`F` on a relative move (see below). Save a G-code file as UTF-8, not
UTF-16.

**Recipe: drop the bed 100 mm during a pause, raise it on Resume.** Save
this as `bed-drop.gcode`:

```
; bed-drop.gcode: lower the bed 100 mm, pause, raise it back
G91
G1 F600
G1 Z100
G90
M83
M400 U1
G91
G1 Z-100
G90
M83
```

```
bambu-cli plate add-gcode <out>.3mf --plate Lid --layer 50 --gcode-file bed-drop.gcode
```

In a manifest: `{"op": "plate.add-gcode", "plate": "Lid", "layers": [50],
"gcode_file": "bed-drop.gcode"}` (a relative path is resolved against the
manifest's folder). The block runs before layer 50 prints, so the pause
comes after layer 49.

* **Why relative moves (`G91`).** Placeholders such as `{layer_z}` aren't
  expanded in the text, and the nozzle is at the previous layer's height
  (plus any z-hop), not at layer 50's. A +100 / -100 pair returns to
  exactly where it was. `G90` then `M83` restores Bambu's absolute XYZ and
  relative extrusion, as Bambu's own A1 mini end G-code does after its
  `G91`.
* **Why `G1 F600` on its own line.** Bambu Studio's G-code post-processor
  reads every move as absolute. It drops a move whose feedrate is already
  set when, read that way, the move goes nowhere: `G1 Z100 F600` would
  vanish whenever the nozzle sits at Z 100 with F600 set, and `G1 Z-100`
  would then drive the print into the nozzle. A move without `F` is never
  touched, so the CLI refuses `F` on a move after `G91` (exit 1). The
  post-processor may drop the `G1 F600` line itself when F600 is already
  in force, which changes nothing.
* **Headroom.** The block runs at about the item's z. `list-pauses` shows
  that z, and `bambu-cli config list <out>.3mf` shows `printable_height`
  (250 on most Bambu printers, 256 on the A1, 180 on the A1 mini). Keep
  z + drop + a few mm under it. Past the end of travel the firmware clamps
  the move or faults; after a clamp, `G1 Z-100` comes back lower than it
  left and drives the print into the nozzle. The text can't guard itself
  (Bambu's end G-code wraps the same drop in `{if (max_layer_z + 100.0) <
  250}`, which needs placeholders), so for a tall print use a smaller drop,
  the same number in both lines.
* **Don't move Z from the printer's screen during the pause.** The return
  move is relative, so any manual Z jog shifts every later layer.
* **A1 and A1 mini.** Z+ raises the gantry instead of lowering the bed,
  which gives the same clearance.
* **Inserted parts** must stay below the print's top surface: the return
  move goes back to the same height.
* **One item per layer.** The pause is inside the text, so don't also
  `add-pause` that layer (exit 7 either way round).
* **How it shows up.** Bambu Studio's preview marks the layer as custom
  G-code. The printer, and the sliced file's plate info, count the
  `M400 U1` as a pause.
* **Check it.** `bambu-cli plate list-pauses <out>.3mf` shows the item as
  `custom` with its first line; `--json` gives the whole text in `gcode`.
  Remove it with `plate remove-gcode --layer 50` (or `--z`, or `--all`),
  which never touches pauses.
* **Untested on hardware.** The bed drop and the return after Resume haven't
  been run on a printer yet. Try a small print first.

## Project metadata (separate calls, after `apply`)

* **Project info:**
  `bambu-cli project info set <out>.3mf --title "…" --description "…" --license "…" --copyright "…" --designer "…" --cover <image>`
  (`--designer` needs `0.5.0`)
  * Add `--designer-id <digits>` (`0.5.1`) to store the designer's Bambu
    account id. `--designer` without it empties the id.
  * **Always set a title and a description.** Bambu Studio's Project tab
    hides all of this, the designer included, when either is missing.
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
* **Non-ASCII text** works everywhere: in command-line arguments, in file
  and folder paths, and in manifest names. Pass ordinary Unicode strings;
  the CLI reads and writes UTF-8. From Python, read its output with
  `encoding="utf-8"` (on Windows the default would be the ANSI code page).
* **Missing images.** The CLI fails on a missing or non-PNG/JPEG image
  (exit 4). Check that each image exists first. If it doesn't, warn, skip
  it and carry on: metadata should never block a build.

## Plate pictures

`bambu-cli` doesn't draw plate pictures. A plate whose parts you add or
change has a plain gray one until Bambu Studio draws it. The project prints
the same either way. There are three ways to get real pictures:

* **Open and save the project in Bambu Studio.**
* **Let Bambu Studio's command line draw them**, without a window:

  ```
  bambu-studio --datadir <empty folder> --outputdir <folder> --export-3mf <out name>.3mf <in>.3mf
  ```

  * The program is `C:/Program Files/Bambu Studio/bambu-studio.exe` on
    Windows. The result is `<folder>/<out name>.3mf`; the input isn't
    changed.
  * `--datadir` keeps it away from the owner's own Bambu Studio settings.
  * It draws only the pictures a plate doesn't have. It never refreshes one
    that is already there.
  * It writes the version of the installed Bambu Studio into the project, and
    adds settings the template lacks, with their default values. Checked with
    02.09.02.65 on 2026-12-18: no existing setting changed, the pauses,
    custom G-code and project information stayed, and both files sliced to
    identical G-code.
* **Supply your own:** `bambu-cli plate set-thumbnail <out>.3mf --plate <name>
  --file <png>`, or a `plate.set-thumbnail` step in the manifest, after the
  plate's last object step. Use a 512x512 PNG.
  * Bambu Studio's command then leaves that plate's picture alone.
  * Its window doesn't: every save there replaces your picture with Bambu
    Studio's own drawing, and Preview's plate list never shows yours. Use
    your own picture for programs that read the 3MF file.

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
   * **Where parts sit.** No CLI command reports it. `check_positions()` in
     the module below reads the saved file and reports any part that is not
     resting on z=0, lies outside its plate, or (alone on its plate) is not
     centred. Expect an empty list.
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
| 4 | `bad_config` | unknown setting key, invalid value, bad or missing cover image, a font not installed or lacking a character |
| 5 | `duplicate_name` | plate name already used; aux picture name clash; a pause (or custom G-code) already on that layer |
| 6 | `unknown_reference` | plate or object name not found |
| 7 | `invalid_state` | e.g. removing a plate that still has parts; a pause or custom G-code the plate can't take, or another item already on that layer |
| 8 | `invariant_violation` | the save would have produced a broken file; nothing written |
| 9 | `placement_failure` | manual `object.add` or a text off the bed; `plate.arrange` can't fit the parts |

On failure, raise with the exit code, the command, stdout, stderr and the
manifest.

## Rules

* **Never overwrite a template.** Always pass `--output`, and keep output
  files in an output folder, not next to the templates.
* **Names:** give each part one stable, unique name, and each plate a
  unique name (the part's name, or one derived from it, works well).
  * Rebuilds then produce the same structure every time.
  * The CLI does not reject a duplicate object name. Two parts with one name
    are silently treated as a group by every later op.
* **Time out each call.** Allow 600 s. A real `apply` or `inspect` takes a
  few seconds, so a hang means something is wrong.
* **Parallel runs:** builds of different output files can run at the same
  time; each run stages its files in its own temp folder. Never run two
  calls against the same file.
* **Rebuilds:** a rebuild is a fresh `apply` from the template, never a patch
  on top of an old output.

## Reference module: `bambu3mf.py`

Tested 2026-12-04 with `bambu-cli 0.2.0` on macOS. The test covered:

* auto-placed, manually rotated, auto-oriented and two-part plates;
* per-part and project settings;
* non-ASCII names and paths;
* metadata;
* every error path.

Use:

```python
from bambu3mf import build, set_metadata, check_positions

plates = [
    {"name": "Base", "parts": [{"stl": "stl/base.stl", "name": "base",
                                "config": {"wall_loops": "3"}}]},
    {"name": "Lid", "parts": [{"stl": "stl/lid.stl", "name": "lid",
                               "rotate": {"x": 180}, "filament": 2}]},
    {"name": "Clips", "parts": [{"stl": "stl/clip.stl", "name": "clip_a"},
                                {"stl": "stl/clip.stl", "name": "clip_b"}]},
]
out = build("templates/a1_template.3mf", "out/box.3mf", plates)
set_metadata(out, title="Box", description="<p>Three plates.</p>",
             cover="images/cover.png")
problems = check_positions(out)
assert not problems, problems
```

What `build()` does:

* It removes every object in the template, renames its plate and adds the
  other plates before any part.
* Each plate then gets its placement op: `plate.center` for one part,
  `plate.arrange` for several. Rotated parts also get `plate.drop-to-bed`,
  and parts marked `"auto_orient": True` get `object.auto-orient` first.
* `project_config` is set last.
* It verifies the plate and object counts and every part's plate.
* `dry_run=True` checks the manifest without writing anything.

```python
"""Build Bambu Studio .3mf projects from STL files with bambu-cli.

Standard library only. build() composes the whole project in one
`project apply`; check_positions() reads the saved file back and reports
any part that is off the bed or off its plate.
"""
from __future__ import annotations

import json
import math
import os
import re
import subprocess
import tempfile
import xml.etree.ElementTree as ET
import zipfile
from pathlib import Path

CLI = Path(os.environ.get("BAMBU_CLI") or Path.home() / "Documents" / "bambu-cli-bin"
           / ("bambu-cli.exe" if os.name == "nt" else "bambu-cli"))
TIMEOUT = 600  # seconds per call; a real call takes a few seconds


class BambuCliError(RuntimeError):
    pass


def run(*args) -> str:
    """Run bambu-cli and return stdout. Raise BambuCliError on failure."""
    cmd = [str(CLI)] + [str(a) for a in args]
    try:
        p = subprocess.run(cmd, capture_output=True, encoding="utf-8", timeout=TIMEOUT)
    except subprocess.TimeoutExpired:
        raise BambuCliError(f"timed out after {TIMEOUT}s: {cmd}") from None
    if p.returncode != 0:
        raise BambuCliError(f"exit {p.returncode}: {cmd}\n"
                            f"--- stdout ---\n{p.stdout}--- stderr ---\n{p.stderr}")
    return p.stdout


def run_json(*args) -> dict:
    """Run with --json (it goes before the group) and return the `data` object."""
    return json.loads(run("--json", *args))["data"]


def read_config(path) -> dict:
    """Every key=value setting of a .3mf, as strings."""
    out = {}
    for line in run("config", "list", path).splitlines():
        key, sep, value = line.partition("=")
        if sep:
            out[key] = value
    return out


def bed(path) -> tuple:
    """(x0, y0, x1, y1) of the printable area, from `printable_area`."""
    pts = [tuple(map(float, p.split("x")))
           for p in read_config(path)["printable_area"].split(",")]
    xs, ys = [p[0] for p in pts], [p[1] for p in pts]
    return min(xs), min(ys), max(xs), max(ys)


def build(template, out, plates, project_config=None, dry_run=False) -> Path:
    """Compose `out` from `template`. One plate per entry in `plates`:

    {"name": "Lid", "parts": [{"stl": "lid.stl", "name": "lid",
                               "filament": 2,                 # optional, 1-based
                               "rotate": {"x": 180},          # optional, degrees
                               "auto_orient": True,           # optional
                               "config": {"wall_loops": "3"}  # optional
                               }]}
    """
    template, out = Path(template), Path(out)
    if out.resolve() == template.resolve():
        raise ValueError("out must not be the template")
    plate_names = [p["name"] for p in plates]
    parts = [q for p in plates for q in p["parts"]]
    part_names = [q["name"] for q in parts]
    if not plates or any(not p["parts"] for p in plates):
        raise ValueError("every plate needs at least one part")
    if len(set(plate_names)) != len(plate_names) or len(set(part_names)) != len(part_names):
        raise ValueError(f"names must be unique: {plate_names} {part_names}")
    for q in parts:
        if not Path(q["stl"]).is_file():
            raise FileNotFoundError(q["stl"])
    first = run_json("plate", "list", template)["plates"]
    if len(first) != 1:
        raise BambuCliError(f"template must have exactly one plate, has {first}")
    x0, y0, x1, y1 = bed(template)
    centre = {"x": (x0 + x1) / 2, "y": (y0 + y1) / 2}

    # 1. Geometry: clear the template, create every plate, then add the parts.
    placeholders = dict.fromkeys(o["name"] for o in run_json("object", "list", template)["objects"])
    ops = [{"op": "object.remove", "name": n} for n in placeholders]
    if first[0] != plates[0]["name"]:
        ops.append({"op": "plate.rename", "from": first[0], "to": plates[0]["name"]})
    ops += [{"op": "plate.add", "name": p["name"]} for p in plates[1:]]
    for p in plates:
        for q in p["parts"]:
            op = {"op": "object.add", "plate": p["name"], "name": q["name"],
                  "stl": Path(q["stl"]).resolve().as_posix()}
            if q.get("filament"):
                op["filament"] = int(q["filament"])
            if q.get("rotate"):
                op["rotate"] = q["rotate"]
                op["translate"] = centre   # manual mode needs an on-bed position
            ops.append(op)
            if q.get("config"):
                ops.append({"op": "config.set", "object": q["name"],
                            "values": {k: str(v) for k, v in q["config"].items()}})
    # 2. Placement, once every plate exists.
    for p in plates:
        for q in p["parts"]:
            if q.get("auto_orient") and not q.get("rotate"):
                ops.append({"op": "object.auto-orient", "name": q["name"]})
        if any(q.get("rotate") for q in p["parts"]):
            ops.append({"op": "plate.drop-to-bed", "plate": p["name"]})
        ops.append({"op": "plate.arrange" if len(p["parts"]) > 1 else "plate.center",
                    "plate": p["name"]})
    # 3. Project-wide settings last.
    if project_config:
        ops.append({"op": "config.set",
                    "values": {k: str(v) for k, v in project_config.items()}})

    manifest = json.dumps({"version": 1, "operations": ops}, ensure_ascii=False, indent=1)
    fd, manifest_path = tempfile.mkstemp(suffix=".manifest.json")
    try:
        with os.fdopen(fd, "w", encoding="utf-8") as fh:
            fh.write(manifest)
        args = ["project", "apply", template, "--manifest", manifest_path, "--output", out]
        try:
            run(*args, *(["--dry-run"] if dry_run else []))
        except BambuCliError as exc:
            raise BambuCliError(f"{exc}\n--- manifest ---\n{manifest}") from None
    finally:
        os.unlink(manifest_path)
    if dry_run:
        return out

    counts = run_json("inspect", out)
    got = {(o["name"], o["plate"]) for o in run_json("object", "list", out)["objects"]}
    want = {(q["name"], p["name"]) for p in plates for q in p["parts"]}
    if counts["plate_count"] != len(plates) or got != want:
        raise BambuCliError(f"verification failed for {out}: {counts} {sorted(got)}")
    return out


def set_metadata(out, title="", description="", license="", copyright="",
                 cover=None, gallery=(), designer="", designer_id="") -> None:
    """Project tab info. Missing images are skipped with a warning.

    Bambu Studio shows none of it without both a title and a description.
    `designer` needs bambu-cli 0.5.0, `designer_id` (digits, with `designer`)
    0.5.1."""
    args = []
    for flag, value in (("--title", title), ("--description", description),
                        ("--license", license), ("--copyright", copyright),
                        ("--designer", designer), ("--designer-id", designer_id)):
        if value:
            args += [flag, value]
    if cover and Path(cover).is_file():
        args += ["--cover", cover]
    elif cover:
        print(f"warning: cover image missing, skipped: {cover}")
    if args:
        run("project", "info", "set", out, *args)
    for pic in gallery:   # names must differ from the cover's file name
        if Path(pic).is_file():
            run("project", "aux", "add", out, "--folder", "model-pictures",
                "--file", pic, "--name", Path(pic).name, "--force")
        else:
            print(f"warning: gallery image missing, skipped: {pic}")


def _matrix(text):
    """3MF transform "m00 m01 m02 m10 ... m32" -> 12 floats (identity if absent)."""
    return [float(v) for v in text.split()] if text else [1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0]


def _compose(a, b):
    """Transform that applies b, then a."""
    out = []
    for r in range(3):
        out += [b[r * 3] * a[0] + b[r * 3 + 1] * a[3] + b[r * 3 + 2] * a[6],
                b[r * 3] * a[1] + b[r * 3 + 1] * a[4] + b[r * 3 + 2] * a[7],
                b[r * 3] * a[2] + b[r * 3 + 1] * a[5] + b[r * 3 + 2] * a[8]]
    t = b[9:12]
    out += [t[0] * a[0] + t[1] * a[3] + t[2] * a[6] + a[9],
            t[0] * a[1] + t[1] * a[4] + t[2] * a[7] + a[10],
            t[0] * a[2] + t[1] * a[5] + t[2] * a[8] + a[11]]
    return out


def check_positions(path, tol=0.01) -> list:
    """Return problems (empty list = every part rests on z=0 inside its plate).

    Plates sit on a grid: ceil(sqrt(plates)) columns, 1.2 x bed size apart,
    rows going -Y. A single part on a plate must also be centred on it.
    """
    local = lambda tag: tag.rsplit("}", 1)[-1]
    zf = zipfile.ZipFile(path)
    root = ET.fromstring(zf.read("3D/3dmodel.model"))
    comps, items = {}, []
    for el in root.iter():
        if local(el.tag) == "object":
            comps[el.get("id")] = [
                (next((v for k, v in c.attrib.items() if local(k) == "path"), "/3D/3dmodel.model"),
                 c.get("objectid"), _matrix(c.get("transform")))
                for c in el.iter() if local(c.tag) == "component"]
        elif local(el.tag) == "item":
            items.append((el.get("objectid"), _matrix(el.get("transform"))))
    meshes = {}
    for part in {p for lst in comps.values() for p, _, _ in lst}:
        data = zf.read(part.lstrip("/")).decode("utf-8")
        for m in re.finditer(r'<object\s[^>]*?\bid="(\d+)"[^>]*>(.*?)</object>', data, re.S):
            meshes[(part, m.group(1))] = [tuple(map(float, v)) for v in re.findall(
                r'<vertex\s+x="([^"]+)"\s+y="([^"]+)"\s+z="([^"]+)"', m.group(2))]
    settings = ET.fromstring(zf.read("Metadata/model_settings.config"))
    names = {o.get("id"): next(m.get("value") for m in o.findall("metadata")
                                if m.get("key") == "name") for o in settings.findall("object")}
    plate_of, plate_parts = {}, {}
    plates = settings.findall("plate")
    for pl in plates:
        pid = int(next(m.get("value") for m in pl.findall("metadata") if m.get("key") == "plater_id"))
        for mi in pl.findall("model_instance"):
            d = {m.get("key"): m.get("value") for m in mi.findall("metadata")}
            plate_of[(d["object_id"], int(d["instance_id"]))] = pid
            plate_parts[pid] = plate_parts.get(pid, 0) + 1
    pts = [tuple(map(float, p.split("x")))
           for p in json.loads(zf.read("Metadata/project_settings.config"))["printable_area"]]
    bx0, by0 = min(p[0] for p in pts), min(p[1] for p in pts)
    bx1, by1 = max(p[0] for p in pts), max(p[1] for p in pts)
    cols = math.ceil(math.sqrt(len(plates)))
    problems, seen = [], {}
    for oid, item in items:
        inst = seen[oid] = seen.get(oid, -1) + 1
        lo, hi = [math.inf] * 3, [-math.inf] * 3
        for part, cid, comp in comps.get(oid, []):
            m = _compose(item, comp)
            for x, y, z in meshes[(part, cid)]:
                w = (x * m[0] + y * m[3] + z * m[6] + m[9],
                     x * m[1] + y * m[4] + z * m[7] + m[10],
                     x * m[2] + y * m[5] + z * m[8] + m[11])
                lo = [min(a, b) for a, b in zip(lo, w)]
                hi = [max(a, b) for a, b in zip(hi, w)]
        name, pid = names.get(oid, oid), plate_of.get((oid, inst))
        if pid is None:
            problems.append(f"{name}: not on any plate")
            continue
        col, row = (pid - 1) % cols, (pid - 1) // cols
        ox, oy = col * (bx1 - bx0) * 1.2, -row * (by1 - by0) * 1.2
        if abs(lo[2]) > tol:
            problems.append(f"{name}: lowest point at z={lo[2]:.3f}, not 0")
        if (lo[0] < ox + bx0 - tol or lo[1] < oy + by0 - tol
                or hi[0] > ox + bx1 + tol or hi[1] > oy + by1 + tol):
            problems.append(f"{name}: outside plate {pid}")
        cx, cy = ox + (bx0 + bx1) / 2, oy + (by0 + by1) / 2
        if plate_parts[pid] == 1 and (abs((lo[0] + hi[0]) / 2 - cx) > tol
                                      or abs((lo[1] + hi[1]) / 2 - cy) > tol):
            problems.append(f"{name}: not centred on plate {pid}")
    return problems
```
