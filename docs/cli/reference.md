# bambu-cli command reference

Every command, option, output and exit code of `bambu-cli`, for any project
that uses it. This page describes `bambu-cli 0.7.0`. The layer height taper
(`object add --taper-from`, `set-taper`, `remove-taper`, their manifest ops and
notes) was checked against that binary on 2026-12-24. 0.6.1 only made
`--font-file` take fonts with Macintosh names only. `object add-text`, the
plate lock and their manifest ops were checked against 0.6.0 on
2026-12-23; `--designer-id` was
checked against that binary on 2026-12-18; `set-thumbnail`, the plate picture
rules and `--designer` against 0.5.0 on the same day; the custom G-code commands (`add-gcode`, `remove-gcode`, the
two manifest ops and the `list-pauses` `gcode` field) against 0.4.0 on
2026-12-16; the pause commands, `inspect`'s `pause_count` and the custom
G-code key refusals against 0.3.0 on 2026-12-11; everything else against
0.2.0 on 2026-12-04, and is unchanged.

For the workflow (templates, building a whole project in one call, checking
the result, and a ready-made Python module), read
[3mf-from-stl-guide.md](3mf-from-stl-guide.md) first. This page is the
lookup table behind it.

## Contents

- [Invocation](#invocation)
- [Conventions](#conventions)
- [Output](#output)
- [Exit codes](#exit-codes)
- [inspect](#inspect)
- [project](#project): `init`, `info`, `profile`, `aux`, `apply`
- [plate](#plate): `add`, `remove`, `rename`, `list`, `center`,
  `drop-to-bed`, `arrange`, `auto-orient`; [lock](#plate-lock): `lock`,
  `unlock`; [pictures](#plate-pictures): `set-thumbnail`; [pauses](#plate-pauses):
  `add-pause`, `remove-pause`, `list-pauses`;
  [custom G-code](#plate-custom-g-code): `add-gcode`, `remove-gcode`
- [object](#object): `add`, `add-text`, `list`, `remove`, `set-filament`,
  `set-taper`, `remove-taper`, `split-to-parts`, `merge-parts`, `auto-orient`
- [config](#config): `set`, `unset`, `list`
- [Manifest format (`project apply`)](#manifest-format-project-apply)
- [Coordinates and placement](#coordinates-and-placement)

## Invocation

```
bambu-cli [--json] [--verbose] <group> [<command>] [arguments] [options]
```

| Global option | Effect |
|---|---|
| `--json` | Print one JSON object instead of text (see [Output](#output)). |
| `--verbose` | Print Bambu Studio's internal log (info and above) to stderr, as lines starting `bambu-cli: [`. |
| `--version` | Print `bambu-cli <version>` and exit 0. |
| `-h`, `--help` | Print help and exit 0. Works at every level: `bambu-cli object add --help`. |

`--json` and `--verbose` must come **before** the group. After it they are a
usage error (exit 1): `bambu-cli --json inspect x.3mf` works,
`bambu-cli inspect x.3mf --json` does not.

Where to find the binary depends on the install. The usual place is
`~/Documents/bambu-cli-bin/bambu-cli` on macOS and
`%USERPROFILE%\Documents\bambu-cli-bin\bambu-cli.exe` on Windows. That
folder is self-contained, so the binary can be called by its full path with
nothing added to `PATH`.

## Conventions

**Files.**
- The first positional argument is the input `.3mf`.
- Commands that change a project **write back to the input file** unless
  you give an output path:
  - `plate`, `object`, `config` and `project apply` take `--output <path>`;
  - `project info`, `project profile` and `project aux` take
    `-o, --output <path>`.
- Saving is all-or-nothing:
  - The new file is written beside the target and swapped in only after
    three checks pass: every internal reference resolves, every plate keeps
    its thumbnails, and list-valued settings survive a reload.
  - If a check fails, the command exits 8 and the target is unchanged.
  - Before any of that, a project whose plates hold pause items but whose
    settings lack `machine_pause_gcode` (or template items without
    `template_custom_gcode`) is refused with exit 7, with the next step:

    ```
    machine_pause_gcode missing; plate 1 ('P') has pause items: set it with `config set <in.3mf> --key machine_pause_gcode --value <gcode>`, or remove the pauses (`plate remove-pause <in.3mf> --plate "P" --all`)
    ```

    For template items the alternative is to remove them in Bambu Studio.
    Items stored under a plate number the project doesn't have (a file can
    carry them) are checked too, since Bambu Studio's save code writes them
    all, and are named `custom G-code map key <k> (no such plate)`; any
    plate removal drops them. Because a standalone `plate add` saves (and
    is refused) first, the message suggests one `project apply` manifest
    that adds and then removes a scratch plate. `inspect` and
    `list-pauses` don't show such items. This applies to every command that saves,
    and to `project apply --dry-run`; nothing is written. Without the
    check, Bambu Studio's own save code would crash on such a project.
  - While it saves, the command briefly creates `<out>.tmp.3mf` and
    `<out>.bak` beside the target. A crash at that moment can leave them
    behind; the next save clears them.
  - A command that fails before saving writes nothing at all.
- Don't run two commands against the same file at the same time. Commands
  on different files can run in parallel.

**Names.**
- Plates and objects are addressed by name: an exact, case-sensitive match.
- A plate can have an empty name. Many templates do, because Bambu Studio
  leaves the first plate unnamed. Address it with `--plate ""`, or
  `"plate": ""` in a manifest. The pause and custom G-code commands are the
  exception: they refuse an empty name (exit 1), so name the plate first.
- Object names don't have to be unique. Commands that take an object name
  act on **every object with that name**, so copies made with `--count`
  behave as one group. The exceptions are `split-to-parts` and
  `merge-parts`, which use the first match only.
- A *part* (Bambu Studio's word; *volume* in the code) is a mesh inside an
  object. An object added from an STL has one part, named after the STL file
  including its extension (`cube.stl`). `split-to-parts` names its results
  `<object>_1`, `<object>_2`, and so on. No command lists the parts.

**Units and values.**
- Lengths are in mm and angles in degrees.
- Filament slots are 1-based. A slot must exist in the project; out of
  range is exit 1.
- Setting values are strings in Bambu Studio's own format: `3`, `25%`,
  `arachne`, `0.16`.

**Text.** Arguments, paths and names are UTF-8 on every platform, so
non-ASCII text works everywhere. From a program, decode the output as UTF-8.

## Output

All output goes to stdout on success and to stderr on failure. With
`--verbose`, the log lines are on stderr too, so stdout never carries
anything but the command's own output.

**Text mode** (default) prints one human-readable message on success, as
shown under each command. Failures print `<code>: <message>` on stderr:

```
duplicate_name: plate 'Second' already exists
```

**JSON mode** (`--json`) prints exactly one JSON object:

```
{"status":"ok","code":"ok","message":"inspect ok","data":{"plate_count":1,"object_count":1,"filament_count":4}}
```

- `status` is `"ok"` on success, `"error"` on failure.
- `code` is `"ok"` on success; on failure it is the exit code's name (see
  below).
- `message` is the same text as text mode.
- `data` is present only for commands that return data. The data shapes
  are listed under each command. Commands that only change the file return
  no `data`, unless there is a note.
- **Notes** are things you should know about a run that succeeded. Text mode
  prints one `note: <text>` line each after the message; JSON mode lists them in
  `data.notes`. Any command that changes a file can give one: it says so when an
  object's variable layer heights no longer fit (see
  [Keeping a slope](#keeping-a-slope)).
- Error objects can carry extra top-level keys. `project apply` adds `step`
  (1-based) and `op`, and for a batch `config.set` or `config.unset` also
  `failing_key`:

```
{"status":"error","code":"bad_config","step":1,"op":"config.set","failing_key":"nope_key","message":"step 1 (op 'config.set', failing_key 'nope_key'): unknown config key: 'nope_key'"}
```

Judge success by the exit code. In `--verbose` mode, some log lines say
`[error]` on a run that succeeded.

## Exit codes

| Exit | `code` | Meaning |
|---|---|---|
| 0 | `ok` | Success. |
| 1 | `usage_error` | Bad command line, or a bad manifest: unknown op or field, wrong JSON type, unsupported version. Also a filament slot out of range, an unknown aux folder, `--cover` given with `--cover-name`, a `--designer-id` that isn't digits, a pause or custom G-code layer or height that can't be used (layer below 2, not a layer top, two on one layer), or custom G-code text the CLI refuses (see [Plate custom G-code](#plate-custom-g-code)). For `add-text`: a blank text, a value out of range, or no size that fits. |
| 2 | `file_not_found` | Input `.3mf`, manifest, STL, font file, aux source, `--gcode-file` or `set-thumbnail` file missing. |
| 3 | `parse_failure` | Input is not a readable `.3mf`, or the manifest is not valid JSON. |
| 4 | `bad_config` | Unknown setting key or invalid value, a system-managed key, a cover that isn't PNG/JPEG, a plate thumbnail that isn't a usable PNG, an invalid aux name, a field that can't be cleared, a font that isn't installed or can't be used, or a character the font can't draw. |
| 5 | `duplicate_name` | Plate name already used, or a merge target part name already used. Also an aux file name already used by different content without `--force`, or a pause (or custom G-code) already on that layer. |
| 6 | `unknown_reference` | Plate, object, part, aux entry or set key not found, or nothing where `remove-pause` or `remove-gcode` looked. |
| 7 | `invalid_state` | The operation can't apply in the current state: a plate that isn't empty, a mesh that won't split, parts that can't merge, a text object to split or merge, a locked plate to arrange, center or auto-orient, an orientation failure, `--designer-id` in a project without a designer, a pause or custom G-code the plate can't take (see [Plate pauses](#plate-pauses)), an object that can't take a slope (see [object set-taper](#object-set-taper)), or a pause G-code key that pauses still need. |
| 8 | `invariant_violation` | The saved file failed a post-write check; nothing was replaced. |
| 9 | `placement_failure` | A manually placed object or a text is off the bed, or `plate arrange` can't fit the objects. |

## inspect

```
bambu-cli inspect <in.3mf>
```

Counts plates, objects, filament slots and pauses.

- Text: `plates: 1  objects: 1  filaments: 4  pauses: 0`
- JSON `data`: `{"plate_count": 1, "object_count": 1, "filament_count": 4, "pause_count": 0}`
- Each copy made by `--count` is a separate object and is counted.
- `pause_count` is the number of pauses on all plates together, whatever
  their status. Use `plate list-pauses` for the per-plate view.

## project

### project init

```
bambu-cli project init <out.3mf> --template <template.3mf>
```

Loads the template, saves it as `<out.3mf>`, reloads the copy and checks it.
It doesn't change the content: the copy has the template's plates, objects,
settings and Project tab. An existing `<out.3mf>` is replaced.

- Text: `project init: clone-and-verify succeeded -> <out.3mf>`
- JSON: no `data`.

### project info

The Project tab's model information. Bambu Studio 2.9 shows it only when
the project has **both a title and a description**. Without either one, the tab
says "Please add the project information" and hides every other field.

```
bambu-cli project info show  <file.3mf>
bambu-cli project info set   <file.3mf> [-o <out>] [--title T] [--description D]
                                        [--license L] [--copyright C]
                                        [--designer NAME] [--designer-id DIGITS]
                                        [--cover <image> | --cover-name <name>]
bambu-cli project info clear <file.3mf> [-o <out>] --field <f1,f2,...>
```

- **`show`**
  - Prints `title`, `description`, `license`, `copyright`, `cover`,
    `origin`, `designer` and `designer_id`, one `field: value` per line, with
    `(empty)` for empty fields.
  - JSON `data` holds the same eight keys as strings.
  - An id stored without a designer name shows as `(empty)`, because Bambu
    Studio's loader ignores it.
- **`set`** changes only the fields you pass.
  - `--description` is stored as given. Bambu Studio renders it as
    sanitised HTML (`<p>`, `<ul><li>`, `<b>` and similar). Write a literal
    `&` as `&amp;`.
  - `--designer` is the Designer name, which the Project tab shows under the
    title. Setting it also empties the stored designer account id, as Bambu
    Studio does: the id belongs to the previous name.
  - `--designer-id` (0.5.1) is the designer's Bambu account id, digits only.
    Given with `--designer`, both are stored. Alone, it changes the id and
    keeps the name. The project must end up with a designer name, or the
    command exits 7.
    - Bambu Studio doesn't show the id or compare it with the signed-in
      account. It keeps the stored one on every save. Only a project without
      a designer name gets the signed-in account's id.
    - Whether MakerWorld looks at the id during an upload isn't documented,
      and hasn't been tested.
  - `--cover <image>` copies a PNG or JPEG into Model Pictures under its own
    file name and makes it the cover. Any other format fails with exit 4,
    and a missing file also exits 4.
  - `--cover-name <name>` makes an image already in Model Pictures the cover.
    A name that isn't there exits 6.
  - Text: `applied info edits`
- **`clear`** empties fields.
  - Allowed: `title`, `description`, `license`, `copyright`, `cover`,
    `designer` (empties the id too). Any other name exits 4. `origin` is
    read-only.
  - Clearing `cover` leaves the image in Model Pictures.
  - Text: `cleared <n> field(s)`

### project profile

The Project tab's print-profile information. It works like `project info`,
but uses Profile Pictures for covers.

```
bambu-cli project profile show  <file.3mf>
bambu-cli project profile set   <file.3mf> [-o <out>] [--title T] [--description D]
                                           [--cover <image> | --cover-name <name>]
bambu-cli project profile clear <file.3mf> [-o <out>] --field <f1,f2,...>
```

- **`show`** fields: `title`, `description`, `cover`, `user_id`,
  `user_name`. Same text and JSON forms as `info show`.
- **`clear`** fields: `title`, `description`, `cover`.
- Text: `applied profile edits` / `cleared <n> field(s)`

### project aux

Auxiliary files: the attachments shown in the Project tab.

```
bambu-cli project aux list   <file.3mf>
bambu-cli project aux add    <file.3mf> --folder <folder> --file <path> [--name <name>] [--force] [-o <out>]
bambu-cli project aux remove <file.3mf> --folder <folder> --name <name> [-o <out>]
bambu-cli project aux export <file.3mf> --folder <folder> --name <name> --to <path>
```

`--folder` takes one of five values. Any other value is exit 1.

| `--folder` | Bambu Studio folder | In `aux list` output |
|---|---|---|
| `model-pictures` | Model Pictures | `model_pictures` |
| `profile-pictures` | Profile Pictures | `profile_pictures` |
| `bill-of-materials` | Bill of Materials | `bill_of_materials` |
| `assembly-guide` | Assembly Guide | `assembly_guide` |
| `others` | Others | `others` |

`aux list` spells the folders with underscores. Convert them to the
hyphenated form before passing them back as `--folder`.

- **`list`**
  - Text: one `<folder>/<name> (<size> bytes)` per line.
  - JSON `data`: `{"count": N, "items": [{"folder": "model_pictures", "name": "x.png", "size": 67}, ...]}`
- **`add`**: stores `--file` under `--name`, or under the file's own name if
  `--name` is omitted.
  - A name with a path separator, surrounding spaces, only dots, or a
    Windows reserved name (`CON`, `NUL`, `COM1`, ...) exits 4.
  - If the name already exists:
    - re-adding byte-identical content succeeds;
    - different content exits 5 unless `--force` is given, which replaces
      it.
  - Missing source: exit 2.
  - A file added to Model Pictures under the cover's name replaces the
    cover image.
  - Text: `added <name> to <folder>`
- **`remove`**: exit 6 if the entry doesn't exist. Text:
  `removed <name> from <folder>`
- **`export`**: writes the entry to `--to`. If `--to` is an existing
  directory, the file keeps its own name inside it. The project is not
  changed. Text: `exported <name>`

### project apply

```
bambu-cli project apply <in.3mf> --manifest <manifest.json> [--output <out.3mf>] [--dry-run]
```

Runs a list of operations (a *manifest*) against the project in one load and
one save. See [Manifest format](#manifest-format-project-apply).

- **All or nothing.** The steps run in order, and the first failing step
  stops the run with that step's exit code. Nothing is written.
- **Default output.** Without `--output` the result overwrites `<in.3mf>`.
  When the input is a template, always pass `--output`.
- **`--dry-run`** loads the project, runs every step in memory and reports
  errors exactly as a real run would, but never saves. That includes the
  pause G-code check made before saving (see [Conventions](#conventions));
  the archive checks made after writing need a written file and don't run.
- **Pause re-check.** After the last step, the pauses and custom G-code
  items the run added are checked again against the final project (see
  [Manifest format](#manifest-format-project-apply)).
- Text: `applied <n> ops -> <out>`, or `dry-run: <n> ops`
- JSON `data`: `{"steps_applied": n, "dry_run": false, "output": "<out>"}`.
  `output` is left out on a dry run.
- Errors carry `step` and `op` (see [Output](#output)).

## plate

```
bambu-cli plate add         <in.3mf> --name <name>          [--output <out>]
bambu-cli plate remove      <in.3mf> --name <name>          [--output <out>]
bambu-cli plate rename      <in.3mf> --from <old> --to <new> [--output <out>]
bambu-cli plate list        <in.3mf>
bambu-cli plate center      <in.3mf> --plate <name>         [--output <out>]
bambu-cli plate drop-to-bed <in.3mf> --plate <name>         [--output <out>]
bambu-cli plate arrange     <in.3mf> --plate <name>         [--output <out>]
bambu-cli plate auto-orient <in.3mf> --plate <name>         [--output <out>]
```

| Command | What it does | Errors | Text on success |
|---|---|---|---|
| `add` | Appends an empty plate. | 5: name in use | `plate added: <name> -> <file>` |
| `remove` | Removes an empty plate. Later plates move up. | 6: not found; 7: plate still holds objects | `plate removed: <name> -> <file>` |
| `rename` | Renames a plate. | 6: `--from` not found; 5: `--to` in use; 1: empty `--to` | `plate renamed: <old> -> <new> in <file>` |
| `list` | Lists plates in order. | | one `<n>  <name>` per line, 1-based |
| `center` | Moves **each** object on the plate so its centre is over the plate centre, in XY only. Several objects end up stacked; use `arrange` for those. | 6 | `plate centered: <name>` |
| `drop-to-bed` | Moves each object down or up until its lowest point is at z=0. XY is unchanged. Modifiers and support blockers don't count (since 0.7.0; before, one that reached below the part lifted it off the bed). | 6 | `plate dropped-to-bed: <name>` |
| `arrange` | Lays the plate's objects out without overlap, like Bambu Studio's per-plate Arrange button. It uses the project's bed shape, excluded areas and spacing settings, may rotate objects about Z, and keeps their height. | 6; 9: objects don't fit; 1: unusable bed shape | `plate arranged: <name>` |
| `auto-orient` | Picks an orientation for every object on the plate (as `object auto-orient` does), then rests each on the bed. It doesn't centre or arrange them. | 6; 7: orientation failed | `plate auto-oriented: <name>` |

`plate list` JSON `data`:
`{"plate_count": N, "plates": ["", "Second", ...], "locked": ["Second"]}`.
`locked` (0.6.0) names the locked plates, in plate order.

An empty plate is a no-op for `center`, `drop-to-bed`, `arrange` and
`auto-orient`.

`plate remove` also moves the later plates' pauses (and any other per-layer
G-code items) up with their plates, so each keeps its own. Bambu Studio's
own plate delete does not. Their pictures move with them too.

### Plate lock

```
bambu-cli plate lock   <in.3mf> --plate <name> [--output <out>]
bambu-cli plate unlock <in.3mf> --plate <name> [--output <out>]
```

Since 0.6.0. Sets or clears Bambu Studio's own plate lock. Use it when
objects have to keep their places relative to each other, for example a name
standing inside an open frame.

- Bambu Studio's Arrange and Auto-orient skip a locked plate.
- `plate arrange`, `plate center` and `plate auto-orient` refuse one (exit 7),
  and so does `object auto-orient` if any object of that name is on one.
  Nothing is moved. Before 0.6.0 the CLI ignored the lock.
- Adding and removing objects, settings and `plate drop-to-bed` work as usual.
- Locking a locked plate is fine. Errors: 6 (plate not found).
- Text: `plate locked: <name>`, `plate unlocked: <name>`

### Plate pictures

```
bambu-cli plate set-thumbnail <in.3mf> --plate <name> --file <png> [--output <out>]
```

Bambu Studio stores up to five pictures per plate: the plate picture and a
small copy (`Metadata/plate_N.png`, `plate_N_small.png`), an unlit one
(`plate_no_light_N.png`), a top view (`top_N.png`) and a part-picking map
(`pick_N.png`). `bambu-cli` doesn't draw them. It does this:

- **Keeps them, unchanged, while they still show the plate.** Renaming a
  plate, adding other plates, print settings, pauses and custom G-code
  don't affect them.
- **Drops all of a plate's pictures once the plate looks different:** a part
  was added, removed, replaced, moved, turned, split or merged, or its
  filament colour changed. Other plates keep theirs. An operation that
  changes nothing (centring a centred part) drops nothing.
- **A plate without pictures** gets a plain gray 128x128 `plate_N.png`, which
  the file format needs, and no picture entries in
  `Metadata/model_settings.config`. A new plate starts like that, and so
  does one whose stored picture can't be read. Bambu Studio draws the
  missing pictures when it saves the project. Its command line can do the
  same without opening a window: see the guide's
  [Plate pictures](3mf-from-stl-guide.md#plate-pictures).

**`set-thumbnail`** uses your own PNG as the plate picture, and Bambu
Studio's small copy is made from it. On the first plate it is also the
picture of the file itself, unless Bambu Studio has saved a cover picture in
the project.

- The PNG must be square, with a side that is a multiple of 128 and at most
  8192 pixels. 512x512 is the size Bambu Studio uses. Any colour type works,
  with or without transparency. The picture is stored as given, without
  scaling.
- It replaces the plate picture only. The unlit, top and picking pictures
  stay if they still show the plate, and go if they don't.
- Set it **after** the last change to the plate's parts. A later change drops
  it like any other picture.
- It lasts until someone saves the project in the Bambu Studio window, which
  redraws every plate's pictures on each save. Preview's plate list shows
  Bambu Studio's own drawing too, not yours. Bambu Studio's command line
  keeps yours.
- Text: `thumbnail set on plate '<name>': 512x512 -> <file>`
- JSON `data`: `{"plate": "<name>", "width": 512, "height": 512}`

| Exit | When |
|---|---|
| 1 | Empty `--plate`. |
| 2 | The picture file is missing or can't be opened. |
| 4 | It isn't a readable PNG, isn't square, or has a side that isn't a multiple of 128. |
| 6 | The plate doesn't exist. |

**Before 0.5.0** plate pictures went wrong in five ways:

- Plate 1 kept the template's picture after its parts were replaced.
- Every save turned the carried-over plate picture upside down.
- `plate remove` gave later plates the wrong picture.
- Removing a part could leave other plates' picking maps pointing at the
  wrong objects, because every save renumbered the objects. They now keep
  their numbers (`identify_id`).
- A damaged picture ended the command with exit 0 (on Windows) and no output
  file.

A picture an older version already spoiled isn't detected. Build the project
again, or set the picture yourself.

### Plate pauses

```
bambu-cli plate add-pause    <in.3mf> --plate <name> [--layer N[,N...]] [--z MM[,MM...]] [--output <out>]
bambu-cli plate remove-pause <in.3mf> --plate <name> ([--layer N[,N...]] [--z MM[,MM...]] | --all) [--output <out>]
bambu-cli plate list-pauses  <in.3mf> [--plate <name>]
```

A pause stops the printer between two layers of a plate, as Bambu Studio's
"Add Pause" on the layer slider does. The printer runs the project's
`machine_pause_gcode` (`M400 U1` on Bambu printers) at the start of the
layer. Pauses belong to a plate, not to an object, and are stored as a
height: the top of the first layer printed after the pause.

**Layers.**
- `--layer N` is a 1-based layer of the objects on the plate. The pause
  fires **before** layer N, so layer N is printed after the pause. To pause
  after layer 12 (to drop in a magnet, say), pass `--layer 13`. N must be 2
  or more.
- Layer N's top is `first + (N - 1) × h`, where `h` is the project's
  `layer_height` and `first` is `initial_layer_print_height` (or `h` if
  that is 0). With 0.2 mm layers, `--layer 13` is z = 2.6.
- With supports, a raft or a wipe tower the slider in Bambu Studio can show
  different numbers from N. The height is what counts.

**`--layer` needs a regular layer grid.** It is refused with exit 7 and a
message ending `use --z` when any of these holds:
- the project `layer_height` is missing or not positive;
- `multi_nozzle_diameter_mode` is on;
- `precise_z_height` is on, in the project or on any object on the plate;
- `raft_layers` is above 0, in the project or on any object on the plate;
- an object on the plate overrides `layer_height` with a different value;
- an object on the plate has a variable layer height, or a height range
  that sets `layer_height`.

Then pass `--z` instead, with a layer top read from Bambu Studio's sliced
preview.

**`--z MM`** is a layer-top height in mm, finite and above 0. The pause
fires before the layer with that top: with 0.2 mm layers `--z 2.6` is the
same as `--layer 13`.
- With a regular grid it must be within 0.0001 mm of some layer's top, and
  is stored as that exact top. Anything else is exit 1, naming the nearest
  layer tops: `z 2.65 is not a layer top of plate 'P'; nearest: 2.6 (layer
  13), 2.8 (layer 14)`. The first layer's top is exit 1 too.
- Without one, it is stored as given (to 1e-6 mm). It must be above the
  first layer's top (`initial_layer_print_height`), or it is exit 1.
- `--layer` and `--z` can be combined; all their pauses are added.

**Lists.** `--layer` and `--z` take comma-separated values with no spaces
and no empty entries. Anything that isn't a number is exit 1.

#### plate add-pause

Adds the pauses all at once, or none of them. The checks run in this
order, and the first failure decides the exit code:

| Exit | When |
|---|---|
| 1 | Empty `--plate`; neither `--layer` nor `--z`; a layer below 2; the same layer twice; a `--z` that isn't finite or isn't above 0. |
| 6 | The plate doesn't exist. |
| 1 | A `--z` off the layer grid or at the first layer's top; two of the requested pauses on the same layer. |
| 7 | The plate prints by object (`print_sequence`, with the plate's own setting winning over the project's), or uses spiral vase mode; `machine_pause_gcode` is missing or empty; the plate has no printable object. |
| 7 | `--layer` without a regular layer grid (see above). |
| 7 | A pause above the plate's top layer, which the slicer would silently skip. With a regular grid that is a layer that doesn't exist for the tallest object; otherwise a height more than half the largest layer height in use above the tallest object's top, which a raft raises by its own thickness plus its contact gap (worked out as the slicer does). With a raft in `multi_nozzle_diameter_mode` the top can't be predicted, so this check is skipped. |
| 5 | A pause already on that layer. |
| 7 | Another kind of per-layer item (a colour change, custom G-code) already on that layer. Bambu Studio allows one item per layer. |

"On that layer" means within half a layer height of it with a regular grid
(a tie goes to the upper layer, as in the slicer), otherwise within
0.0011 mm.

- Text: `pauses added to plate '<name>': layer 13 (z 2.6), layer 20 (z 4) -> <file>`.
  Without a regular grid each pause shows as `z <height>`.
- JSON `data`: `{"plate": "P", "pauses": [{"layer": 13, "z": 2.6}, {"layer": 20, "z": 4.0}]}`,
  sorted by height. `layer` is `null` without a regular grid.
- A pointed or domed top can lose its last layer in the real slice. Keep
  pauses a few layers below the top.

#### plate remove-pause

Removes pauses only, never other per-layer items. It makes no grid, top or
print-sequence checks, so it can remove a pause that `list-pauses` reports
as `off_grid` or `above_top`.

- `--z MM` removes the pauses within 0.0011 mm of that height.
- `--layer N` removes every pause within half a layer of layer N's top. It
  needs a regular layer grid (exit 7 otherwise; use `--z`) and N of 2 or
  more (exit 1).
- `--all` removes every pause on the plate. It can't be combined with
  `--layer` or `--z` (exit 1). On a plate with no pauses it succeeds, says
  `no pauses on plate '<name>'` and still saves the file.
- One of `--layer`, `--z` or `--all` is required (exit 1).
- Exit 6: the plate doesn't exist, or a `--layer` or `--z` value matches no
  pause. Every value is checked before anything is removed.
- Text: `pauses removed from plate '<name>': layer 20 (z 4), layer 40 (z 8) -> <file>`
- JSON `data`: `{"plate": "P", "removed": [{"layer": 20, "z": 4.0}, ...]}`,
  sorted by height; `removed` is `[]` when `--all` found nothing.

#### plate list-pauses

Lists every per-layer item on every plate, or on one plate with `--plate`
(exit 6 if it doesn't exist, exit 1 if empty). It doesn't change the file.

- Text: one `<n>  <plate>  pauses: <k>` line per plate, 1-based, then one
  indented `<type>  z=<z>  layer=<n>  <status>` line per item, lowest first
  (`layer=` is left out when unknown). Heights in text output, here and in
  the other pause and custom G-code commands, have up to 6 decimals with
  trailing zeros dropped (`100.1375`, `4`), so they can be passed back as
  `--z`. A `custom` item's line goes on with its first line of G-code,
  quoted and escaped as a JSON string, and ` (+K more lines)` when more
  follow (lines end at LF, CRLF or CR; trailing line breaks don't count):
  `custom  z=10  layer=50  ok  "; bed-drop" (+9 more lines)`.
- JSON `data`:

  ```
  {"plate_count": 2, "plates": [
    {"plate": "P", "index": 1, "pause_count": 1,
     "items": [{"type": "pause", "z": 2.6, "layer": 13, "status": "ok"}]},
    {"plate": "Q", "index": 2, "pause_count": 0, "items": []}]}
  ```

  `plate_count` is the number of plates listed. `pause_count` counts only
  `pause` items.
- `type` is `pause`, `custom`, `template`, `color_change`, `tool_change` or
  `unknown`. `pause` and `custom` items come from these commands or from
  Bambu Studio; the other types only from Bambu Studio.
- `custom` items also have `gcode`, the text as stored. A Bambu Studio or
  hand-edited file can hold any bytes there, so invalid UTF-8 is replaced
  with U+FFFD in this field. No other item has `gcode`.
- `layer` is the item's layer when it sits exactly on a layer top of a
  regular grid, otherwise `null`.
- `status`, first match wins:
  - `above_top`: above the plate's top layer (worked out as for
    `add-pause`); the slicer skips it.
  - `first_layer`: the slicer would fire it before layer 1, i.e. before
    anything prints. With a regular grid: within half a layer of the first
    layer's top, or below it (`layer` is 1 when exactly on that top).
    Without one: at or below the first layer's top. `add-pause` never
    makes these.
  - `off_grid`: regular grid, but not on a layer top.
  - `layer_unknown`: no regular grid, so the layer can't be worked out.
    This is the normal status of a `--z` pause on such a plate, not a
    problem.
  - `ok`: on a layer top, within the plate's height.

**Pauses go stale.** A pause is a fixed height. A later change to the
layer height, raft, print sequence, spiral mode, or to the objects' size,
orientation or number can move it to another layer or above the top.
Standalone commands don't re-check existing pauses: run `list-pauses` after
such edits. Inside one `project apply` run the pauses it adds are
re-checked at the end (see [Manifest format](#manifest-format-project-apply)).
The same holds for custom G-code.

### Plate custom G-code

```
bambu-cli plate add-gcode    <in.3mf> --plate <name> [--layer N[,N...]] [--z MM[,MM...]]
                             (--gcode <text> | --gcode-file <path>) [--output <out>]
bambu-cli plate remove-gcode <in.3mf> --plate <name>
                             ([--layer N[,N...]] [--z MM[,MM...]] | --all) [--output <out>]
```

Your own G-code at the start of a layer, as Bambu Studio's "Add custom
G-code" on the layer slider does. It is stored like a pause (a `custom` item
at a height, listed by `list-pauses`) and runs before layer N prints: after
the layer change, before the layer's first move. The nozzle is then still at
the previous layer's height (plus any z-hop), over the point where that
layer ended. For lowering the bed during a pause, see the guide's recipe.

`--layer` and `--z` work exactly as for [pauses](#plate-pauses), with the
same layer-grid rules, lists and "on that layer" windows. Every target of
one call gets the same text.

**The text.** Give exactly one of `--gcode` and `--gcode-file` (exit 1
otherwise).
- `--gcode <text>`: `\n` is a newline, `\r` a carriage return and `\\` a
  backslash; any other `\x` is just `x`, so `\t` is a plain `t`, not a tab
  (put a real tab in, or use a file). Real newlines in the argument (bash
  `$'...'`, PowerShell `` `n ``) work too. A lone `\` at the end is exit 1;
  `config set` gives exit 4 for the same value, because there it's a setting.
- `--gcode-file <path>`: the file is used as it is, with no escapes. A
  leading UTF-8 byte-order mark is dropped. A missing or unreadable file, or
  a folder, is exit 2. A file over 64 KiB (a whole sliced G-code file given
  by mistake) is exit 1, and so is a UTF-16 file (what Windows PowerShell
  5.1's `Out-File` and `>` write): save it as UTF-8.
- Then CRLF and CR become LF, and trailing spaces, tabs and blank lines are
  removed (the slicer adds its own newline).
- Refused with exit 1, first match wins:
  - empty or whitespace-only text (`--gcode ""` included);
  - invalid UTF-8, or the code points U+FFFE and U+FFFF, which a 3MF can't
    store;
  - a control character other than tab and newline;
  - more than **1023 bytes**: Bambu Studio's custom G-code editor holds no
    more and cuts longer text when the item is edited there;
  - lines the slicer reads as its own markers or commands (up to five are
    named): a comment line starting with one of the G-code processor's
    tags, such as `; CHANGE_LAYER`, `; FEATURE: `, `; PAUSE_PRINTING`,
    `; Z_HEIGHT:` or `; FLUSH_START`; a `;V` line with a G, M or T code,
    such as `;VM400 U1`, which the processor runs as a command (it would
    count a pause the printer never makes); and the G-code post-processor's
    markers: comment lines starting with `;_`, `; OBJECT_ID: `,
    `; COOLING_NODE: ` or `; Slow Down Start`/`End`, and `;_EXTRUDE_SET_SPEED`,
    `;_EXTERNAL_PERIMETER`, `;_WIPE` or the fan markers anywhere in a line.
    They would corrupt the preview, the time estimate or the moves. A
    comment like `; lower the bed`, or `;CHANGE_LAYER` with no space, is
    fine;
  - after `G91`, a `G0`-`G3` move that has an X, Y or Z word **and** an
    `F` word, such as `G1 Z100 F600`. The slicer's G-code post-processor
    reads every move as absolute and drops a move whose feedrate is
    already set when, read that way, it goes nowhere: `G1 Z100 F600`
    vanishes if the nozzle happens to be at Z 100 with F600 set, and its
    `G1 Z-100` partner then drives the print into the nozzle. Set the
    feedrate on its own line (`G1 F600`) and leave `F` off the moves.
- Nothing else about the G-code is checked: the CLI doesn't know your
  printer or what you mean. Bambu Studio doesn't expand placeholders in the
  text (`{layer_z}` reaches the printer as written). Its G-code
  post-processor still edits `G0`-`G3` lines: it removes an `F` word that
  repeats the current feedrate, and drops a `G1 F...` line that sets a
  feedrate already in force. Both leave the printer doing the same thing.

#### plate add-gcode

The checks run in the same order as for [`add-pause`](#plate-add-pause),
with three differences:

| Exit | When |
|---|---|
| 1 | Empty `--plate`; neither `--layer` nor `--z`; a layer below 2; the same layer twice; a `--z` that isn't finite or isn't above 0. |
| 1, 2 | The text: both or neither option, then the rules above (exit 2 for an unreadable file). This runs before the plate lookup. |
| 6 | The plate doesn't exist. |
| 1 | A `--z` off the layer grid or at the first layer's top; two targets on the same layer. |
| 7 | The plate prints by object, or uses spiral vase mode; the plate has no printable object. `machine_pause_gcode` is **not** needed. |
| 7 | `--layer` without a regular layer grid. |
| 7 | A target above the plate's top layer. |
| 5 | Custom G-code already on that layer. |
| 7 | Another kind of per-layer item already on that layer, pauses included. Bambu Studio allows one item per layer (its own "Add custom G-code" silently replaces the item there; the CLI refuses). |

- Text: `custom G-code added to plate '<name>': layer 50 (z 10) -> <file>`.
- JSON `data`: `{"plate": "P", "custom_gcodes": [{"layer": 50, "z": 10.0}], "line_count": 11}`,
  sorted by height. `layer` is `null` without a regular grid; `line_count`
  is the number of lines of the stored text.

#### plate remove-gcode

As [`remove-pause`](#plate-remove-pause), for custom G-code items only: it
never removes a pause or any other item in the same window.

- Exit 6: the plate doesn't exist, or a `--layer` or `--z` value matches no
  custom G-code (`no custom G-code at layer 13 on plate 'P'`).
- `--all` on a plate with none succeeds and says
  `no custom G-code on plate '<name>'`.
- Text: `custom G-code removed from plate '<name>': layer 50 (z 10) -> <file>`
- JSON `data`: `{"plate": "P", "removed": [{"layer": 50, "z": 10.0}]}`.

## object

### object add

```
bambu-cli object add <in.3mf> --plate <plate> --stl <file.stl>
                     [--name <name>] [--filament <slot>] [--count <n>]
                     [--translate x,y[,z]] [--rotate rx,ry[,rz]] [--scale s | sx,sy[,sz]]
                     [--taper-from <mm> [--taper-to <mm>] [--taper-step <mm>] [--taper-min <mm>]]
                     [--output <out>]
```

Adds an STL as a new object on a plate.

- `--name` defaults to the STL's file name without extension. Duplicate names
  are accepted and form a group (see [Conventions](#conventions)).
- `--filament` assigns a filament slot to the object. Without it, the object
  uses slot 1.
- `--count n` adds `n` separate objects with the same name, all at the same
  position. Follow with `plate arrange` to spread them out.
- **Placement**, in one of two modes (details in
  [Coordinates and placement](#coordinates-and-placement)):
  - **Automatic** (no `--translate`, `--rotate` or `--scale`): the object
    keeps the STL's orientation, is centred on the plate, and rests on z=0.
  - **Manual** (any of the three):
    - `--translate` is where the centre of the object's bounding box goes,
      in mm from the plate's corner. A missing `z` is 0, which sinks the
      object halfway into the bed; follow with `plate drop-to-bed`.
    - `--rotate` and `--scale` turn and size the object about that centre.
    - A missing `--translate` means `0,0`, the plate's corner, and fails
      the bed check.
    - Bed check: if the object's scaled footprint (rotation ignored),
      centred on `--translate`, isn't on the plate, the command exits 9.
- `--taper-from` and its companions print the upper part with thinner and
  thinner layers. Everything about them is under
  [object set-taper](#object-set-taper). They need the object to rest on the
  bed, so with `--translate` give the `z` too (half the object's height), or use
  `set-taper` after `plate drop-to-bed`.
- Errors: 2 (STL missing), 6 (plate not found), 1 (slot out of range,
  malformed vector), 9 (off the bed), and those of `set-taper`.
- Text: `object added: <name> -> <file>`, and the `taper:` line of `set-taper`.
  JSON has `data` only with a slope.

### object add-text

```
bambu-cli object add-text <in.3mf> --plate <plate> --text <text>
                          (--font <face name> | --font-file <file>)
                          (--size <mm> | --cap-height <mm> | --fit <W>x<H>)
                          --thickness <mm>
                          [--at x,y] [--rotate <deg>] [--mirror]
                          [--align left|center|right] [--valign top|middle|bottom]
                          [--char-gap <mm>] [--line-gap <mm>] [--bold] [--italic]
                          [--name <name>] [--filament <slot>] [--dry-run] [--output <out>]
```

Since 0.6.0. Adds the kind of text Bambu Studio's **Text shape** tool makes
when nothing is selected: it prints as it is, and anyone can click it in
Bambu Studio and type something else. The new letters appear at the same
place, in the same size, turned and mirrored the same way.

**What the person who edits it needs:**
- **Bambu Studio 2.9 or later.** The letters are redrawn by their program.
  In 2.8.4, turning the text in the tool drops the mirror. Up to 2.8.3 a new
  text lands a little off-centre, and two lines come out wrong. Slicing and
  printing the text as it is doesn't depend on the version.
- **The font.** The project stores only its name. If it isn't installed, Bambu
  Studio uses another one at the first edit and gives no warning. Segoe Script,
  for example, comes with Windows but not with macOS.

**Text and font:**
- `--text`: `\n` starts a new line and `\\` is a backslash. Any other
  backslash stays as typed.
- `--font`: an installed font, by the name Bambu Studio lists. Windows only; on
  macOS use `--font-file`.
- `--font-file`: a `.ttf`, `.otf` or `.ttc` file. Its regular style only: the
  tool would replace bold or italic letters by regular ones. Fonts that have
  only the old Macintosh names, such as macOS's Helvetica and Menlo, need 0.6.1.
- Nothing is replaced silently. A font that isn't installed, and a character
  the font can't draw (named as `U+XXXX`), are exit 4. That includes tabs,
  no-break spaces and emoji.
- `--bold` and `--italic` are the tool's **B** and **I** buttons. Bambu Studio
  may reset bold when the text is opened, depending on the font its tool used
  last, and the letters then turn thin at the next edit. So `--bold` adds a
  note to the output.
- A font file whose font isn't installed on this computer adds a note too:
  Bambu Studio here would draw another font at the first edit.
- How far this is checked: the letters are identical to those of files Bambu
  Studio 2.9.2.65 saved, for one and two lines, centre and left alignment, both
  gaps, bold and italic, in Segoe Script. `--align right` and `--valign top` /
  `bottom` follow its source code only; its Text panel has no buttons for
  `--valign`.

**Size**, exactly one of:
- `--size`: Bambu Studio's font size, 1 to 1000. Its size box shows whole
  numbers only.
- `--cap-height`: the largest size at which a capital H is at most this high.
- `--fit WxH`: the largest size at which the letters fit into W × H mm,
  measured along and across the text, before the turn.

The last two give a size rounded down to 0.01 mm. `--thickness` is the height
of the letters above the bed.

**Place:**
- `--at` is where the text's **anchor** goes, in mm from the plate's corner.
  Without it, the middle of the plate. The anchor is the point the alignment
  is measured from, and the point that stays put when the text is edited. It is
  not the middle of the letters, which usually reach further on one side of it
  than on the other. `bbox` in the output says where they are.
- `--mirror` mirrors along the reading direction; `--rotate` then turns the
  result counter-clockwise, seen from above, by -180 to 180 degrees.
- The letters rest on z=0. If they reach off the plate, the command exits 9.
- `plate arrange` and `plate center`, and Arrange in Bambu Studio, move a text
  like any other object. [Lock the plate](#plate-lock) to keep it in place.

**Output.** Text: `text added: <name> -> <file>`, plus `note: ...` lines. JSON
`data`:

```
{"name": "Name", "plate": "Plate 01 test", "text": "John &\nMary",
 "font": "Segoe Script", "font_installed": true,
 "size": 11.65, "cap_height": 9.6249, "width": 47.5386, "height": 29.9896,
 "anchor": [128.0, 128.0],
 "bbox": {"min": [105.1729, 106.4506, 0.0], "max": [148.8098, 150.0145, 0.8]},
 "rotate": 45.0, "mirror": true, "notes": [], "dry_run": true}
```

- `width` and `height` are along and across the text; `anchor` and `bbox` are
  mm on the plate, after mirror and turn.
- `font_installed` is `null` where the CLI can't tell (macOS), and `cap_height`
  where the font has no capital H.
- `project apply` reports the notes of its steps as `notes` in JSON `data`
  and as `note: step N (op '...'): ...` lines in text; without any, neither
  appears.
- `--dry-run` reports the same and writes nothing. Use it to measure.

**Other commands.** Settings, filament and the rest work as for any object, by
`--name` (default `Text`), and leave the text editable. `split-to-parts` and
`merge-parts` refuse a text (exit 7). To change a text, remove it and add it
again.

Errors: 1, 2, 4, 6 (plate not found), 9.

### object list

```
bambu-cli object list <in.3mf> [--plate <plate>]
```

Lists every object, copies included, in project order.

- Text: one `[<plate>] <name> (extruder=<slot>)` per line.
- JSON `data`: `{"object_count": N, "objects": [{"name": "cube", "plate": "Second", "extruder": 1}, ...]}`.
  `extruder` is the object's filament slot.
- A text object (0.6.0) also has ` text="John &\nMary" font="Segoe Script" size=11`
  at the end of its line, with line breaks as `\n`, and in JSON
  `"text": {"text": "John &\nMary", "font": "Segoe Script", "size": 11.0}`.
- An object with variable layer heights (0.7.0), made here or in Bambu Studio,
  also has ` layer-heights=0.08-0.2 layers=172` at the end of its line, or
  ` layer-heights=ignored` when Bambu Studio would not use them. JSON:
  `"layer_heights": {"min": 0.08, "max": 0.2, "layers": 172, "applies": true}`.
  `layers` is `null` when `applies` is `false`; both are `null` in
  `multi_nozzle_diameter_mode`, where the CLI can't tell.
- With `--plate`, only objects on that plate are listed. An unknown plate
  name gives an empty list and exit 0.

### object remove

```
bambu-cli object remove <in.3mf> --name <name> [--output <out>]
```

Removes every object with that name, from whatever plates they're on. Exit 6
if there is none. Text: `object removed: <name>`

### object set-filament

```
bambu-cli object set-filament <in.3mf> --name <name> --filament <slot> [--part <part>] [--output <out>]
```

- Without `--part`, sets the slot of every object with that name.
- With `--part`, sets the slot of every part with that part name inside
  those objects instead. This is how one object prints in several filaments.
- Errors: 6 (object not found, or no such part), 1 (slot out of range).
- Text: `set-filament: <name> -> <slot>`, or
  `set-filament: <name> part '<part>' -> <slot>`

### object set-taper

```
bambu-cli object set-taper <in.3mf> --name <name> --taper-from <mm>
                           [--taper-to <mm>] [--taper-step <mm>] [--taper-min <mm>] [--output <out>]
```

Prints the upper part of every object with that name with layers that get
slightly thinner one after another. Below `--taper-from` the layers keep the
object's normal height. The heights are stored as Bambu Studio's own variable
layer heights, the ones its Variable Layer Height panel edits. Any the object
had are replaced, with a note.

| Option | Meaning | Default |
|---|---|---|
| `--taper-from` | Where thinning starts, mm above the bed. Between two layer tops, the next one counts. | required |
| `--taper-to` | Where thinning ends, mm above the bed. | the object's top |
| `--taper-step` | How much thinner each layer is than the one below, 0.0001 or more. | worked out so that the thinnest layer is reached at `--taper-to` |
| `--taper-min` | The thinnest layer. | the printer's minimum (`min_layer_height`; 0.08 on an A1 with a 0.4 mm nozzle) |

- With `--taper-step`, thinning stops at the thinnest layer or at
  `--taper-to`, whichever comes first. Above that, layers keep the last height.
- Without it, the slope ends exactly at `--taper-to`. From 0.2 to 0.08 mm it
  needs at least 0.16 mm.
- The first layer always has the project's first layer height.
- "The object's top" is its real highest point, also when it is tilted.
- Text: `taper set: <name>`, then one line for each different slope:

  ```
  taper: 172 layers; 0.2 mm up to z 20, then about 0.0017 mm thinner per layer up to z 30; the last layer is 0.08 mm
  ```
- JSON `data`, one entry per object:

  ```
  {"tapers": [{"name": "tower", "from": 20.0, "to": 30.0, "layer_height": 0.2, "end_height": 0.08,
               "step": 0.0017, "layers": 172, "top": 30.0}]}
  ```

  `from` and `to` are the layer tops where thinning really starts and ends,
  `end_height` the last printed layer, `top` where it ends. They are what Bambu
  Studio slices, except that a pointed or domed top can lose its last few
  layers there.
- Errors:
  - 6: object not found.
  - 1: a value out of range (the message has the range); no even slope fits the
    length; or no printed layer would get thinner.
  - 7: the object doesn't rest on the bed (run `plate drop-to-bed` first; for
    `object add`, add it without the slope before that); it has a raft;
    `multi_nozzle_diameter_mode` is on; its layer height is already the
    printer's minimum; or Bambu Studio would ignore the heights, for example
    because the first layer height is outside the nozzle's limits.

#### Keeping a slope

**Set the slope last.** Bambu Studio silently goes back to even layers when the
object's height, the first layer height or the nozzle's limits no longer match
the stored heights. `plate drop-to-bed`, both `auto-orient` commands, `config`
and `object set-filament` can cause that. A new `layer_height` doesn't: the
stored heights stay, so the lower part keeps the old one.

- A command that does this still succeeds, with a note:
  `note: object 'tower': Bambu Studio will ignore its layer heights (the object's height changed); run object set-taper again`
- In `project apply`, a slope set by the same run makes the run fail instead
  (see [Manifest format](#manifest-format-project-apply)).
- `plate arrange` and `plate center` are safe.

**On the plate:**
- **Prime tower:** slicing fails if two objects have different layers at the
  same height. A slope that starts above the other objects is fine, and so is
  the same slope on objects of the same height.
- **Pauses and custom G-code:** `--layer` is refused on a plate with variable
  layer heights; use `--z`. Set the slope before adding them.
- **Tree supports:** with the organic style chosen, slicing fails. With the
  default style, a slope changes the supports from organic to hybrid trees.
- **`precise_z_height`** stretches the last five layers a little.
- **Height ranges** made in Bambu Studio no longer set the layer height of an
  object with a slope; their other settings still count.

### object remove-taper

```
bambu-cli object remove-taper <in.3mf> --name <name> [--output <out>]
```

Clears the variable layer heights of every object with that name, also ones
made in Bambu Studio.

- Exit 6: object not found.
- Text: `taper removed: <name>`, or `no variable layer heights on: <name>`
  (exit 0) if there were none.

### object split-to-parts

```
bambu-cli object split-to-parts <in.3mf> --name <name> [--output <out>]
```

Splits the **first** object with that name into one part per disconnected
piece of its mesh, as Bambu Studio's "Split to parts" does. It stays one
object. The new parts are named `<name>_1`, `<name>_2`, and so on.

- Exit 6: object not found.
- Exit 7: the object already has more than one part, isn't a model part, or
  its mesh is a single piece.
- Text: `split-to-parts: <name> -> <n> parts.`

### object merge-parts

```
bambu-cli object merge-parts <in.3mf> --name <name> --parts <p1,p2,...> --into <new>
                             [--filament <slot>] [--output <out>]
```

Merges the named parts of the **first** object with that name into one new
part called `--into`. In the object's list of parts, the new part takes the
place of the earliest of the merged parts.

- **Filament.** Without `--filament`, the parts must already share a slot;
  if they don't, the command exits 7.
- **Errors:**
  - 6: object or part not found.
  - 5: `--into` is already a part name.
  - 1: slot out of range.
  - 7: the parts can't be merged. That covers mixed slots without
    `--filament`, a part that isn't a model part, an empty mesh, or a part
    with its own settings other than its slot.
- Text: `merge-parts: <n> parts -> '<new>' in <name>.`

### object auto-orient

```
bambu-cli object auto-orient <in.3mf> --name <name> [--output <out>]
```

Picks a print orientation for every object with that name, using Bambu
Studio's auto-orient, then rests each on z=0 as `plate drop-to-bed` does.

- It doesn't centre the object; follow with `plate center` or
  `plate arrange`.
- It may turn a part upside down.
- Errors: 6 (not found), 7 (orientation failed).
- Text: `object auto-oriented: <name>`

## config

Print settings, at two levels:

- **Project**: no `--object`. Applies to the whole project.
- **Object**: `--object <name>`. An override for every object with that
  name. It wins over the project value for those objects only.

```
bambu-cli config set   <in.3mf> [--object <name>] --key <key> --value <value> [--output <out>]
bambu-cli config unset <in.3mf> [--object <name>] --key <key>                [--output <out>]
bambu-cli config list  <in.3mf> [--object <name>] [--changed-only]
```

Keys and values are Bambu Studio's own; `config list` on a project shows
them.

- **`set`**
  - Exit 4: unknown key, invalid value, or `different_settings_to_system`
    (the CLI maintains that key).
  - Exit 6: object not found.
  - A project-level `set` of a process (print) setting also marks it as
    changed from the system preset, as Bambu Studio does.
  - Text: `config set: project <key>=<value> -> <file>` or
    `config set: object '<name>' <key>=<value> -> <file>`
- **`unset`**
  - Removes the key: from the project, or from every object with that name
    that has it set.
  - Exit 4: unknown key. Exit 6: object not found, or the key isn't set
    there.
  - Unsetting a project key deletes it from the project file. That is
    rarely what you want; set the value you want instead.
- **Pause G-code keys.** While any plate holds a pause, a project-level
  `unset` of `machine_pause_gcode`, or a `set` of it to an empty value, is
  exit 7, naming the plate and the next step:

  ```
  cannot unset 'machine_pause_gcode': plate 1 ('P') has pause items; first remove the pauses (`plate remove-pause <in.3mf> --plate "P" --all`)
  ```

  The same goes for unsetting `template_custom_gcode` while any plate
  holds a template item (remove those in Bambu Studio). This also applies to the
  manifest's `config.set` and `config.unset`, single and batch.
- **`list`**
  - Text: one `key=value` per line, sorted by key.
    - Lists of numbers are joined with `,` (`cool_plate_temp=35,35,35,35`).
    - Lists of strings are joined with `;`, and items containing a space
      are double-quoted.
  - JSON `data`: `{"count": N, "entries": [{"key": "wall_loops", "value": "3"}, ...]}`
  - Without `--object`: every project setting. `--changed-only` keeps the
    keys that differ from Bambu Studio's built-in defaults. On a printer
    template that is hundreds of keys, not just the ones you set.
  - With `--object`: that object's own overrides, including `extruder` (its
    slot). With several same-named objects, the union of their overrides is
    listed. Exit 6 if no object has that name.

Useful project keys:
- `printable_area`: the bed corners, as `0x0,256x0,256x256,0x256`.
- `printable_height`
- `printer_settings_id`, `print_settings_id`, `filament_settings_id`
- `filament_colour`, `nozzle_diameter`

## Manifest format (`project apply`)

A UTF-8 JSON file:

```
{"version": 1, "operations": [
  {"op": "plate.rename", "from": "", "to": "Main"},
  {"op": "object.add", "plate": "Main", "stl": "parts/lid.stl", "name": "lid", "filament": 2},
  {"op": "config.set", "object": "lid", "values": {"wall_loops": "4", "sparse_infill_density": "30%"}},
  {"op": "plate.center", "plate": "Main"}
]}
```

**Top level:**
- `version` must be the integer `1`.
- `operations` is an array of at most 10,000 steps.
- Any other key is rejected.

**Steps:**
- Each step is an object with a non-empty string `op`, plus that op's
  fields.
- Unknown ops, unknown fields, missing required fields and wrong JSON types
  are all exit 1, reported with the step number.
- The ops do what the matching commands do, with the same errors.

| `op` | Required fields | Optional fields |
|---|---|---|
| `plate.add` | `name` | |
| `plate.remove` | `name` | |
| `plate.rename` | `from`, `to` | |
| `plate.center` | `plate` | |
| `plate.drop-to-bed` | `plate` | |
| `plate.arrange` | `plate` | |
| `plate.auto-orient` | `plate` | |
| `plate.lock`, `plate.unlock` | `plate` | |
| `plate.set-thumbnail` | `plate`, `file` | |
| `plate.add-pause` | `plate`, plus `layers` and/or `z` | |
| `plate.remove-pause` | `plate`, plus `layers` and/or `z`, **or** `"all": true` | |
| `plate.add-gcode` | `plate`, plus `layers` and/or `z`, plus `gcode` **or** `gcode_file` | |
| `plate.remove-gcode` | `plate`, plus `layers` and/or `z`, **or** `"all": true` | |
| `object.add` | `plate`, `stl` | `name`, `filament`, `count`, `translate`, `rotate`, `scale`, `taper` |
| `object.add-text` | `plate`, `text`, `thickness`, one of `font` / `font_file`, one of `size` / `cap_height` / `fit` | `at`, `rotate`, `mirror`, `align`, `valign`, `char_gap`, `line_gap`, `bold`, `italic`, `name`, `filament` |
| `object.remove` | `name` | |
| `object.set-filament` | `name`, `filament` | `part` |
| `object.set-taper` | `name`, `taper` | |
| `object.remove-taper` | `name` | |
| `object.auto-orient` | `name` | |
| `object.split-to-parts` | `name` | |
| `object.merge-parts` | `name`, `parts`, `into` | `filament` |
| `config.set` | `key` + `value`, **or** `values` | `object` |
| `config.unset` | `key`, **or** `keys` | `object` |

**Field types:**
- `name`, `from`, `to`, `plate`, `stl`, `file`, `object`, `part`, `into`,
  `key` and `value`: strings. `plate.set-thumbnail`'s `plate` must also be
  non-empty.
- `filament`: an integer, 1 or more. `count`: an integer, 1 or more.
- `parts`: a non-empty array of part-name strings.
- `values`: a non-empty object of key → **string** value. `"wall_loops": 3`
  is rejected; write `"3"`. `keys`: a non-empty array of strings.
- `translate` and `rotate`: an object with any of `x`, `y`, `z` as numbers.
  A missing axis is 0.
- `scale`: a number (uniform), or an object with any of `x`, `y`, `z`. A
  missing axis is 1.
- An empty `translate`, `rotate` or `scale` object counts as absent.
- `taper`: an object with `from` and any of `to`, `step`, `min`, all numbers,
  as the `--taper-*` options: `{"from": 20, "to": 27}`.
- In `object.add-text`:
  - `size`, `cap_height`, `thickness`, `rotate`, `char_gap` and `line_gap`:
    numbers. Here `rotate` is one number, the turn in degrees.
  - `at` is `[x, y]` and `fit` is `[W, H]`, arrays of two numbers.
  - `mirror`, `bold` and `italic`: `true` or `false`.
  - `text` is taken **as written**: JSON's own `\n` is the line break, and
    nothing more is unescaped.
- In the pause and custom G-code ops:
  - `plate` must be a non-empty string.
  - `layers`: a non-empty array of integers from 2 to 2147483647. `13.0`,
    `"13"` and `true` are rejected.
  - `z`: a non-empty array of finite numbers.
  - `all`: a boolean, the remove ops only. `"all": true` can't be combined
    with `layers` or `z`; `"all": false` counts as absent.
  - `gcode` and `gcode_file`: strings, `plate.add-gcode` only, exactly one
    of them. `gcode` is taken **as written**: JSON's own escapes (`\n`,
    `\t`, `\\`) already give every character, so unlike `--gcode` (and
    unlike `config.set`'s `value`) nothing more is unescaped. A relative
    `gcode_file` is resolved against the manifest's folder, as `stl` is.
  - Breaking any of these, or giving none of `layers`, `z` and `all`, is
    exit 1. The values themselves are checked as for the commands; a
    missing `gcode_file` is exit 2.
  - As for every op, these field errors come before the value checks.
    So a step with both `gcode` and `gcode_file` and a repeated layer
    reports the two text fields, where the command line reports the
    repeated layer first. Both are exit 1.

**Pause re-check:** after the last step, and before saving (on `--dry-run`
too), every pause that a `plate.add-pause` step of this run added and that
is still there is checked again against the final project: print sequence,
spiral mode, `machine_pause_gcode`, a printable object on the plate, on a
layer top with a regular grid (above the first layer's top without one),
and not above the top layer. Custom G-code that a `plate.add-gcode` step
added is checked the same way, without `machine_pause_gcode`. Its
failures name the step and `plate.add-gcode`; messages that name the item
call it `custom G-code`. A pause added while the plate had a regular
grid (by `layers` or by `z`) also fails if the plate has lost it since,
for instance through a raft or an object's own layer height: the object
layers have moved under the stored height (`... layer mapping changed
since the pause was added: raft_layers > 0; re-add it with --z`). That
catches a later step that made the pause useless, such as removing the
tall object or switching to by-object printing. A failure is exit 7, reported as a failure of the step
that added the pause, and nothing is written:

```
{"status":"error","code":"invalid_state","step":1,"op":"plate.add-pause","message":"step 1 (op 'plate.add-pause'): plate 'P' prints by object; pauses need print_sequence 'by layer' (re-checked after the last step)"}
```

- Pauses on a plate that a later step removed, and pauses a later
  `plate.remove-pause` took out, are not re-checked; likewise custom
  G-code that a later `plate.remove-gcode` took out.
- Pauses already in the input project are never re-checked.
- When several fail, the earliest add step is reported.

**Slope re-check:** at the same point, every slope that a step of this run set,
and that is still there, is compared with the final project. If the object's
height, its layer height, the first layer height or the printer's minimum
changed since, the run fails with exit 7, reported as a failure of the step that
set the slope, and nothing is written. Put slopes after the steps that change
these. Layer heights that were already in the input project only give a note.

**Slopes in the result:** `data.tapers` lists every slope of the run that is
still there, as `object set-taper` does, plus `"manifest_step"`, the 1-based step
that set it. Text mode prints `step 2: taper: ...` for each. Both also on
`--dry-run`.

**File paths:** a relative `stl`, `font_file`, `gcode_file` or `file` path is resolved against
the **manifest's folder**, not the current directory. An absolute path with forward slashes
works on every platform and needs no JSON escaping.

**Batch settings:** `values` and `keys` are applied one key at a time. On
failure the error names the key in `failing_key`, and the whole run still
writes nothing.

**Order:** steps run in the order written, against the project as the
earlier steps left it. Order matters for placement: see the guide's
"Order matters" section. Put `plate.set-thumbnail` after the plate's last
object step, or the picture is dropped.

## Coordinates and placement

- **Plate-local positions.** `--translate` and manifest `translate` are in mm
  from the plate's corner, the minimum of `printable_area`. `128,128` is the
  centre of a 256 × 256 mm bed. They are the same on every plate.
- **Where plates sit.** In the file, plates are laid out on a grid:
  - `ceil(sqrt(plate count))` columns;
  - plates 1.2 × the bed size apart;
  - plate 1 at the origin, and later rows going towards −Y.

  Error messages report this world position. For example, the third plate
  of three spans y = −307.2 to −51.2 on a 256 mm bed.
- **The grid moves when plates are added.** A plate's world position depends
  on the plate count. Add every plate before placing objects, or run a
  placement op on each plate afterwards. The guide explains this.
- **Which point is placed.** An object is placed by the centre of its
  bounding box, so the STL's own origin doesn't matter. Rotation and scale
  pivot about that centre.
  A text is the exception: it is placed by its anchor (see
  [object add-text](#object-add-text)).
- **Checking positions.** Only `object add-text` reports where its object
  sits. To check a
  saved file, read it; the guide's `check_positions()` does this.
