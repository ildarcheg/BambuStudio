# bambu-cli command reference

Every command, option, output and exit code of `bambu-cli`, for any project
that uses it. This page describes `bambu-cli 0.2.0`; each command's
behaviour was checked against that binary on 2026-12-04.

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
  `drop-to-bed`, `arrange`, `auto-orient`
- [object](#object): `add`, `list`, `remove`, `set-filament`,
  `split-to-parts`, `merge-parts`, `auto-orient`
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
| `--version` | Print `bambu-cli 0.2.0` and exit 0. |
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
  `"plate": ""` in a manifest.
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
  no `data`.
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
| 1 | `usage_error` | Bad command line, or a bad manifest: unknown op or field, wrong JSON type, unsupported version. Also a filament slot out of range, an unknown aux folder, or `--cover` given with `--cover-name`. |
| 2 | `file_not_found` | Input `.3mf`, manifest, STL or aux source file missing. |
| 3 | `parse_failure` | Input is not a readable `.3mf`, or the manifest is not valid JSON. |
| 4 | `bad_config` | Unknown setting key or invalid value, a system-managed key, a cover that isn't PNG/JPEG, an invalid aux name, or a field that can't be cleared. |
| 5 | `duplicate_name` | Plate name already used, or a merge target part name already used. Also an aux file name already used by different content without `--force`. |
| 6 | `unknown_reference` | Plate, object, part, aux entry or set key not found. |
| 7 | `invalid_state` | The operation can't apply in the current state: a plate that isn't empty, a mesh that won't split, parts that can't merge, an orientation failure. |
| 8 | `invariant_violation` | The saved file failed a post-write check; nothing was replaced. |
| 9 | `placement_failure` | A manually placed object is off the bed, or `plate arrange` can't fit the objects. |

## inspect

```
bambu-cli inspect <in.3mf>
```

Counts plates, objects and filament slots.

- Text: `plates: 1  objects: 1  filaments: 4`
- JSON `data`: `{"plate_count": 1, "object_count": 1, "filament_count": 4}`
- Each copy made by `--count` is a separate object and is counted.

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

The Project tab's model information.

```
bambu-cli project info show  <file.3mf>
bambu-cli project info set   <file.3mf> [-o <out>] [--title T] [--description D]
                                        [--license L] [--copyright C]
                                        [--cover <image> | --cover-name <name>]
bambu-cli project info clear <file.3mf> [-o <out>] --field <f1,f2,...>
```

- **`show`**
  - Prints `title`, `description`, `license`, `copyright`, `cover` and
    `origin`, one `field: value` per line, with `(empty)` for empty fields.
  - JSON `data` holds the same six keys as strings.
- **`set`** changes only the fields you pass.
  - `--description` is stored as given. Bambu Studio renders it as
    sanitised HTML (`<p>`, `<ul><li>`, `<b>` and similar). Write a literal
    `&` as `&amp;`.
  - `--cover <image>` copies a PNG or JPEG into Model Pictures under its own
    file name and makes it the cover. Any other format fails with exit 4,
    and a missing file also exits 4.
  - `--cover-name <name>` makes an image already in Model Pictures the cover.
    A name that isn't there exits 6.
  - Text: `applied info edits`
- **`clear`** empties fields.
  - Allowed: `title`, `description`, `license`, `copyright`, `cover`. Any
    other name exits 4. `origin` is read-only.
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
  errors exactly as a real run would, but never saves.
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
| `drop-to-bed` | Moves each object down or up until its lowest point is at z=0. XY is unchanged. | 6 | `plate dropped-to-bed: <name>` |
| `arrange` | Lays the plate's objects out without overlap, like Bambu Studio's per-plate Arrange button. It uses the project's bed shape, excluded areas and spacing settings, may rotate objects about Z, and keeps their height. | 6; 9: objects don't fit; 1: unusable bed shape | `plate arranged: <name>` |
| `auto-orient` | Picks an orientation for every object on the plate (as `object auto-orient` does), then rests each on the bed. It doesn't centre or arrange them. | 6; 7: orientation failed | `plate auto-oriented: <name>` |

`plate list` JSON `data`: `{"plate_count": N, "plates": ["", "Second", ...]}`.

An empty plate is a no-op for `center`, `drop-to-bed`, `arrange` and
`auto-orient`.

## object

### object add

```
bambu-cli object add <in.3mf> --plate <plate> --stl <file.stl>
                     [--name <name>] [--filament <slot>] [--count <n>]
                     [--translate x,y[,z]] [--rotate rx,ry[,rz]] [--scale s | sx,sy[,sz]]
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
- Errors: 2 (STL missing), 6 (plate not found), 1 (slot out of range,
  malformed vector), 9 (off the bed).
- Text: `object added: <name> -> <file>`

### object list

```
bambu-cli object list <in.3mf> [--plate <plate>]
```

Lists every object, copies included, in project order.

- Text: one `[<plate>] <name> (extruder=<slot>)` per line.
- JSON `data`: `{"object_count": N, "objects": [{"name": "cube", "plate": "Second", "extruder": 1}, ...]}`.
  `extruder` is the object's filament slot.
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
Studio's auto-orient, then rests each on z=0.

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
| `object.add` | `plate`, `stl` | `name`, `filament`, `count`, `translate`, `rotate`, `scale` |
| `object.remove` | `name` | |
| `object.set-filament` | `name`, `filament` | `part` |
| `object.auto-orient` | `name` | |
| `object.split-to-parts` | `name` | |
| `object.merge-parts` | `name`, `parts`, `into` | `filament` |
| `config.set` | `key` + `value`, **or** `values` | `object` |
| `config.unset` | `key`, **or** `keys` | `object` |

**Field types:**
- `name`, `from`, `to`, `plate`, `stl`, `object`, `part`, `into`, `key`
  and `value`: strings.
- `filament`: an integer, 1 or more. `count`: an integer, 1 or more.
- `parts`: a non-empty array of part-name strings.
- `values`: a non-empty object of key → **string** value. `"wall_loops": 3`
  is rejected; write `"3"`. `keys`: a non-empty array of strings.
- `translate` and `rotate`: an object with any of `x`, `y`, `z` as numbers.
  A missing axis is 0.
- `scale`: a number (uniform), or an object with any of `x`, `y`, `z`. A
  missing axis is 1.
- An empty `translate`, `rotate` or `scale` object counts as absent.

**STL paths:** a relative `stl` path is resolved against the **manifest's
folder**, not the current directory. An absolute path with forward slashes
works on every platform and needs no JSON escaping.

**Batch settings:** `values` and `keys` are applied one key at a time. On
failure the error names the key in `failing_key`, and the whole run still
writes nothing.

**Order:** steps run in the order written, against the project as the
earlier steps left it. Order matters for placement: see the guide's
"Order matters" section.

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
- **Checking positions.** No command reports where objects sit. To check a
  saved file, read it; the guide's `check_positions()` does this.
