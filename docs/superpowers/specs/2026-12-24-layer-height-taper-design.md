# Layer height taper: thinner layers towards the top (design, 2026-12-24)

Status: approved by the owner on 2026-12-24, after an independent review (see
"Review" at the end). Plan:
`docs/superpowers/plans/2026-12-24-layer-height-taper.md`.

## Why

The owner adds STL files to plates with the CLI and wants the lower part of an
object printed at the normal layer height and the upper part with layers that
get slightly thinner, one after another. Their example: an object 30 mm high,
0.2 mm layers for the first 20 mm, then thinner and thinner, ending at 0.08 mm
at the top.

In the owner's words: "I do not want to provide a line height for each layer,
but I want to define slope of something that will allow to decrease layer height
slightly each layer starting particular height till it reaches particular
object height or min layer heigh 0.08mm."

Today the CLI cannot set variable layer heights. It keeps the ones a project
already has.

## Goals

- One option on `object add` is enough for the example: `--taper-from 20`.
- The same slope can be set on, or removed from, an object already in the
  project, and used in `project apply` manifests.
- The project slices in Bambu Studio with the layers the CLI reported. The one
  exception is a pointed or domed top, which can lose its last few layers in the
  slicer, as it does today.
- The slope is stored as Bambu Studio's own variable layer heights, so its
  Variable Layer Height panel can open, change or reset it.

## Not goals

- The panel's Adaptive and Smooth buttons.
- A free list of points, fixed bands, or a height for every layer.
- Layers that get thicker upwards, or several slopes in one object.
- Objects on a raft, and printers in `multi_nozzle_diameter_mode`. Both are
  refused.

## Anti-goals

- A project that looks right but prints with even layers because Bambu Studio
  dropped the slope. It does that without a warning (see "What was checked").
- Upstream code changed, or the GUI linked.

## Approaches

| Way | For | Against |
|---|---|---|
| **Slope (chosen)** | One number for the usual case. Fits any object height. | Only does slopes. |
| Heights at chosen points | More general. | The owner has to work out the end points for every part. |
| Fixed bands (Bambu Studio's height ranges) | Easy to read. | Jumps instead of a slope; a gradual change needs many bands. |
| A height for every layer | Full control. | The owner ruled it out. |

The owner picked the slope on 2026-12-24.

## The commands

```
bambu-cli object add <in.3mf> --plate <plate> --stl <file> ...
                     [--taper-from <mm> [--taper-to <mm>] [--taper-step <mm>] [--taper-min <mm>]]
bambu-cli object set-taper    <in.3mf> --name <name> --taper-from <mm>
                              [--taper-to <mm>] [--taper-step <mm>] [--taper-min <mm>] [--output <out>]
bambu-cli object remove-taper <in.3mf> --name <name> [--output <out>]
```

All heights are in mm above the bed. "The object's top" is its real highest
point, also when it is tilted.

| Option | Meaning | Default |
|---|---|---|
| `--taper-from` | Where thinning starts. | required |
| `--taper-to` | Where thinning ends. | the object's top |
| `--taper-step` | How much thinner each layer is than the one below. | worked out so that the thinnest layer is reached at `--taper-to` |
| `--taper-min` | The thinnest layer allowed. | the printer's minimum |

- Without `--taper-step` the slope is **fitted**: it reaches the minimum exactly
  at `--taper-to`.
- With `--taper-step`, thinning stops at the minimum or at `--taper-to`,
  whichever comes first.
- Above the end of the slope, layers keep the last height.
- `set-taper` works on every object with that name, as `set-filament` does, and
  each object gets a slope for its own height. It replaces variable layer
  heights the object already had, and says so in a note.
- `remove-taper` clears the object's variable layer heights, also ones drawn in
  Bambu Studio. On an object without any it succeeds and says so.

**Manifest.** `object.add` takes an optional `taper`; there are two new ops:

```json
{"op": "object.add", "plate": "Main", "stl": "tower.stl", "taper": {"from": 20}}
{"op": "object.set-taper", "name": "tower", "taper": {"from": 20, "to": 27, "step": 0.002, "min": 0.1}}
{"op": "object.remove-taper", "name": "tower"}
```

`taper` is an object; `from` is required, all values are numbers.

### Output

- Text, added to the normal success line:
  `taper: 172 layers; 0.2 mm up to z 20, then about 0.0017 mm thinner per layer up to z 30; the last layer is 0.08 mm`
- JSON `data.tapers`, one entry per object:
  `{"name": "tower", "from": 20.0, "to": 30.0, "layer_height": 0.2, "end_height": 0.08, "step": 0.0017, "layers": 172, "top": 30.0}`.
  `from` and `to` are the layer tops where thinning really starts and ends;
  `end_height` is the last printed layer, which `precise_z_height` can stretch.
- `project apply`: one such line per slope, starting with its step
  (`step 2: taper: ...`), and `data.tapers` with the same entries plus
  `"manifest_step": 2`. Also on `--dry-run`.
- `layers`, `end_height` and `top` come from the slicer's own layer function and
  count only layers that reach into the real object.
- `object list` shows any variable layer heights, whoever made them. Text:
  ` layer-heights=0.08-0.2 layers=172`, or ` layer-heights=ignored`. JSON:
  `"layer_heights": {"min": 0.08, "max": 0.2, "layers": 172, "applies": true}`;
  `layers` is `null` when `applies` is `false`. In `multi_nozzle_diameter_mode`
  both are `null`.

## How the slope is worked out

**Two heights.** For a tilted object the slicer doesn't use the real top. It
turns the object's box and takes the highest corner, which can be well above the
object. The design needs both:

- **Slicer height** `HS` = `bounding_box().max.z()`. Used only for
  `slicing_parameters` and for the last stored pair.
- **Real top** `T` = `ModelObject::get_max_z()` (model parts only, all
  instances). Used for everything the user sees or types: the default
  `--taper-to`, the range checks, and the reported layers.

For an upright object they are the same. A 30 mm cone turned 30 degrees has
`T` = 30.98 and `HS` = 35.98.

**Tolerances.** Heights above the bed are compared with 0.0001 mm of slack, as
for pauses. Layer heights and steps are compared with 0.000001 mm. Without this
the owner's own example fails: adding up 0.2 mm layers lands just below 20, and
the slope would start at 20.2.

**The rules.** `h0` is the object's own layer height (its override, or the
project's) and `min` the thinnest layer.

1. The first layer is the project's first layer height, always.
2. Layers of `h0` follow until the first layer top at or above `--taper-from`.
   That is the start `S`. So a start between two layer tops moves up to the
   next one, and nothing below `--taper-from` is thinned.
3. **Fitted slope** to `E` (`--taper-to` or `T`), with `L = E - S`: take the
   smallest `n >= 2` for which

   ```
   s = (L - n*min) / (n*(n-1)/2)      s >= 0      min + s*(n-1) <= h0
   ```

   The layers are `min + s*(n-1)`, ..., `min + s`, `min`. They end exactly at
   `E`, all steps are equal, and only the first drop from `h0` can differ.
4. **Given step:** each layer is `max(min, previous - step)`, until the height
   is `min` or a layer top reaches `--taper-to`.
5. The last height repeats up to `HS`. The object can end up to half a layer too
   high or too low, as with normal layers. A slope fitted to the top ends
   exactly on it.

**Stored form.** `ModelObject::layer_height_profile` is a list of (z, height)
pairs. The CLI writes `(0, first) (first, first)` and then two pairs per layer,
at its bottom and its top, both with that layer's height. The slicer
interpolates between pairs, so two equal pairs give the exact height.

**The last pair must be `(HS, last height)`.** The slicer drops the whole list
if its last z is more than 0.001 mm from `HS`, and layers rarely add up to `HS`.
So the last pair is pulled down when the last layer sticks out above `HS`, and a
pair is added when it falls short. The 3MF keeps 6 decimals, which is enough.

**From libslic3r, not copied:**

- `PrintObject::slicing_parameters`: limits, first layer, height. The CLI
  already uses it for pauses.
- `PrintObject::update_layer_height_profile`: would the slicer keep the heights?
  Pass a **copy** of the stored list; `false` means kept. With an empty list it
  always returns `true`, so the obvious call answers nothing.
- `generate_object_layers`: the reported layers. Pass the object's effective
  `precise_z_height`. When that is on, the slicer stretches the last five layers
  to end on the object's height, and the report must show it.

**Fresh heights.** `ModelObject::bounding_box()` is cached, and moving or
turning an instance doesn't clear the cache. `plate drop-to-bed`,
`plate auto-orient` and `object auto-orient` don't clear it either. They must
call `invalidate_bounding_box()` after changing an object, or the checks below
read the old height and miss a lost slope.

## Errors

| Exit | When |
|---|---|
| 1 | `--taper-to`, `--taper-step` or `--taper-min` without `--taper-from`; a value that isn't a finite number; `--taper-from` below 0 or not below the object's top; `--taper-to` not above `--taper-from` or above the object's top; `--taper-step` below 0.0001; `--taper-min` below the printer's minimum or not below the object's layer height; no even slope fits the length; no layer would get thinner. |
| 6 | No object with that name. |
| 7 | The object doesn't rest on the bed; it has a raft; `multi_nozzle_diameter_mode` is on; its layer height is already the printer's minimum; Bambu Studio would drop the heights for another reason, such as a first layer height outside the nozzle's limits. |

Messages name the value and the allowed range. Two need more:

- **No even slope fits.** The length from the start to the end is too short, or
  falls in a gap between two layer counts. With 0.2 mm layers and a 0.08 mm
  minimum, every length from 0.16 mm up works. With 0.12 mm layers there are
  gaps up to 0.32 mm, with 0.1 mm layers up to 0.64 mm. The message gives the
  real start and suggests a lower start, another end, or `--taper-step`.
- **No layer would get thinner.** The start moved up to a layer top at or past
  the end, for example `--taper-from 20.05 --taper-to 20.15 --taper-step 0.002`,
  which starts at 20.2. The same goes when the only thinner layers have their
  middle above the object's real top, because those are never printed. The
  message gives the real start.

**The bed rule.** `object add --translate x,y` without a `z` leaves the object
half sunk until `plate drop-to-bed`. That step changes the object's height above
the bed, and the slope is then lost. So a slope is refused unless the object
rests on the bed: `ModelObject::get_min_z()` (model parts only, all instances)
within 0.001 mm of 0. Don't use `bounding_box()` here; for a tilted object its
bottom is below the real one. The message gives the way out: add the object
without the slope, run `plate drop-to-bed`, then `object set-taper`, or place it
at the z where it rests, which the message names. Automatic placement always rests
on the bed, and `plate arrange` and `plate center` don't change heights.

**A fix this needs.** Today `plate drop-to-bed` and both `auto-orient` commands
also count modifiers and support blockers. A part resting on the bed with a
modifier that reaches 5 mm below it is lifted 5 mm into the air. Since the
message above sends people to that command, `instance_world_min_z` in
`src/cli/project_ops.cpp` must count model parts only, as Bambu Studio does.

## Keeping the slope

Bambu Studio ignores the stored heights when the object's height, the first
layer height or the nozzle's limits no longer match. In the CLI, these can do
that: `plate drop-to-bed`, `plate auto-orient`, `object auto-orient`,
`config set/unset` and `object set-filament`. A new `layer_height` is different:
the heights stay in force, so the lower part keeps the old one.

Both checks below compare the same facts about an object before and after: would
the slicer keep the heights, `HS`, `T`, the first layer height, `h0` and the
printer's minimum. Heights above the bed may differ by 0.001 mm, the slicer's
own limit; layer heights by 0.000001 mm. The slope is not worked out again for
this, because a rounding difference could then give another layer count and a
false alarm.

- **Single commands** still do what they were asked, and add a note when an
  object's heights stopped applying, or when its layer height changed under
  them: `note: object 'tower': Bambu Studio will now ignore its layer heights
  (the object's height changed); run object set-taper again`. In JSON the note
  goes in `data.notes`. The check is in the shared load/change/save wrapper, so
  every command gets it.
- **`project apply`:** after the last step, and on `--dry-run`, every slope this
  run set, on an object that still has it, is compared with the facts at the
  time it was set. A difference is exit 7, reported as a failure of the step
  that set the slope, and nothing is written. Pauses are re-checked at the same
  point today. Heights that were already in the input only get the note.

## What users must know (goes into the docs)

- **Prime tower.** On a plate with a prime tower, slicing fails if two objects
  have different layers at the same height. A slope that starts above the other
  objects is fine, and so is the same slope on objects of the same height.
- **Pauses and custom G-code.** `--layer` is refused on a plate with variable
  layer heights; use `--z`. Set the slope before adding pauses.
- **Tree supports.** With the organic style chosen, slicing fails. With the
  default style, a slope changes the supports from organic to hybrid trees
  without a message.
- **Precise Z height** stretches the last five layers a little, so the thinnest
  layer can come out thicker or thinner than asked.
- **Height ranges** made in Bambu Studio lose their layer heights on an object
  with a slope; their other settings still count. `set-taper` adds a note.

## What was checked

Source read at `v02.09.02.62`. Slicing used the owner's Bambu Studio
`02.09.02.65`, without its window, for an A1 with a 0.4 mm nozzle (limits 0.08
to 0.28 mm). The object is a 30 mm box unless stated. A script wrote the heights
into the files.

| Case | Result |
|---|---|
| `--taper-from 20` | 172 layers: 100 up to 20 mm, then 72 down to 0.08; top at 30.0. |
| `--taper-from 20 --taper-step 0.002 --taper-to 24` | 162 layers, ending at 0.154 mm; top at 30.05. |
| The same with `precise_z_height` on | 162 layers, the last five 0.143 mm; top at 30.0. |
| Two objects on a plate, one with a slope | Each kept its own layers. |
| Last stored pair at the top of the last layer (30.04) instead of `HS` | Slope lost: "Success", 150 even layers. |
| First layer height changed afterwards | Slope lost, the same way. |
| A sunk object dropped to the bed afterwards | Slope lost, the same way. |
| `layer_height` changed to 0.16 afterwards | The stored heights stayed: 0.2 below, then the slope. |
| Cone turned 30 degrees, slope fitted to `HS` | Thinnest printed layer 0.134 mm instead of 0.08. |
| The same cone, slope and last pair at `T` | Slope lost. |
| The same cone, slope to `T`, last pair at `HS` | Slope kept, down to 0.089 mm at 30.48; the cone's tip was too small to print. |
| Prime tower, same layers where both objects exist | Sliced. |
| Prime tower, different layers at the same height | Failed, code -51. The same plate without a tower sliced. |
| Tree supports, organic style | Failed, code -51. |
| Tree supports, default style | Sliced, with hybrid trees. |
| `config set` with 0.6.1 on a file with such heights | The heights were kept. |
| `plate drop-to-bed` with 0.6.1 on a part with a lower modifier | The part was lifted 5 mm off the bed. |

A script compared the rules above with a port of `generate_object_layers` and
the slicer's keep test on 12,000 random cases, upright and tilted. The rules
refused 293. In the other 11,707 no slope was dropped, every layer height
matched, and no start on a layer top moved up. Slopes fitted to the top ended
within 0.0001 mm of it.

**Not checked yet:** how the slope looks in the Variable Layer Height panel, and
whether dragging, Smooth and Reset work on it there; a print.

## Tests

- **Rules:** the owner's example, `to`, `step`, both, starts at 10, 15, 20, 25
  and 30 on a taller object, a start between layer tops, `from` 0, the shortest
  slope that fits, one in a gap, one that thins nothing, the last step cut at
  the minimum.
- **Last pair:** a last layer that sticks out above `HS` and one that falls
  short; the slicer keeps both.
- **Tilted objects:** a cone or sphere, by `--rotate` and by `auto-orient`. A
  box or an upright cylinder hides the problem.
- **Against libslic3r:** for a grid of heights and settings, the layers from
  `generate_object_layers` equal the planned ones; also with `precise_z_height`.
- **Every error** in the table, and that nothing is written.
- **Round trip:** save, load, same heights; two objects, only one with a slope;
  removing the object before it in the project.
- **Keeping the slope:** a note for each command listed above; the end check in
  `project apply`, also with `--dry-run`. One case must set a slope and then
  auto-orient in the same run, to catch a cached height.
- **Modifiers:** `drop-to-bed` and `auto-orient` leave a part with a lower
  modifier resting on the bed.
- **Bambu Studio:** slice the owner's example and a tilted cone, and compare the
  layers in the G-code. By hand: open it, look at the panel, drag, Smooth,
  Reset, save.

## Left to the builder

File layout (a new `src/cli/layer_taper.*` for the rules is the obvious one),
exact wording of messages, and how the end check stores what it needs. The
change ships as `bambu-cli 0.7.0`.

## Review

An independent agent read this design against the source on 2026-12-24 and
reported 11 findings. Each was checked again in the source, with a separate
script, or by slicing. All 11 held, and the design was changed for each:

| # | Finding | Checked by | Change |
|---|---|---|---|
| 1 | The last pair must be at the slicer's height. | slicing | "Stored form" |
| 2 | A tilted object has two heights. | source, slicing | "Two heights" |
| 3 | The object's height is cached and can be out of date. | source | "Fresh heights" |
| 4 | Modifiers count in `drop-to-bed`. | running 0.6.1 | "The bed rule" and the fix after it |
| 5 | Comparisons need a tolerance. | script | "Tolerances"; the end check no longer works the slope out again |
| 6 | `precise_z_height` was not covered. | source, slicing | "From libslic3r", docs |
| 7 | A slope that thins nothing was accepted. | script | new error |
| 8 | "Too short" was wrong for some lengths. | script | error reworded |
| 9 | The keep test must be called with a copy. | source | "From libslic3r" |
| 10 | `project apply` output was not described. | source | "Output" |
| 11 | Default tree supports change type. | source, slicing | docs |
