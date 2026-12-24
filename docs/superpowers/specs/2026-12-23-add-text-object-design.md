# `object add-text`: a native, editable text object (design, 2026-12-23)

Status: approved by the owner on 2026-12-23. Plan:
`docs/superpowers/plans/2026-12-23-add-text-object.md`. The results of the
throwaway spike are in "What the spike proved".

## Why

The owner sells flat lace envelopes printed onto tulle. Each has an open oval
in the middle for a name. Their scripts already fill a project from a template
with `project init` / `object add` / `config set`. Now they must also put
"John & Mary" into the oval, so that:

1. the project slices and prints as it is, and
2. a **buyer** can open the 3MF in Bambu Studio, click the name, type another
   one, and get it in the same place, at the same size, turned and mirrored
   the same way.

An STL of the letters fails point 2. The letters are 0.8 mm high (4 layers),
stand free in the oval, are mirrored (the first layer is the outside of the
envelope) and are turned 45° (the sheet lies diagonally on the bed).

## Goals

- One command, and one manifest op, that add the same kind of object the
  "Text shape" tool makes when nothing is selected.
- The scripts can measure a text without writing a file, to choose its size.
- Every other verb leaves the text editable, or refuses.

## Not goals

Text on curved surfaces, text cut into or raised on another object, one object
per letter, colours per letter, SVG. Editing an existing text with the CLI
(remove it and add it again).

## Anti-goals

- A file that looks right but breaks at the buyer's first click.
- A font or glyph replaced without saying so.
- Upstream code changed, or the GUI linked.

## What the spike proved

Source read at `v02.09.02.62`. The program tested was the owner's installed
Bambu Studio `02.09.02.65`.

| Question | Result |
|---|---|
| Does a mirrored text at 45° survive retyping, saving, reopening, dragging, turning to 30° and back? | Yes, done by hand in Bambu Studio. |
| Are our letters the same as the program's? | Yes. For "Jo & Al", Segoe Script, size 11, retyped and saved by Bambu Studio: 1316 points in both, largest distance 0.000000 mm. |
| Does it slice? | Yes, headless with 2.9.2.65: letters in all 4 layers beside an envelope with an oval, no error or warning. |
| Do `&`, `"`, `<`, accents and a line break survive? | Yes, through our save and load. |
| What if the buyer lacks the font? | The owner saw no warning. By the source, the tool falls back to another font and the letters change at the first edit. |

### The mirror trap (not in the original request)

The tool splits the object's matrix into rotation, scale and mirror with
`Geometry::Transformation::get_scaling_factor()` / `get_mirror()`. These use
Eigen's `computeRotationScaling`, an SVD that puts the reflection on the axis
with the **largest** singular value. In an exact mirror all three are 1, so the
axis is picked by rounding noise.

With matrices rounded to 9 digits, as the 3MF stores them, a replay of the
tool's maths over 3601 angles (0.1° steps) gave:

| Mirrored axis scaled by | Wrong after open or retype | Wrong after rotate or undo |
|---|---|---|
| 1 (exact mirror) | 1810 | 1772 |
| 1.00001 | 0 | 0 |

Confirmed in the program: a file with an exact mirror at 40° changed its size
and orientation as soon as the owner opened the text; the 1.00001 file held.

**Rule:** a mirrored text gets the matrix `T · Rz(angle) · diag(-1.00001, 1, 1)`.
The error is under 0.001 mm across a 100 mm name. An unmirrored text needs no
such step and gets a plain rotation.

### What it does not prove

- The comparison covers one centred, regular line without gaps. Two lines,
  other alignments, gaps, bold and italic are checked by the fixtures below
  (done 2026-12-24, all identical).
- The buyer's program version matters. Slicing works anywhere, but editing is
  the job of the buyer's own Text tool (read at the release tags, not run):

| Buyer has | Editing a name we made |
|---|---|
| 2.9.1.70 or later | Works as designed. |
| 2.8.4.x | Retyping works. Turning the text in the Text tool drops the mirror. |
| 2.8.3.66 or earlier | The line is centred on its middle letter, so a new name sits off-centre: 0.3 to 4.6 mm over six sample names at size 11. The tool has no separate line layout, so two-line names come out wrong. |

  No file can fix the buyer's tool. The guide and the reference say that
  editing needs Bambu Studio 2.9 or later.

## Approaches

1. **libslic3r's glyph outlines plus our own copy of the tool's layout
   arithmetic (chosen).** About 100 lines to copy, proven identical by the
   spike. Cost: upstream can change the originals, so a port must compare them.
2. Link `libslic3r_gui` for the real functions. Pulls in wxWidgets and OpenGL
   and breaks the "GUI-free" rule.
3. Write `<text_info>` into the archive ourselves. Breaks the rule that every
   change goes through `load_bbs_3mf` / `store_bbs_3mf`.

The owner set the approach in the request; 2 and 3 are ruled out by
`CLAUDE.md`.

## The command

```
bambu-cli object add-text <in.3mf> --plate <plate> --text <text>
    (--font <face name> | --font-file <path>)
    (--size <mm> | --cap-height <mm> | --fit <W>x<H>)
    --thickness <mm>
    [--at x,y] [--rotate deg] [--mirror]
    [--align left|center|right] [--valign top|middle|bottom]
    [--char-gap mm] [--line-gap mm] [--bold] [--italic]
    [--name <name>] [--filament <slot>] [--dry-run] [--output <out.3mf>]
```

- `--text`: UTF-8. `\n` is a line break and `\\` a backslash; any other
  backslash stays as typed. Empty or blank-only text is refused.
- `--at`: plate-local mm, default the plate's middle. This is where the
  **anchor** goes, the point the alignment is measured from. It is not the
  middle of the bounding box: "John & Mary" at size 11 reaches 7.5 mm below
  the anchor and 3.8 mm above it. The bounding box in the output lets a script
  correct for that.
- `--rotate`: degrees, counter-clockwise from above, in −180..180.
  `--mirror` mirrors along the reading direction, before the turn.
- `--size`: Bambu Studio's font size.
  `--cap-height`: height of the outline of a capital H, in mm.
  `--fit WxH`: the largest size whose finished letters fit into W × H mm,
  measured along and across the reading direction, before the turn.
  The last two search on the finished letters (gaps and boldness don't scale
  with size) and round the size **down** to 0.01 mm.
- `--bold` equals the tool's **B** button (`boldness` = font ascent / 4), and
  `--italic` its **I** button (skew 0.2). There is no raw `--boldness`: when a
  text is opened, the tool resets a boldness above half the ascent of whatever
  font is active in the tool at that moment, which is not yet the text's own
  font (`load_init_text`, `check_boldness_skew_min_max`). `--bold` with Segoe
  Script stores 557.5. The limit is 852 while Courier New is active, but only
  110 with SimSun, and there the letters would turn thin at the first edit.
  So `--bold` prints a note about this, and JSON carries it in `"notes"`.
- `--char-gap`, `--line-gap`: mm, as in the tool. The line gap is stored in
  font units, and is refused below −0.9 × line height (the tool's own limit).
- `--name`: object and part name, default `Text`.
- Defaults otherwise as in the tool: centre, middle, no gaps, regular.

### Output

Text: `text added: <name> -> <file>`. JSON `data`, the same with and without
`--dry-run`:

```json
{
  "name": "Name", "plate": "Plate 01", "text": "John & Mary",
  "font": "Segoe Script", "font_installed": true,
  "size": 11.0, "cap_height": 9.0,
  "width": 80.52, "height": 11.29,
  "anchor": [128.0, 128.0],
  "bbox": {"min": [99.35, 95.92, 0.0], "max": [159.42, 155.33, 0.8]},
  "rotate": 45.0, "mirror": true, "dry_run": true
}
```

`width` and `height` are along and across the reading direction. `anchor` and
`bbox` are plate-local. `--dry-run` does everything except save. (The numbers
above illustrate the shape; `cap_height` was not measured in the spike.)

### Errors

| Exit | When |
|---|---|
| 1 | bad or conflicting options, blank text, a value out of range, bad filament slot |
| 2 | `--font-file` not found |
| 4 | font not installed; not a usable TrueType/OpenType file; a bold or italic file; a character the font lacks (the message names it) |
| 6 | unknown plate |
| 9 | the letters reach off the plate (checked on the finished, turned letters) |

## How it is stored

- One new object with one part and one instance, added to the plate the way
  `add_object_to_plate` does it (unique `loaded_id`, plate bookkeeping).
- The mesh keeps its own origin, the anchor, and is **not** mirrored. Never call
  `center_around_origin` on it.
- Turn and mirror are in the **instance** transformation, the part's is the
  identity, and `ensure_on_bed` puts the lowest point at z = 0.
- `TextInfo` as the tool writes it: font version `2.8` (`CUR_FONT_VERSION`),
  `m_surface_type = HORIZONAL`, embedded depth 0, `m_curr_font_idx = -1`,
  `m_rr.mesh_id = -1`, style name `Recommend`, `m_rotate_angle` = `--rotate`.
- The filament goes on the **object**, as for other objects. The tool stamps
  `extruder = 1` on the part, but a part's value beats the object's, so
  `object set-filament` would silently do nothing.
- The plate's old pictures are dropped by the existing rule, because the plate
  looks different.

## Fonts

- **Windows, `--font`:** ask GDI for the face at normal weight, exactly as the
  tool does, and read its data with `Emboss::create_font_file(HFONT)`. GDI
  silently substitutes a missing font (the spike asked for "No Such Font" and
  got Arial), so compare the face it returns with the one asked for, and refuse
  a difference.
- **macOS, `--font`:** refused with a message that points to `--font-file`.
  Looking fonts up by name there needs CoreText and can come later.
- **`--font-file`, both:** the face name comes from the file's name table
  (family name, English). Bold and italic files are refused: the tool loads
  the regular file by face name, so their letters would change at the first
  edit. `font_installed` says whether this PC has the face; on macOS it is
  `null`.
- In a font collection (`.ttc`) the tool always uses the first font. If that is
  not the face asked for, refuse.
- The tool's own fallback fonts are never used. A missing glyph is an error.

## Other verbs

- `object list`: text objects get `"text": {"text", "font", "size"}` in JSON
  and ` text="John & Mary" font="Segoe Script" size=11` in the text line, with
  line breaks shown as `\n`. Other objects are listed as before.
- `config set --object`, `object set-filament`, `object remove`,
  `plate drop-to-bed` and the rest work unchanged.
- `object split-to-parts` and `object merge-parts` refuse a text (exit 7),
  because they would turn it into a plain mesh.
- **Plate lock**, so that Arrange doesn't pull the name out of the oval:
  `plate lock` / `plate unlock --plate <name>`, stored in the format's own
  `locked` attribute (`PlateData::locked`, already loaded and saved). Bambu
  Studio's Arrange and Auto-orient skip a locked plate. In the CLI,
  `plate arrange`, `plate center` and `plate auto-orient` refuse one (exit 7),
  and `object auto-orient` refuses if any object of that name is on one.
  `plate list` JSON gets `"locked": [<plate names>]`.
- Manifest: `object.add-text`, `plate.lock`, `plate.unlock`. Fields are the
  option names with `_` for `-`; `at` is `[x, y]`, `fit` is `[W, H]`. The
  manifest's text is a JSON string, so its own escapes apply and `\n` is not
  translated a second time.

## Code layout

| File | Holds |
|---|---|
| `src/cli/text_layout.{hpp,cpp}` | The copied arithmetic: text + font + settings → mesh and measures. No project, no OS calls. |
| `src/cli/text_font.{hpp,cpp}` | Finding and checking a font. The only OS-specific part. |
| `src/cli/project_ops.{hpp,cpp}` | `add_text_object`, plate lock, the list and refusal changes. |
| `src/cli/commands/object.cpp`, `plate.cpp`, `project_apply.cpp` | Options, manifest ops, output. |

`docs/cli/porting.md` gets a "Copied from the GUI" list to compare at every
port: `calc_position_points`, `calc_line_align_shifts`,
`calc_position_points_by_lines`, `create_all_char_mesh`, `calc_project_tran`,
`get_sub_mesh_tran`, `calc_mesh_offset`, `CreateObjectTextJob`
(`EmbossJob.cpp`), `TextDataBase::create_shape`, `get_text_info`, the matrix
handling the replay test copies, `CUR_FONT_VERSION` (`GLGizmoText.*`), and
Eigen's `computeRotationScaling`.

## Tests

1. **Same as the program:** fixtures saved by Bambu Studio against ours: same
   `text_info` attributes, letters within 0.02 mm.
   - `mirrored_45.3mf`: "Jo & Al", mirrored, turned 45°. Already in
     `tests/cli/fixtures/text/`: the spike file, retyped and saved by the
     owner in 2.9.2.65, with the `DesignerUserId` blanked. A fresh one made by
     hand would risk the mirror trap.
   - `one_line.3mf` and `two_lines.3mf`: "John & Mary", upright, defaults.
   - `styled.3mf`: two lines, left aligned, both gaps set, bold and italic.
     (Not top aligned: the panel has no vertical alignment.)

   The owner makes the last three. The layout code can be written before they
   arrive, but the options they cover don't ship until they match. They use
   Segoe Script, so these tests run on Windows only and are skipped on the Mac.
   Blank the `DesignerUserId` in each before it is committed.
2. **Mirror trap:** the replay of the tool's open, retype, drag and rotate over
   all angles at stored precision. It must find the exact mirror bad and
   1.00001 good, so a port that changes either is noticed.
3. **Everything else** uses `--font-file` with a font from `resources/fonts`,
   so it runs on both machines: round trips, two lines, special characters,
   `--fit` / `--cap-height`, each error, `--dry-run` writing nothing, manifest
   parity, and every other verb keeping the text.
4. **By hand:** a new `docs/cli/manual-test.md` step with the file 1 procedure
   the owner has already run once, plus a text with a fractional size: the
   tool's size box shows whole numbers only, and retyping must keep 10.83.
   And a bold text, which must stay bold after retyping.

Docs to update: `reference.md` (including: arranging moves the text; the buyer
needs the font, and Bambu Studio 2.9 or later to edit), `3mf-from-stl-guide.md`, `manual-test.md`, `porting.md`,
`status.md`. Version 0.6.0. No push without the owner's word.

## Calls made here, for the owner to check

1. `--bold` replaces the requested `--boldness v` (see "The command").
2. `--fit` and `--cap-height` round the size down to 0.01 mm.
3. Fonts by name on Windows only for now.
4. The filament is stored on the object, not on the part.
5. Split and merge refuse a text.
6. Plate lock is included, and the CLI's arrange, center and auto-orient refuse
   a locked plate. Today they ignore the lock.
7. Editing is promised for Bambu Studio 2.9 or later only.

## Left to the builder

Names of internal functions, how the size search works, message wording, and
how tests are split across files.
