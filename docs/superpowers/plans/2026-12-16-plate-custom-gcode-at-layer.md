# Plan: per-plate custom G-code at a layer (`plate add-gcode`) for bambu-cli

Date: 2026-12-16. Revision 2: one independent review, its findings folded in
(section 10).
Status: draft. Builds on the pause feature (`2026-12-11-plate-pause-at-layer.md`,
`bambu-cli 0.3.0`). "As add-pause" below means the behaviour docs/cli/reference.md
documents for 0.3.0, including the departures listed in that plan's status header.

Goal: let the user put their own G-code at the start of a chosen layer of a plate, as the
GUI's "Add custom G-code" on the layer slider does. The driving case: at a chosen height,
lower the bed 100 mm, pause, and on resume raise it back and carry on (section 7 has the
recipe). No upstream changes (CLAUDE.md rules): the item goes into
`Model::plates_custom_gcodes` through libslic3r's own load/store, exactly like a pause.

## 1. Format and slicer facts (verified 2026-12-16 against v02.09.02.62)

- Same map, same file (`Metadata/custom_gcode_per_layer.xml`) as pauses (pause plan
  section 1). The GUI writes a custom item as `{print_z, Custom, max(1, m_only_extruder),
  "", text}` (IMSlider.cpp:379). The CLI writes `{z, Custom, 1, "", text}`. In the XML,
  `type="4"` (CustomGCode.hpp:15-22).
- Exporter: the text goes into both `extra` and the informational `gcode` attribute
  (bbs_3mf.cpp:9488-9495). A custom item reads no config key, so `check_custom_gcode_keys`
  (io.cpp:314) and `required_key_for` (project_ops.cpp:827) need no change. Importer:
  `type` + `extra` (bbs_3mf.cpp:3913-3914).
- XML escaping: Boost's `encode_char_entities` (boost-1_84
  `property_tree/detail/xml_parser_utils.hpp:47-78`) escapes only `< > & " '` and writes
  everything else raw into the attribute, newlines and tabs included. `pt::read_xml` with
  default flags (bbs_3mf.cpp:3878) keeps them; rapidxml never normalizes attribute
  whitespace. So multi-line text round-trips through Bambu's own reader (checked in review:
  LF, CRLF, a tab, `< & " '` and CJK text survived two saves with the 0.3.0 binary byte for
  byte). Any other control character would also be written raw, producing XML that a
  conforming parser rejects.
- GUI editor limit: the slider's custom G-code editor is `char m_custom_gcode[1024]`
  (IMSlider.hpp:239). "Edit custom G-code" loads the tick's `extra` with `snprintf`
  (IMSlider.cpp:1191, 1332-1334) and OK writes the buffer back (IMSlider.cpp:1209). Text
  longer than 1023 bytes is silently truncated, possibly mid-character, as soon as a user
  edits it in Bambu Studio and presses OK.
- Slicer: `assign_custom_gcodes` treats a custom item exactly like a pause
  (`pause_or_custom_gcode`, ToolOrdering.cpp:3820): it applies whatever the plate's mode,
  with the same nearest-layer snapping and tie-to-upper. The lowest Z wins, items above the
  top are skipped, and only by-layer prints run it. One item per layer:
  `LayerTools::custom_gcode` is a single pointer (ToolOrdering.cpp:3829).
- Emission (GCode.cpp:4437-4451): a `;CUSTOM_GCODE` processor tag, then the text
  **verbatim**. There is no placeholder parsing, so `{layer_z}` reaches the printer as
  written. Only non-sequential prints emit it (GCode.cpp:5253-5256).
- Machine state when the text runs (GCode.cpp:5095-5257, 6374-6400): after `change_layer`,
  which retracts when `retract_when_changing_layer` is set and defers the Z lift to the new
  layer until the next travel, and after `layer_change_gcode` (no Bambu profile's
  `layer_change_gcode` moves Z). It runs before the skirt and before the layer's first
  travel. The nozzle is at the previous layer's height (plus any z-hop), over the point
  where the previous layer ended. Relative Z moves that sum to zero leave the writer's
  tracked position correct.
- Reserved tags: `validate_custom_gcode` (GCode.cpp:1911-1955) warns about processor tags
  (`;` followed by ` FEATURE: `, ` CHANGE_LAYER`, ` PAUSE_PRINTING`, ` CUSTOM_GCODE` and the
  rest of `GCodeProcessor::ReservedTags`, GCodeProcessor.cpp:50-73) in every G-code field
  except per-layer custom text, whose check is commented out ("BBS: no
  custom_gcode_per_print_z"). Such a line in the text would silently corrupt the preview
  and the time estimate. `GCodeProcessor::contains_reserved_tags` is a public static in
  libslic3r (GCodeProcessor.hpp:526), so the CLI can call it.
- Preview and printer metadata: the processor turns the `;CUSTOM_GCODE` tag into a
  custom-G-code marker (GCodeProcessor.cpp:3676-3681), so Studio's legend shows a custom
  item, not a pause. But `process_M400` records every `M400 U1` as a pause
  (GCodeProcessor.cpp:5866-5878). Those become `pause_printing` (GCodeProcessor.cpp:
  2896-2904), which sets the sliced plate's `pause_count` and pause list in slice_info
  (bbs_3mf.cpp:9200, 9377-9384). So the printer-facing metadata counts the recipe's pause.
- GUI difference: the slider's "Add custom G-code" silently replaces whatever tick is on
  that layer (IMSlider.cpp:377-379). The CLI refuses instead, as add-pause does.

## 2. Commands

```
bambu-cli plate add-gcode    <in.3mf> --plate <name> [--layer N[,N...]] [--z MM[,MM...]]
                             (--gcode <text> | --gcode-file <path>) [--output <out>]
bambu-cli plate remove-gcode <in.3mf> --plate <name>
                             ([--layer N[,N...]] [--z MM[,MM...]] | --all) [--output <out>]
```

Targets work as add-pause:
- `--layer N` is 1-based with N >= 2, and the text runs **before** layer N prints.
- `--z` is a layer-top height.
- Both may be given (union).
- Grid and non-grid modes, the 1e-6 storage rounding and the empty-`--plate` refusal are
  unchanged.

Every target on one call gets the same text.

`plate list-pauses` stays the one listing verb. It already lists every item type
(section 5).

Manifest ops:
- `plate.add-gcode`: `plate`; `layers` and/or `z` (parsed by `parse_pause_targets`); and
  exactly one of `gcode` (string) or `gcode_file` (string). A relative `gcode_file`
  resolves against the manifest's directory, as `object.add`'s `stl` does
  (`g_manifest_dir`, project_apply.cpp:351-354). Both or neither, or a non-string value ->
  ManifestFieldError (exit 1).
- `plate.remove-gcode`: `plate`, plus `layers` and/or `z`, or `"all": true`. Same shape
  rules as `plate.remove-pause`.

## 3. The G-code text

One resolver, `resolve_custom_gcode(source)`, used by the CLI and the manifest. It runs
after the shared usage checks (section 4), so both entry points report errors in the same
order.

1. **Source.**
   - `--gcode` is C-style unescaped with `Slic3r::unescape_string_cstyle`, the function
     `config set --value` already goes through (Config.cpp:137). `\n` is a newline and
     `\\` a backslash. Any other `\x` gives `x`, so `\t` is a plain `t`, not a tab (use a
     real tab or a file). `\r` gives a CR, which step 2 turns into LF. Real newlines
     (PowerShell's `` `n ``, bash's `$'...'`) pass through unchanged. A trailing lone `\`
     -> exit 1. (`config set` gives exit 4 for the same input, because there it's a config
     value. reference.md notes the difference.)
   - Manifest `gcode` is taken **verbatim**. JSON's own escapes (`\n`, `\t`, `\\`) already
     reach every character, and a second C-unescape would make a literal backslash need
     `\\\\`. This differs from `config.set`'s `value`, and reference.md says so.
   - `--gcode-file` and `gcode_file` are read verbatim (`boost::nowide::ifstream`, binary,
     per CLAUDE.md's UTF-8 rule), with no unescaping. At most 65537 bytes are read; a
     longer file -> exit 1 ("larger than 64 KiB": a whole sliced G-code file passed by
     mistake). A leading UTF-8 BOM is dropped. Missing or unreadable -> FileNotFoundError
     (exit 2), as for a missing STL.
2. **Normalize.** CRLF and lone CR become LF. Trailing whitespace (spaces, tabs, LFs) is
   removed, because the slicer appends a newline.
3. **Refuse** (std::invalid_argument, exit 1), first match wins:
   - empty or whitespace-only text;
   - invalid UTF-8, strictly: overlong forms, surrogates, code points above U+10FFFF, and
     U+FFFE / U+FFFF (not XML characters);
   - a C0 control character other than tab and LF;
   - more than 1023 bytes after normalization: the GUI editor's limit (section 1), so
     editing the item in Bambu Studio never truncates it. The section 7 recipe is 119
     bytes;
   - a line that starts with a processor-reserved tag, as
     `GCodeProcessor::contains_reserved_tags` finds them (up to 5 named in the message).
     Upstream only warns about these in other fields; the CLI refuses because nothing
     would show a warning. This checks the processor's markers, not the G-code.

Beyond that, the CLI doesn't check what the G-code does: it can't know the printer or the
intent. reference.md says so, and that placeholders are not expanded.

## 4. Validation, in check order

add-gcode follows add_pauses (pause plan section 4) except where noted:

1. **Usage (exit 1):** empty `--plate`; no `--layer`/`--z`; N < 2; a repeated N; a
   non-finite or <= 0 z; both or neither of `--gcode`/`--gcode-file`, judged by presence
   (CLI11 `count()`), so `--gcode ""` reaches the empty-text check rather than "neither".
   Then the text is resolved (section 3): a file error is exit 2, a text error exit 1.
2. **Plate lookup (exit 6).** Then the grid-dependent usage checks (exit 1): an off-grid z,
   a z at the first-layer top, two targets in one window.
3. **State guards (exit 7):** by-object print sequence; spiral vase; no printable instance.
   **No `machine_pause_gcode` check**, because a custom item needs no config key.
4. **Grid guards, `--layer` only (exit 7, "use --z").**
5. **Top layer (exit 7).**
6. **Conflicts with existing items**, same windows. An existing custom item ->
   DuplicateNameError (exit 5). Any other type, pauses included -> InvalidStateError
   (exit 7, "one item per layer"). add-pause already refuses a layer holding a custom item
   (exit 7); that stays.

Write: as add_pauses. A new map entry's mode comes from the `filament_diameter` count; the
gcodes are stable-sorted.

remove-gcode: as remove_pauses, but matches custom items only.
- No state checks.
- `--layer` in non-grid mode -> exit 7.
- A target that matches nothing -> exit 6 ("no custom G-code at ...").
- `--all` on a plate with none succeeds as a no-op.
- The map entry is erased when it becomes empty.

## 5. Output

- **add-gcode.** Text: `custom G-code added to plate 'P': layer 50 (z 10) -> out.3mf`.
  JSON `data`: `{"plate": "P", "custom_gcodes": [{"layer": 50, "z": 10.0}],
  "line_count": 10}` (the section 7 recipe is 10 lines). `layer` is null in non-grid
  mode, as for pauses.
- **remove-gcode.** Text: `custom G-code removed from plate 'P': layer 50 (z 10) ->
  out.3mf`, or `no custom G-code on plate 'P'`. JSON `data`: `{"plate": "P",
  "removed": [...]}`.
- **list-pauses.**
  - JSON: custom items gain `"gcode": "<text>"`, the text as stored. A GUI-made or
    hand-edited item can hold any bytes, so invalid UTF-8 sequences are replaced with
    U+FFFD for this field. Otherwise nlohmann's `dump()` throws (json_output.cpp:15) and
    the whole listing fails with exit 3.
  - Text: a custom item's line ends with its first line, quoted and escaped as a JSON
    string, plus ` (+K more lines)` when there are more. Lines split at LF, CRLF or CR;
    trailing line breaks don't count. This also applies to custom items made in the GUI.
  - Nothing else in list-pauses or `inspect` changes, so 0.3.0 JSON parsers keep working.

## 6. Code changes

project_ops (the pause section, project_ops.cpp:1277-1894):
- Parameterize the shared core by item type instead of copying it:
  - `check_pause_state(c)` takes the type and checks `machine_pause_gcode` only for
    PausePrint.
  - Extract `add_layer_items(state, plate, layers, zs, type, text_source)` from
    add_pauses. It runs the section 4 usage checks, then resolves the text (Custom only),
    then the rest. Also extract `remove_layer_items(..., CG::Type)` from remove_pauses.
  - Messages take a noun ("pause" / "custom G-code").
  - add_pauses and remove_pauses become thin wrappers. Their behaviour and messages don't
    change, and the step 1 characterization tests prove it.
- `check_pause_z(state, idx, z)` becomes `check_layer_item_z(state, idx, z, type)`;
  `check_pause_z` stays as a wrapper.
- New, declared in project_ops.hpp:
  - `add_custom_gcodes(state, plate, layers, zs, const CustomGCodeSource&)`, where
    `CustomGCodeSource` holds an optional inline text, an optional file path and whether
    to C-unescape the inline text;
  - `remove_custom_gcodes`;
  - `resolve_custom_gcode`.
  `ListedPlateItem` gains `gcode` (custom items only).

project apply:
- `parse_pause_targets` takes the noun for its range message, which now says "the pause
  fires before layer N" (project_apply.cpp:140).
- `AddedPause` (project_state.hpp:21) gains `Slic3r::CustomGCode::Type type =
  PausePrint`.
- `recheck_added_pauses` matches on the entry's type and calls `check_layer_item_z` with
  it. The grid-mode blocker message names the type.
- `AddedPauseRecheckError` carries the op derived from the entry's type. Today `op()`
  always returns `ADD_PAUSE_OP` (project_apply_internal.hpp:62), and `run_apply` prints it
  in the envelope (project_apply.cpp:675-677). Without this change, a custom item that
  fails the re-check would be blamed on `plate.add-pause`.
- `plate.remove-pause` and `plate.remove-gcode` untrack only entries of their own type.
  This is defensive: a pause and a custom item can't share a z within 1e-6 through ops,
  so no op sequence can tell the difference.
- The names stay (`AddedPause`, `added_pauses`): renaming would touch every pause test
  without changing behaviour.
- `remove_plate` needs nothing. It already drops every tracked entry for the plate and
  re-keys the whole map (project_ops.cpp:88-120).

commands/plate.cpp: two subcommands next to the pause ones. Both-or-neither of
`--gcode`/`--gcode-file` is checked inside the mutator, not with CLI11 `excludes`. CLI11
errors already get the JSON envelope (main.cpp:121-136), but they would fire before the
other usage checks, breaking the section 4 order that the manifest also follows.

## 7. Guide recipe: lower the bed during a pause

Goes in 3mf-from-stl-guide.md:

```
; bed-drop.gcode: lower the bed 100 mm, pause, raise it back
G91
G1 Z100 F600
G90
M83
M400 U1
G91
G1 Z-100 F600
G90
M83
```

`bambu-cli plate add-gcode in.3mf --plate P --layer 50 --gcode-file bed-drop.gcode`

The recipe documents:
- **Why relative moves (G91).** The text isn't placeholder-processed, and the nozzle is at
  the previous layer's height, not `layer_z`. A +100/-100 pair returns to exactly where it
  was. `G90` then `M83` restores Bambu's absolute XYZ and relative E, as Bambu's own A1
  mini end G-code does after its `G91`.
- **Headroom, and what happens without it.**
  - The block runs at about the item's z (the previous layer's top plus any z-hop).
    `list-pauses` shows the item's z, and `config list` shows the project's
    `printable_height`: 250 on most Bambu printers, 256 on the A1, 180 on the A1 mini.
    Keep z + drop + a few mm under it.
  - Past the end of travel, the firmware clamps the move or faults. After a clamp,
    `G1 Z-100` comes back lower than it left and drives the print into the nozzle.
  - The text can't guard itself, because placeholders aren't expanded. Bambu's own end
    G-code wraps the same drop in `{if (max_layer_z + 100.0) < 250}`. For a tall print,
    use a smaller drop, the same number in both lines.
- **Don't move Z from the printer's screen during the pause.** The return move is
  relative, so any manual Z jog shifts every later layer.
- **A1 and A1 mini.** Z+ raises the gantry instead of lowering the bed, giving the same
  clearance.
- **Inserted parts.** Anything inserted during the pause must stay below the print's top
  surface, because the return move goes back to the same height.
- **How it shows up.** Studio's preview marks the layer as custom G-code. The printer and
  the sliced file's plate info count the `M400 U1` as a pause (section 1).
- **One item per layer.** The pause is inside the text, so don't also add-pause that
  layer.

## 8. Implementation steps

1. **Pin current behaviour, then refactor.**
   - Add characterization tests that pin the exact text and exit code of every message
     from add_pauses, remove_pauses, check_pause_z, check_pause_state and
     parse_pause_targets. Today's pause tests mostly assert substrings
     (test_plate_pauses.cpp:174-176, 222, 313).
   - Refactor (section 6) with no behaviour change. The full suite, the new pins
     included, stays green.
2. `resolve_custom_gcode` and the file reader, with unit tests.
3. `add_custom_gcodes` and `remove_custom_gcodes`; the subcommands.
4. Manifest ops; typed tracking, re-check and re-check op.
5. The list-pauses `gcode` field and text suffix.
6. Tests, registered in tests/cli/CMakeLists.txt, injecting into `plates_custom_gcodes` as
   the pause tests do. No new binary fixture.
   - **unit:**
     - each validation row, in order, including `--gcode ""` -> the empty-text error;
     - a project without `machine_pause_gcode`: add-gcode and save succeed, while
       add-pause in the same project is still exit 7;
     - conflicts both ways: custom on a pause layer -> 7, pause on a custom layer -> 7,
       custom on custom -> 5;
     - remove-gcode leaves a pause in the same window alone;
     - text:
       - each escape, and `\t` giving `t`;
       - a trailing lone `\`;
       - CRLF and CR, the BOM, trailing whitespace;
       - a tab kept;
       - a control character;
       - each invalid UTF-8 class, U+FFFE;
       - the 1023/1024-byte boundary;
       - a file over 64 KiB;
       - a reserved tag (`; CHANGE_LAYER`, `; FEATURE: x`) refused, while the recipe's
         own comment line passes.
   - **roundtrip:** multi-line text with `<`, `&`, `"`, `'`, a tab and a non-ASCII comment
     survives save and reload byte for byte. GUI-style pause, template and color-change
     items next to it are untouched.
   - **e2e:**
     - exit codes and `--json` shapes for both verbs;
     - `--gcode-file` with a non-ASCII path;
     - both/neither text options;
     - the list-pauses `gcode` field and text suffix, including a GUI-style item with
       CRLF line ends and one with invalid UTF-8 (listing succeeds, U+FFFD in JSON).
   - **manifest:**
     - `gcode` taken verbatim; `gcode_file` relative to the manifest directory, also in
       a non-ASCII directory;
     - both/neither and a non-string `gcode` -> 1; a missing `gcode_file` -> 2, with
       step and op;
     - add-gcode then `config.set print_sequence "by object"` -> exit 7 with nothing
       written, also under `--dry-run`, and the envelope names `op 'plate.add-gcode'`
       and the add step;
     - remove-gcode untracks its item.
7. Docs:
   - reference.md:
     - the verbs and the manifest ops, with exit-code rows 1, 2, 5, 6 and 7;
     - the list-pauses fields;
     - the text rules: `\t`, manifest `gcode` verbatim versus `config.set`, and a
       trailing `\` giving exit 1 versus `config set`'s exit 4;
     - line 4 (the version), and line 472, which says items other than pauses come from
       Bambu Studio;
   - 3mf-from-stl-guide.md: the section 7 recipe;
   - manual-test.md: Step 26, the section 8 step 9 checks;
   - open-items.md: orca-cli parity pending;
   - a status.md entry.
8. Bump to `bambu-cli 0.4.0` (src/cli/main.cpp:86). Build `bambu-cli` and `cli_tests` in
   build_v20902, grep the link output for LNK4088, and run the suite.
9. **GUI sign-off** in Bambu Studio 02.09.02.62 (manual-test.md Step 26). In the same
   session, run 0.3.0's open checks B and C from Step 25 (open-items.md:40-47). Open a
   CLI-made file, then check that:
   - the slider shows a custom tick at the intended layer, carrying the text;
   - "Edit custom G-code" on it shows the full text;
   - after slicing, the exported G-code has `;CUSTOM_GCODE` and the text at the start of
     that layer, after the layer change;
   - the Z +/-100 travel adds no layers to the preview slider;
   - the plate's `pause_count` in the sliced file's slice_info is 1;
   - a GUI Save As writes XML that diffs clean against the CLI's.
10. **Printer test of the recipe** (the owner, on hardware). Run a small print with the
    item a few layers up. Confirm that the bed drops 100 mm, the printer waits, Resume
    raises it back, and the next layer shows no shift. This is the one unverified piece:
    whether the firmware moves anything on its own during an `M400 U1` pause.
11. **macOS:** build and run the suite (still pending for 0.3.0 too).
12. **Deploy** after steps 9 and 10. Copy bambu-cli-bin to bambu-cli-bin.0.3.0, install
    0.4.0, update CLAUDE.md's deploy paragraph, and add a status.md entry.

## 9. Design decisions

- **A generic verb plus a guide recipe, not `add-pause --lower-bed MM`.** The motion is
  printer-specific and the CLI shouldn't own it; a convenience option can come later on top
  of this.
- **Verbatim text, as the slicer uses it.** No placeholder expansion and no G-code linting.
  The only content check is for the processor's own reserved markers, which would corrupt
  the preview.
- **A 1023-byte cap, the GUI editor's limit**, rather than a larger one, so Bambu Studio
  never truncates a CLI-made item.
- **Manifest `gcode` verbatim, `--gcode` C-unescaped.** A shell needs the escapes to carry
  newlines; JSON already has its own.
- **Refuse rather than replace an occupied layer** (the GUI replaces), so a script never
  loses an item silently.
- **N >= 2, as for pauses.** "Before layer 1" is right after the start G-code, which the
  printer profile owns.
- **`list-pauses` keeps its name** and lists custom items; no `list-gcodes` alias.
- **No Template items.** `template_custom_gcode` is one project-wide text, which per-layer
  custom text already covers.
- **Cut:** a custom count in `inspect` (it changes text output a downstream consumer may
  parse, for little value), and renaming `AddedPause`.

## 10. Review log

Revision 2 (2026-12-16), after one independent review against the code. No blockers.
Changes:
- The re-check names the right op (section 6).
- The recipe states what happens without headroom, and warns against jogging Z (section 7).
- The cap is 1023 bytes, the GUI editor's limit, down from 64 KiB (sections 1, 3).
- The preview claim is corrected: the printer metadata counts the pause (sections 1, 7,
  step 9).
- Reserved processor tags are refused (sections 1, 3).
- Characterization tests come before the refactor (step 1).
- The check order is defined, along with the reason for the in-mutator text-option check
  (sections 3, 4, 6).
- Manifest `gcode` is taken verbatim, and the escape notes are fixed (section 3).
- list-pauses survives invalid UTF-8, and its quoting is defined (section 5).
- The UTF-8 rules are strict, the file read is bounded, and trailing whitespace is
  stripped (section 3).
- A vacuous untracking test is dropped, and missing tests are added (step 6).
- Docs and process (step 7, steps 9 and 11):
  - reference.md lines 4 and 472;
  - 0.3.0's open GUI checks are folded into step 9;
  - a macOS step;
  - `line_count` corrected to 10.

Implementation note (2026-12-16): the step 6 example `;CHANGE_LAYER` (no space) is not a
reserved tag. `GCodeProcessor::ReservedTags` start with a space (`" CHANGE_LAYER"`), and
the processor only matches a line that starts with `;` followed by the tag, so
`;CHANGE_LAYER` and ` ; CHANGE_LAYER` (indented) are harmless and pass. The tests use
`; CHANGE_LAYER`, and pin that the other two pass.

Review of the implementation (2026-12-16, independent subagent on `262112ba5`). It
found no code bugs and three real problems, fixed in the follow-up commit:
- **Section 1 "Emission ... verbatim" was wrong.** Every layer's G-code, the custom
  block included, passes through `GCodeEditor` (GCodeEditor.cpp `parse_layer_gcode` /
  `write_layer_gcode`). It reads every `G0`-`G3` line as an absolute move, removes an F
  word that repeats the feedrate already set, and drops the whole line when its
  absolute-read length is 0 (write_layer_gcode, ~lines 619-626). So the section 7
  recipe's `G1 Z100 F600` would vanish whenever the nozzle sits at Z 100 with F600 set,
  and `G1 Z-100` would then drive the print into the nozzle. The recipe now sets the
  feedrate on its own line (`G1 F600`) and its moves carry no F; a move without F is
  never touched. The CLI refuses a `G0`-`G3` line with an X/Y/Z word and an F word
  after `G91` (exit 1).
- **The marker check was narrower than "the processor's tags".** It also refuses
  `CustomTags`, `; Z_HEIGHT:`, the object-label and PA-calibration markers,
  `;V<G/M/T code>` lines (which the processor runs as commands: `;VM400 U1` counts a
  pause the printer never makes) and GCodeEditor's own markers (`;_...`,
  `; OBJECT_ID: `, `; COOLING_NODE: `, `; Slow Down Start/End`, and the markers it finds
  anywhere in a line). The message now says "lines Bambu Studio's slicer reads as its own
  markers or commands".
- **reference.md overstated the re-check message** ("says custom G-code"): the top-layer
  and no-printable-instance messages don't name the item type. Reworded.
- Smaller: a UTF-16 `--gcode-file` is refused with "save it as UTF-8"; a folder is exit 2
  (it read as empty on POSIX); a real typed-untracking test (a file-held pause beside a
  tracked custom item); Step 26's G-code search window widened.
- Section 4's check order holds for the command line. In a manifest, field errors
  (both or neither of `gcode` / `gcode_file`) come before value errors such as a
  repeated layer, as for every op; both are exit 1. Documented rather than changed.
