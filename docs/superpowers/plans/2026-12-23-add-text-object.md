# `object add-text` Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** `bambu-cli object add-text` adds a native Bambu Studio text object that a buyer can retype, mirrored and turned, plus the plate lock that keeps it in place.

**Architecture:** libslic3r supplies the glyph outlines (`Emboss::text2vshapes`), our own copy of the Text tool's layout arithmetic turns them into the tool's mesh, and `store_bbs_3mf` writes the `TextInfo`. Font lookup, layout and project mutation are three separate units; the verb and the manifest op are thin callers of one function.

**Tech Stack:** C++17, libslic3r, GDI (Windows only), CLI11, nlohmann::json, Catch2 v2.

**Spec:** `docs/superpowers/specs/2026-12-23-add-text-object-design.md`

## Global Constraints

- No upstream file changes, no `#include "slic3r/..."`. Build only `bambu-cli` and `cli_tests`, Release, `--parallel 2`, in `build_v20902`.
- All paths and texts are UTF-8. Never open a file with `std::ifstream` or `fopen`; use `boost::nowide::ifstream`.
- Mirrored instance matrix: `T · Rz(angle) · diag(-1.00001, 1, 1)`. Turn and mirror are in the instance, the part's transformation is the identity, the mesh is never centred or mirrored.
- `TextInfo`: version `"2.8"`, surface type `HORIZONAL`, embedded depth 0, font index −1, hit mesh −1, style name `Recommend`.
- Exit codes: 1 bad options or values; 2 font file not found; 4 font or glyph unusable; 6 unknown plate; 7 split, merge or a layout verb refused; 9 letters off the plate.
- Existing output must not change for projects without a text or a locked plate, except the added `locked` array in `plate list` JSON.
- Branch `feat/object-add-text`. Commit locally; never push. Version `0.6.0`.

## Review Focus

1. A truncated or non-font file passed to `--font-file`: exit 4, never a crash (stb_truetype does no bounds checks). → Task 1
2. A character with a glyph but no outline (no-break space, tab): refused, because the tool skips it and shifts every later letter. → Task 1
3. Windows line ends (`\r\n`) in a manifest text: treated as one line break, not as a missing glyph. → Task 2
4. A plate other than the first: `--at` and the reported box are plate-local, the stored position is world. → Task 3
5. A name containing `&`, `"`, `<` or accents in the text **and** in `--name`: survives save and reload. → Task 3

---

### Task 1: Fonts

**Files:**
- Create: `src/cli/text_font.hpp`, `src/cli/text_font.cpp`
- Modify: `src/cli/CMakeLists.txt` (core sources; link `gdi32` on Windows), `tests/cli/CMakeLists.txt` (new test file; definition `BAMBU_CLI_FONT_DIR="${CMAKE_SOURCE_DIR}/resources/fonts"`)
- Test: `tests/cli/unit/test_text_font.cpp`

**Interfaces (produces, namespace `bambu_cli`):**
```cpp
struct FaceNames {
    std::string              family;          // English family name (name ID 1)
    std::vector<std::string> all_families;    // every language
    std::string              style;           // name ID 2, e.g. "Regular", "Bold"
    bool                     regular = true;  // false for bold / italic / oblique files
};
// nullopt: not a complete TrueType/OpenType font (bad directory, a table outside the file, a required table missing)
std::optional<FaceNames> read_face_names(const std::vector<unsigned char>& data);

using FontFilePtr = std::shared_ptr<const Slic3r::Emboss::FontFile>;
struct LoadedFont {
    FontFilePtr         file;
    std::string         face;
    std::optional<bool> installed;   // nullopt: can't tell on this OS
};
LoadedFont load_installed_font(const std::string& face);
LoadedFont load_font_file(const std::string& path);
void       check_glyphs(const FontFilePtr& file, const std::string& text, const std::string& face);
```
Errors: `BadConfigError` (exit 4) everywhere, `FileNotFoundError` (exit 2) for a missing path.

- [ ] **Step 1: Write the failing tests** (`[unit][text_font]`)
  - `HarmonyOS_Sans_SC_Regular.ttf` → face `HarmonyOS Sans SC`, `regular`.
  - `HarmonyOS_Sans_SC_Bold.ttf` → `load_font_file` throws `BadConfigError` whose message contains `Bold`.
  - missing path → `FileNotFoundError`; a text file → `BadConfigError`; the first 2000, 100000 and `size - 1000` bytes of the regular font → `BadConfigError` each.
  - a copy of the font under a non-ASCII file name loads.
  - `check_glyphs`: `"Zoë & José\nMary"` passes; `"John ก"` throws with `U+0E01`; `"a\u00A0b"` throws with `U+00A0`; `"a\tb"` throws with `U+0009`; `"a😀"` throws with `U+1F600`.
  - Windows only: `Arial` loads, face `Arial`, `installed == true`; `arial` loads as `Arial`; `No Such Font` throws with `No Such Font`; `Arial Bold` throws.
  - not Windows: `load_installed_font("Arial")` throws a message containing `--font-file`.
- [ ] **Step 2: Build; expect a compile failure** (`text_font.hpp` missing).
- [ ] **Step 3: Implement.** `read_face_names` walks the sfnt directory of font 0 (follow `ttcf`), requires `cmap head hhea hmtx maxp name` plus `glyf`+`loca` or `CFF `, and checks every table against the file size. On Windows copy `wxFont`'s request: `CreateFontW`, weight `FW_NORMAL`, `DEFAULT_CHARSET`; accept only if `GetTextFaceW` returns the asked name (case-insensitive) and font 0 of the data has that family in any language; keep the name GDI returns. `check_glyphs` skips space and `\n`, and uses `Emboss::letter2glyph` (no value, or empty shape → refuse); code points above U+FFFF are always refused, because the tool works on 16-bit characters on Windows.
- [ ] **Step 4: Build, run `cli_tests "[text_font]"`; expect all pass.**
- [ ] **Step 5: Commit** `feat(cli): find and check fonts for text objects`.

### Task 2: Layout, size search, matrix

**Files:**
- Create: `src/cli/text_layout.hpp`, `src/cli/text_layout.cpp`
- Modify: both `CMakeLists.txt` (sources; definition `BAMBU_CLI_TEXT_FIXTURE_DIR="${CMAKE_SOURCE_DIR}/tests/cli/fixtures/text"`)
- Add: `tests/cli/fixtures/text/mirrored_45.3mf` (already there, user ID blanked)
- Test: `tests/cli/unit/test_text_layout.cpp`, `tests/cli/unit/test_text_edit_replay.cpp`

**Interfaces:**
- Consumes: `FontFilePtr`, `load_installed_font`, `load_font_file`.
- Produces:
```cpp
enum class TextHAlign { Left, Center, Right };
enum class TextVAlign { Top, Middle, Bottom };
struct TextStyle {
    double size_mm = 10, thickness_mm = 2, char_gap_mm = 0, line_gap_mm = 0;
    bool bold = false, italic = false;
    TextHAlign halign = TextHAlign::Center;
    TextVAlign valign = TextVAlign::Middle;
};
std::string normalize_text(const std::string& text);        // "\r\n" and "\r" -> "\n"
std::string unescape_text_option(const std::string& arg);   // "\n" -> newline, "\\" -> backslash, rest as typed
Slic3r::TextInfo make_text_info(const FontFilePtr&, const std::string& face, const std::string& text,
                                const TextStyle&, double rotate_deg);
Slic3r::TriangleMesh build_text_mesh(const FontFilePtr&, const Slic3r::TextInfo&);
double cap_height_mm(const FontFilePtr&, const std::string& face, const TextStyle&);
double size_for_cap_height(const FontFilePtr&, const std::string& face, const TextStyle&, double cap_mm);
double size_for_box(const FontFilePtr&, const std::string& face, const std::string& text,
                    const TextStyle&, double w_mm, double h_mm);
constexpr double TEXT_MIRROR_SCALE = 1.00001;
Slic3r::Geometry::Transformation text_instance_transformation(const Slic3r::Vec3d& at, double rotate_deg, bool mirror);
```

- [ ] **Step 1: Write the failing tests**
  - `[text_layout]` **same as the program** (Windows, skipped with `WARN` elsewhere): for every `*.3mf` in the fixture folder, for its text part: `make_text_info` rebuilt from its settings equals the stored one in every attribute the 3MF holds, and each vertex of `build_text_mesh` is within 0.02 mm of a stored one, both ways, with equal vertex and face counts. New files dropped into the folder are picked up without a code change. `REQUIRE` at least one file.
  - lowest z −0.015, height equals thickness, no open edges; two lines: the second line's letters are below the first's; left aligned: smallest x ≥ −0.5 × size and most of the text at x > 0; right aligned: mirrored statement.
  - `char_gap_mm` 1 widens a five-letter word by 4 ± 0.02 mm; `line_gap_mm` 3 moves two lines 3 ± 0.02 mm further apart; bold is wider and has `boldness == ascent / 4`; italic has skew 0.2.
  - `size_for_cap_height(9)`: result is a multiple of 0.01, its cap height ≤ 9, and the one 0.01 larger exceeds 9. Same statement for `size_for_box` with 60 × 20 and one and two lines. A box of 0.1 × 0.1 throws `std::invalid_argument`.
  - `normalize_text("a\r\nb\rc") == "a\nb\nc"`; `unescape_text_option("a\\nb\\\\n\\x") == "a\nb\\n\\x"`.
  - `[text_replay]` the replay of the tool's open / retype / drag / rewrite (ported from the spike, with the upstream function named above each step), matrices rounded to 9 digits, −180..180° in 0.1° steps: `text_instance_transformation(.., true)` moves no corner by more than 0.02 mm and keeps the size at every angle; the same matrix with scale 1 fails at more than 100 angles; unmirrored never fails.
- [ ] **Step 2: Build; expect a compile failure.**
- [ ] **Step 3: Implement.** Copy the arithmetic from `EmbossJob.cpp` (`calc_position_points`, `calc_line_align_shifts`, `calc_position_points_by_lines`, `create_all_char_mesh`, `calc_project_tran` with `SAFE_SURFACE_OFFSET` 0.015, `get_sub_mesh_tran`, `calc_mesh_offset`), naming the origin of each. Line gap in font units is `lround(mm * unit_per_em / size)`, absent when 0. The size searches bisect whole hundredths of a mm in 1.00..1000.00 with a **fresh glyph cache per size** (the cache key has no size in it).
- [ ] **Step 4: Build, run `cli_tests "[text_layout]"` and `"[text_replay]"`; expect all pass.**
- [ ] **Step 5: Commit** `feat(cli): lay out text as Bambu Studio's Text tool does`.

### Task 3: Adding the object

**Files:**
- Modify: `src/cli/project_ops.hpp`, `src/cli/project_ops.cpp`
- Test: `tests/cli/unit/test_add_text_object.cpp`, `tests/cli/roundtrip/test_text_object.cpp`

**Interfaces:**
- Consumes: Tasks 1 and 2.
- Produces:
```cpp
struct AddTextParams {
    std::string plate, text, font, font_file, name = "Text";
    enum class SizeBy { Size, CapHeight, Box } size_by = SizeBy::Size;
    double cap_height_mm = 0, box_w_mm = 0, box_h_mm = 0;   // for CapHeight / Box; Size uses style.size_mm
    TextStyle style;
    bool has_at = false; double at_x = 0, at_y = 0;          // plate-local
    double rotate_deg = 0; bool mirror = false; int filament = -1;
};
struct AddedText {
    std::string name, plate, text, face; std::optional<bool> font_installed;
    double size_mm, cap_height_mm, width_mm, height_mm;
    Slic3r::Vec2d anchor; Slic3r::BoundingBoxf3 bbox;        // plate-local
    double rotate_deg; bool mirror; std::vector<std::string> notes;
};
AddedText add_text_object(ProjectState& state, const AddTextParams& p);
```

- [ ] **Step 1: Write the failing tests**
  - unit, with `--font-file` HarmonyOS on `Plate 01 test`: one object, one part, `is_text()`; part transformation identity; mesh minimum z −0.015 (not centred); instance at (128, 128) turned 45° and mirrored as `text_instance_transformation` gives; world minimum z 0 ± 1e-6; object config has `extruder` only when a filament is given, part config has none; `set_object_filament(…, 2)` makes the part's `extruder_id()` 2.
  - unit: every refusal leaves the object count unchanged: blank text, unknown plate (`std::out_of_range`), both or neither of `font` / `font_file`, size 0.5 and 1001, thickness 0, rotate 181, char gap −21 and 201, line gap below −0.9 × line height, filament 99 (all `std::invalid_argument`), a size-200 text (`PlacementFailure`).
  - unit: on the second of two plates, `anchor` is (128, 128) and the instance offset is `plate_world_origin(2, 2, …)` + (128, 128).
  - unit: bold gives one entry in `notes`, regular none.
  - roundtrip: text ``Zoë "Z" & <J>\nJosé`` and the same characters in the name, mirrored, 45°: after save, load, save, load the text, face, size, angle, alignment, name, mesh vertex count and instance matrix (1e-6) are unchanged; so they are after `config_set`, `set_object_filament`, `plate_drop_to_bed`, `rename_plate` and adding a cube in between.
- [ ] **Step 2: Build; expect a compile failure.**
- [ ] **Step 3: Implement.** Validate everything before touching `state`. Factor the "largest loaded_id" loop of `add_object_to_plate` into a static helper and use it from both. The off-plate test uses the turned letters' real box with the same 0.001 margin.
- [ ] **Step 4: Build, run `"[add_text]"` and the existing `"[unit]"` and `"[roundtrip]"` tags; expect all pass.**
- [ ] **Step 5: Commit** `feat(cli): add native text objects to a plate`.

### Task 4: Verb, dry run, listing, manifest op

**Files:**
- Modify: `src/cli/commands/object.cpp`, `src/cli/commands/mutation_runner.hpp` (optional last parameter `bool save = true`), `src/cli/commands/project_apply.cpp`, `src/cli/project_ops.{hpp,cpp}` (`ListedObject` gains `std::optional<ListedText> text`, `struct ListedText { std::string text, font; double size; }`)
- Test: `tests/cli/e2e/test_object_add_text.cpp`, `tests/cli/unit/test_apply_add_text.cpp`

**Interfaces:** consumes `add_text_object`; option names, defaults and JSON fields exactly as in the spec's "The command" and "Output".

- [ ] **Step 1: Write the failing tests**
  - e2e: the full mirrored, 45° command exits 0 with `text added: Name -> <file>`; `--json` `data` has every field of the spec with the right values; `--dry-run` gives the same `data` apart from `dry_run`, and the input file's bytes are unchanged.
  - e2e: `--text 'John &\nMary'` stores two lines; `--fit 60x20` and `--cap-height 9` report a size whose `width`/`height`/`cap_height` respect the limit.
  - e2e exit codes: 1 for two size options, none, `--fit 60`, `--fit 60x`, `--at 1`, `--align top`, both font options; 2, 4, 6 and 9 as in the spec's table; each leaves the file unchanged.
  - e2e: `object list` shows `text="John &\nMary" font="HarmonyOS Sans SC" size=11`, JSON has `text`; a plain object has neither.
  - unit: manifest op `object.add-text` gives the same matrix, text and size as the direct call; a relative `font_file` resolves against the manifest's folder; `"text": "a\\nb"` in JSON source (backslash + n) stays a backslash and an n → exit 1 or 4 is **not** expected, the text is stored as typed; unknown field, wrong types, `at` with 1 or 3 numbers, `fit` with 1 → `ManifestFieldError`.
- [ ] **Step 2: Build; expect failures** (unknown subcommand / unknown op).
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Build, run `"[add_text]"`, `"[object_list]"`, `"[apply]"`; expect all pass.**
- [ ] **Step 5: Commit** `feat(cli): object add-text verb and manifest op`.

### Task 5: Refusals and plate lock

**Files:**
- Modify: `src/cli/project_ops.{hpp,cpp}`, `src/cli/commands/plate.cpp`, `src/cli/commands/project_apply.cpp`
- Test: `tests/cli/unit/test_plate_lock.cpp`, `tests/cli/e2e/test_plate_lock.cpp`

**Interfaces (produces):**
```cpp
OpResult plate_set_locked(ProjectState& state, const std::string& plate_name, bool locked);
std::vector<std::string> list_locked_plate_names(const ProjectState& state);
```

- [ ] **Step 1: Write the failing tests**
  - `split_object_to_parts` and `merge_object_parts` on a text part throw `InvalidStateError` and leave it a text.
  - on a locked plate `plate_center`, `plate_arrange`, `plate_auto_orient`, and `object_auto_orient` for a name with one copy there, throw `InvalidStateError` and move nothing; `plate_drop_to_bed`, `add_object_to_plate` and `add_text_object` still work; after unlocking all work.
  - the lock survives save and reload, and other plates stay unlocked.
  - e2e: `plate lock` / `plate unlock` exit 0 with `plate locked: <name>` / `plate unlocked: <name>`, 6 for an unknown plate; locking twice is fine; `plate list` JSON has `"locked":["…"]`, text output is unchanged; `plate arrange` on it exits 7 and names `plate unlock`.
  - manifest ops `plate.lock`, `plate.unlock` with field `plate`.
- [ ] **Step 2: Build; expect a compile failure.**
- [ ] **Step 3: Implement** with one static `require_unlocked(state, plate_name, verb)`.
- [ ] **Step 4: Build, run `"[plate_lock]"`, `"[split]"`, `"[merge]"`, `"[layout]"`; expect all pass.**
- [ ] **Step 5: Commit** `feat(cli): plate lock, and keep texts out of split and merge`.

### Task 6: Whole-program check, docs, version

**Files:**
- Modify: `src/cli/main.cpp` (`bambu-cli 0.6.0`), `docs/cli/reference.md`, `docs/cli/3mf-from-stl-guide.md`, `docs/cli/manual-test.md`, `docs/cli/porting.md`, `docs/cli/architecture.md`, `docs/cli/open-items.md`, `docs/cli/status.md`, `CLAUDE.md` (conventions; last green count)

- [ ] **Step 1: Full suite**, split into parallel processes with their own `TEMP`; no `LNK4088` in the `cli_tests` link output. Expected: all green, more than 652 cases.
- [ ] **Step 2: Slice** a project made only with the new CLI (an envelope STL with an oval, the name mirrored at 45°, two lines) headless with the installed Bambu Studio: exit 0, letters in all four layers.
- [ ] **Step 3: Docs.** Reference: the command, output, errors, `plate lock`, manifest ops, "arranging moves the text", "the buyer needs the font and Bambu Studio 2.9 or later". Guide: an envelope recipe with `--dry-run`. Manual test step 28: the file 1 procedure, a size of 10.83, a bold text, and "drag, then retype". Porting: the "Copied from the GUI" list. Open items: the three fixtures the owner still makes, and which options wait for them; `--font` on macOS. Status: one dated entry.
- [ ] **Step 4: Commit** `docs(cli): object add-text and plate lock (bambu-cli 0.6.0)`.
