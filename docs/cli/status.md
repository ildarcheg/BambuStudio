# bambu-cli — milestone status

One section per milestone. Smoke-gate checkbox is `[ ]` until the user
opens the produced 3MF in Bambu Studio and signs off; `[x]` after.
Update this file with each milestone landing.

---

## M0 — build skeleton + fixtures

- **Commit:** `55c588bde`
- **Date:** 2026-05-19
- **Acceptance:**
  - `src/cli/CMakeLists.txt` builds `bambu-cli` target
  - In-tree fixtures committed: `tests/cli/fixtures/reference.3mf` +
    `tests/cli/fixtures/stls/{cube,cylinder,cone}.stl`
  - CMake cache vars `BAMBU_CLI_REFERENCE_3MF` / `BAMBU_CLI_STL_DIR`
    declared
  - `bambu-cli --help` runs and prints subcommand list
- **Smoke-gate (Layer 2 / Bambu Studio):** N/A — no 3MF produced.

## M1 — `project init` + runtime invariant guard

- **Commit:** `b28ed12c9` (refactor `02d49c26e`)
- **Date:** 2026-05-19
- **Acceptance:**
  - `project init <out> --template <ref>` clones, loads, saves, runs
    guard, atomically renames
  - Guard checks (a) `.rels` Target resolution, (b) per-plate thumbnails,
    (c) vector-typed config round-trip
  - Negative test: corrupted template → exit 8 with named check failure
- **Smoke-gate (Layer 2 / Bambu Studio):** `[ ]` — open the cloned
  reference 3MF; should look indistinguishable from input. _User to
  sign off._

## M2 — `inspect`

- **Commit:** `bda66c435`
- **Date:** 2026-05-19
- **Acceptance:**
  - `inspect <in>` prints plate / object / filament counts
  - `--json` emits Shape A
  - Missing file → exit 2
- **Smoke-gate (Layer 2 / Bambu Studio):** `[ ]` — counts match what BS
  displays for the same 3MF. _User to sign off._

## M3 — `plate add` + `plate list`

- **Commits:** `db4e2b36e` (project_ops), `e020e7a1d` (tests),
  `e0bd8e0a4` (CLI wiring)
- **Date:** 2026-05-19
- **Acceptance:**
  - New plate gets a 128x128 placeholder thumbnail (G3)
  - Duplicate name → exit 5; empty name → exit 1
  - `plate list` lists names including the new plate
- **Smoke-gate (Layer 2 / Bambu Studio):** `[ ]` — new plate visible in
  plate selector; switching to it shows correct bed dimensions. _User
  to sign off._

## M4 — `object add` (no flags) + `object list`

- **Commits:** `b5a82bead` (project_ops), `a950fa10d` (CLI wiring),
  fixes `bc98b0767`, `12d3039a7`
- **Date:** 2026-05-19
- **Acceptance:**
  - Bug B day-one stamp: every volume's `source.input_file` is set
  - Auto-arrange places object on bed
  - `<part>` in `model_settings.config` carries `source_file`
- **Smoke-gate (Layer 2 / Bambu Studio):** `[ ]` — new object visible
  on target plate, renders normally. _User to sign off._

## M5 — `object add --filament` (Bug B regression)

- **Commits:** `bebda3727` (validation), `c74bcae6a` (failing test),
  `32ea80da2` (green)
- **Date:** 2026-05-19
- **Acceptance:**
  - Filament index validated against `filament_settings_id` length
  - `<part>` has BOTH `extruder=N` AND `source_file` (Bug B fix proof)
  - Out-of-range → exit 1
- **Smoke-gate (Layer 2 / Bambu Studio):** `[ ]` — AMS slot N's color
  visible on the new object; no silent drop. _User to sign off._

## M6 — `object add --translate / --rotate / --scale / --count`

- **Commits:** `d91c054a2` (k-loop), `6739c96bd` (wire),
  `a812703fb` (tests), `209178aa3`, `07187c0d1`, `851b36c5f` (hotfixes)
- **Date:** 2026-05-19 → 2026-05-20
- **Acceptance:**
  - Each transform flag applies; combinations stack
  - `--count N` produces N independent ModelObjects (sqrt-grid layout)
  - Off-bed → exit 9 with rollback (no state change)
- **Smoke-gate (Layer 2 / Bambu Studio):** `[ ]` — object at expected
  position / orientation / scale; stacked copies visible. _User to
  sign off._

## M7 — `config set / unset / list`

- **Commits:** `be898e436` (ops), `ab91f8c32` (tests),
  `7b376b4c5` + `ad1bd2315` (different_settings_to_system hotfix)
- **Date:** 2026-05-20
- **Acceptance:**
  - Project-level keys register in `different_settings_to_system` slot
    0 (process tab)
  - Per-object override goes to `ModelObject::config`
  - `--changed-only` uses `DynamicPrintConfig::diff` against
    `new_from_defaults_keys` (G6, no SEH)
  - Unknown key → exit 4
- **Smoke-gate (Layer 2 / Bambu Studio):** `[ ]` — project override
  visible in process panel; per-object override visible in Object
  Manipulation panel. _User to sign off._

## M8 — `plate remove` + `plate rename`

- **Commits:** `e8b19486e` (ops), `d70cc75f8` (tests),
  `63794625f` (plate_index compaction hotfix)
- **Date:** 2026-05-20
- **Acceptance:**
  - `plate remove` rejects non-empty plates (exit 6) and compacts
    `plate_index` so reload doesn't reject the gap
  - `plate rename` updates name; collision → exit 5
- **Smoke-gate (Layer 2 / Bambu Studio):** `[ ]` — removed plate gone;
  renamed plate's new name appears in selector. _User to sign off._

## M9 — `object remove` + `object set-filament`

- **Commits:** `6731bc0c1` (ops), `282599f47` (tests),
  `a8a321aff` (obj_inst_map by loaded_id fix)
- **Date:** 2026-05-20
- **Acceptance:**
  - Group-by-name semantics: remove all copies sharing a name
  - Bug B retrofit guard: `set-filament` re-stamps empty
    `source.input_file` before setting `extruder`
  - Out-of-range filament → exit 1
- **Smoke-gate (Layer 2 / Bambu Studio):** `[ ]` — removed object gone;
  retrofit-filament object visible with new AMS slot color. _User to
  sign off._

## M10 — polish (JSON Shape A audit, exit-code matrix, manual-test recipe)

- **Commits:** `bb14cb899` (JSON audit + em-dash fix),
  `aee4a8168` (exit-code matrix tests), `a45cbe157` (manual-test.md),
  `2bda953c2` (vendored canonical fixtures)
- **Date:** 2026-05-20
- **Acceptance:**
  - Every command emits Shape A on success and error under `--json`
  - Exit codes 1, 2, 4, 5, 6, 9 each have at least one deterministic
    triggering test
  - `docs/cli/manual-test.md` covers the full v1 end-to-end workflow
- **Smoke-gate (Layer 2 / Bambu Studio):** `[ ]` — run the full
  `docs/cli/manual-test.md` recipe end-to-end; final 3MF slices in BS
  with all changes visible. _User to sign off._

---

## Audit follow-ups (post-M10, 2026-05-20)

- **(P1) Cross-plate stride proven + docs corrected** — `8578a3351` +
  fixup `9b0faaa3e`. Adds `tests/cli/test_plate_stride.cpp`.
- **(P1) Archive invariants extracted** — `4f2b191a4` + fixup
  `7f8152b49`. `tests/cli/archive_invariants.{hpp,cpp}` + `run_all_basic`
  composer. Closes printable_area=4-points coverage gap.
- **(P1) `ExitCode` enum class** — `d6d4d49c5` + fixup `d5792c2ac`.
  `src/cli/exit_codes.hpp`.
- **(P2) Unit-test layer** — `037abb19b` + fixup `8a4e015dc`.
  `tests/cli/unit/` adds 39 unit tests over project_ops.
- **(P2) This status doc** — `9ae766993`.
- **(P3) Sister-project fixtures removed** — `46acbee50`.
  `tests/cli/fixtures/local/temp_project_for_orca_slicer.3mf` +
  `tests/cli/fixtures/local/stls/box_with_text.stl` deleted.

## Sibling-parity follow-ups (2026-05-21)

Cross-project review against OrcaSlicer's `src/cli/` (see
`docs/superpowers/plans/2026-05-21-cli-sibling-parity.md`). Four
correctness/safety/feature/hygiene gaps closed; four larger items
(Phase 10 info/profile/aux, split-to-parts, merge-parts, plate
thumbnail passthrough) de-scoped to dedicated follow-up plans.

- **(P1 — item 2) Classifier-aware `different_settings_to_system` routing**
  — `6b3afe863` (failing tests) + `944f151ca` (classifier port). Adds
  `classify_key_slot` dispatch via `Preset::{print,printer,filament}_options()`;
  filament keys broadcast to slots 2..fc+1, printer keys to slot 1, process
  and unknown keys remain at slot 0. Fixes silent-ignore of filament-tab
  and printer-tab project overrides at slice time.
- **(P1 — item 3) `.bak`-swap atomic save** — `ef3abc574` (pin test) +
  `ab4fbf3e6` (rewrite). `save_project` now does `rename(dst -> .bak)`,
  `rename(tmp -> dst)`, `remove(.bak)`; destination is never absent
  during the swap.
- **(P2 — item 4) `object set-filament --part Y`** — `8a0b943ef`
  (failing tests) + `a4dced83f` (op signature) + `dca182330` (CLI flag).
  Per-volume extruder assignment; pre-validates part index across all
  matching objects before any mutation. Unblocks merge-parts workflows.
- **(P3 — item 9) `nlohmann::json` migration** — `e7188d901` (include
  path precursor) + `c692c0ff5` (emitter + 4 command rewrites). Replaces
  hand-rolled `json_escape` + `std::ostringstream` with `nlohmann::json`
  object construction; envelope keys now alphabetically ordered. Fixes
  a silent-compile bug in `inspect.cpp` where `data` was emitted as a
  JSON string instead of a JSON object.

### De-scoped to follow-up plans (require their own plans before execution)

- **(P1 — item 5) Phase 10: `project info` / `project profile` / `project aux`** —
  ~398 LoC port from `OrcaSlicer/src/cli/project_tab_ops.{cpp,hpp}`.
  Needs Bambu-side verification of whether `store_bbs_3mf` reads
  `metadata_items["ProfileTitle"]` (Orca confirmed; Bambu unknown).
- **(P2 — item 6) `object split-to-parts`** — ~50 LoC delegation to
  `ModelVolume::split(remap_paint=true)` + `stamp_source_if_missing`
  Bug-C defense. Reference: `OrcaSlicer/src/cli/project_ops.cpp:651-699`.
- **(P2 — item 7) `object merge-parts`** — ~280 LoC with 8-step
  validation precedence + bake-in transform + single-volume
  serialization shim. Reference: `OrcaSlicer/src/cli/project_ops.cpp:701-984`.
  Critical: lowest-existing-index wins both placement AND attribution;
  use `add_volume(mesh, /*modify_to_center_geometry=*/false)`; never
  `ModelObject::merge_volumes` (3 documented bugs).
- **(P3 — item 8) Plate thumbnail passthrough from source** — ~250 LoC
  across 4 helpers. Requires `ProjectState::source_path` field addition.
  Reference: `OrcaSlicer/src/cli/io.cpp:200-342`.
- **(P3 — item 1, verification only)** Re-verified `bbs_3mf.cpp:4806`
  obj_inst_map.emplace still collapses duplicate object_id; no fork
  divergence. N-`ModelObject`s-per-`--count` model stands.

## Phase A — Architecture refactor (2026-05-21)

Sibling-parity architecture pass. Six atomic commits, each verified
green at the commit boundary. No new CLI surface introduced; user-
visible behavior of `bambu-cli` is unchanged (verified by
`bambu-cli --help` output diff and by the unchanged
`test_json_and_exit_codes.cpp` envelope + exit-code matrix).

Final test count: **92 cases / 445 assertions / 0 failures** (89 baseline
+ 3 new group-by-name unit tests added in A.6). The 25-assertion drop
from the baseline 447 in A.3 reflects the typed-exception refactor
replacing 2- and 3-assertion `OpResult.ok/error_code/exit_code` triples
with single `REQUIRE_THROWS_AS` calls.

- **(A.1) Test directory restructure** — `244f76d1b`. Moved 11 e2e test
  files from flat `tests/cli/` into `tests/cli/e2e/`, moved the pure
  unit test `test_plate_stride.cpp` into `tests/cli/unit/`, and added
  `tests/cli/roundtrip/` as an empty placeholder for future phases.
  Shared helpers (`cli_tests_main.cpp`, `test_helpers.{cpp,hpp}`,
  `archive_invariants.{cpp,hpp}`) stay at the `tests/cli/` root.
- **(A.2) Static lib split** — `49dcebae9`. Introduced
  `bambu_cli_core` STATIC library in `src/cli/CMakeLists.txt`
  containing every CLI translation unit except `main.cpp`. The
  `bambu-cli` executable and the `cli_tests` test binary now link
  the same lib instead of compiling the sources twice. Sibling parity
  with OrcaSlicer's `orca_cli_core`.
- **(A.3) Typed exceptions in project_ops** — `f00ca1bf3`. Added
  `src/cli/exceptions.hpp` with five typed exceptions
  (`FileNotFoundError`, `BadConfigError`, `DuplicateNameError`,
  `InvariantViolation`, `PlacementFailure`) plus the Bambu stdlib
  conventions (`std::invalid_argument` → exit 1,
  `std::out_of_range` → exit 6, `std::runtime_error` → exit 3). Every
  error site in `project_ops.cpp` now throws instead of populating
  `OpResult`. Unit tests updated to `REQUIRE_THROWS_AS`. The
  transitional helper `src/cli/commands/op_dispatch.hpp` lived for
  one phase, then was removed in A.4.
- **(A.4) MutationExceptionMap + run_mutation envelope** —
  `ac21aac05`. Added
  `src/cli/commands/mutation_runner.hpp` with
  `MutationExceptionMap` (typeindex → `{exit_code, error_code}`
  override map) and `template <Mutator> run_mutation(mode, in_path,
  out_path, mut, overrides={})`. Folds the
  `load_project → mutate → save_project → emit_ok` scaffolding plus
  the exception-to-ExitCode dispatch into a single envelope. Every
  mutating callback in `commands/{plate,object,config}.cpp` now uses
  `run_mutation`; no mutating callback calls `std::exit` directly.
  Read-only callbacks (list verbs, inspect) and `project init`
  (clone-and-verify) retain their own flows.
- **(A.5) emit_list_response template** — `96465bcfc`. Added
  `emit_list_response<Row, ToJson, ToLine>` to
  `src/cli/json_output.hpp`. Refactored `plate list`, `object list`,
  and `config list` to delegate the JSON-array-vs-text-line branching
  to the template. `inspect` (single-record emit) keeps its own
  inline path.
- **(A.6) Group-by-name on `config set/unset/list --object`** —
  `474478f9b`. Replaced the first-match `find_object_by_name` lookup
  in `config_set`, `config_unset`, and `config_list` with a walk over
  every matching `ModelObject`. Sibling parity with OrcaSlicer commit
  `c2ddf51d87`. Added three unit tests under `[unit][config][group]`
  exercising set / unset / list across `--count 2` clones.

**Delta over `src/cli` + `tests/cli`**: 26 files changed, +660 / -455
(2 new headers: `exceptions.hpp`, `commands/mutation_runner.hpp`).

---

## Phase C — Project tab (2026-05-21 / 2026-05-22)

10 new leaf verbs, 5 new typed exceptions, PNG cover validator,
Windows-safe aux-name sanitizer. All verbs use the Phase-A architecture
(run_mutation / emit_list_response / typed exceptions / static lib).

### Sub-phases

- **(C.0) BBS 3MF profile storage investigation** — `a8b885eed`
  (docs-only commit). Grepped `src/libslic3r/Format/bbs_3mf.cpp` for
  ProfileTitle, metadata_items, profile_info, cover. Finding:
  `store_bbs_3mf` reads profile fields from `model.profile_info` struct
  directly, NOT from `metadata_items["ProfileTitle"]` (Orca reads from
  metadata_items — hence Orca CLI mirrors into both; Bambu CLI does NOT
  need to mirror). Info fields read from `model.model_info` struct.
  Cover paths are archive-relative strings; image bytes live in the
  aux temp dir (`Auxiliaries/`). Note: Bambu has a typo `ProfileTile`
  (not `ProfileTitle`) in `Model.hpp`. Findings documented in
  `docs/cli/notes/2026-05-21-bbs-profile-storage.md`.

- **(C.1) project info show/set/clear + PNG cover validator** —
  `faf0504e4`. New files: `src/cli/project_tab_ops.{hpp,cpp}`,
  `src/cli/commands/project_tab.{hpp,cpp}`. Exceptions: `BadCoverImage`
  (exit 4), `InvalidField` (exit 4) — derived from `BadConfigError`.
  Cover embed: validates 8-byte PNG signature, writes bytes to aux
  temp dir, sets `model_info->cover_file = "Auxiliaries/cover.png"`.
  Tests: 27 new cases / 98 new assertions.

- **(C.2) project profile show/set/clear** — `78e4cb81e`.
  Implementation scaffolded in C.1; this commit adds tests only.
  Applies C.0 finding: writes go directly to `model.profile_info`
  struct (ProfileTile/ProfileDescription/ProfileCover) — no
  metadata_items mirroring. user_id/user_name read-only (not settable
  or clearable). Tests: 26 new cases / 82 new assertions.

- **(C.3) project aux list/add/remove/export + sanitize_aux_name** —
  `c8186e0ac`. New exceptions: `BadAuxFile` (exit 2), `AuxNameError`
  (exit 4), `AuxCollisionError` (exit 5). `AuxFolder` enum + helpers
  `folder_flag` / `folder_json_key` / `folder_subdir`. sanitize_aux_name
  rejects: path separators, dot-only names, leading/trailing whitespace,
  22 Windows reserved names (CON PRN AUX NUL COM1-9 LPT1-9) case-
  insensitive. Critical fix: added `LoadAuxiliary` to `load_model_and_config()`
  in `io.cpp` so aux files extracted from archive persist across CLI
  invocations. Tests: `DYNAMIC_SECTION` over the full reserved-name set
  per Orca §9 pattern. Fixture: `assembly_smoke.txt` (12 bytes).
  26 new cases.

### Summary

| Item | Detail |
|---|---|
| New leaf verbs | 10 (`project info show/set/clear`, `profile show/set/clear`, `aux list/add/remove/export`) |
| New typed exceptions | 5 (`BadCoverImage`, `InvalidField`, `BadAuxFile`, `AuxNameError`, `AuxCollisionError`) |
| New source files | `project_tab_ops.{hpp,cpp}`, `commands/project_tab.{hpp,cpp}` |
| Phase C test growth | +79 cases / +313 assertions (92→171 total) |
| Final suite | **171 cases / 758 assertions / 0 failures** |
| C.0 commit | `a8b885eed` |
| C.1 commit | `faf0504e4` |
| C.2 commit | `78e4cb81e` |
| C.3 commit | `c8186e0ac` |

- **Smoke-gate (Layer 2 / Bambu Studio):** `[ ]` pending user verification.

---

## Phase D — split / merge (2026-05-22)

Two new leaf verbs on `object`. Both use the Phase A architecture
(run_mutation / typed exceptions / static lib). Both use first-match
semantics on `--name` (not group-by-name) — splitting or merging across
a clone-group is ambiguous; deferred per Orca CLI report §10.

### Sub-phases

- **(D.0) Multi-component STL fixture** — `d3621a33c`. Added
  `tests/cli/fixtures/stls/two_cubes.stl` (two 10 mm cubes offset 30 mm
  along X, exactly 1284 bytes binary STL, 24 triangles). Extended
  `tests/cli/fixtures/gen_fixtures.cpp` with `make_two_cubes()`.

- **(D.1) `object split-to-parts`** — `0f85e20bd`. Delegates to
  `ModelVolume::split(filament_count)`. Validates: exactly 1 volume,
  must be `MODEL_PART`. Captures `source.input_file` before split (split
  resets it on the first resulting volume); re-stamps all volumes
  after. `std::invalid_argument` remapped to exit 7 (`invalid_state`)
  via `MutationExceptionMap` override. Text output:
  `split-to-parts: <name> -> <K> parts.` Tests: +9 cases / +37
  assertions.

- **(D.2) `object merge-parts`** — `a541471ae`. 8-step deterministic
  validation (fail-fast order: object-lookup → part-lookup → into-
  collision → filament-range → MODEL_PART-check → empty-mesh-check →
  filament-agreement → non-extruder-config-key). Execution: bakes each
  source's `get_matrix()` transform into a `TriangleMesh` copy, merges
  via `TriangleMesh::merge`, calls `add_volume(mesh, false)` to bypass
  bbox-center shift, places result at lowest-source-index slot via
  `std::rotate`, deletes sources in reverse-index order. Single-volume
  serialization shim: if only 1 volume remains after merge, extruder is
  also written to `obj.config` (BBS strips it from volume-level config
  at save time). Tests: +19 cases / +95 assertions.

### Summary

| Item | Detail |
|---|---|
| New leaf verbs | 2 (`object split-to-parts`, `object merge-parts`) |
| New fixture | `two_cubes.stl` (1284 bytes, 2 disconnected 10 mm cubes) |
| New source files | `tests/cli/unit/test_project_ops_{split,merge}.cpp`, `tests/cli/e2e/test_object_{split,merge}.cpp` |
| Phase D test growth | +28 cases / +132 assertions (171→199 total) |
| Final suite | **199 cases / 890 assertions / 0 failures** |
| D.0 commit | `d3621a33c` |
| D.1 commit | `0f85e20bd` |
| D.2 commit | `a541471ae` |

- **Smoke-gate (Layer 2 / Bambu Studio):** `[ ]` pending user verification.

---

## Phase B — Thumbnail passthrough (2026-05-22)

Plate thumbnail passthrough and valid-PNG placeholder generator. No new
CLI surface; purely internal change to `save_project`.

### Sub-phases

- **(B.1) PNG placeholder generator** — `d0d315154`. New files:
  `src/cli/png_placeholder.{hpp,cpp}`. `make_placeholder_png_128()`
  emits a 128×128 RGBA 0xC0 PNG via hand-rolled IHDR/IDAT/IEND chunk
  emitter backed by `mz_crc32` + `mz_compress2(MZ_NO_COMPRESSION)`.
  6 unit tests in `tests/cli/unit/test_png_placeholder.cpp` covering
  PNG signature, IHDR fields, IDAT decompression size and pixel values,
  IEND presence, and CRC validation (including known IEND CRC
  `0xAE426082`).

- **(B.2) Thumbnail passthrough in `save_project`** — `e054819a5`.
  Added `source_path` to `ProjectState` (set in `load_project`). Added
  `rewrite_thumbnails()` in `io.cpp`: after `store_bbs_3mf` writes the
  output archive, replaces each `plate_N.png` / `plate_N_small.png`
  entry with either a zero-copy passthrough from the source archive
  (`mz_zip_writer_add_from_zip_reader`) or a synthesized placeholder PNG
  for new plates. Updated `assert_plate_thumbnails_128` in
  `archive_invariants.cpp` to allow `plate_N.png` at any valid size
  (source thumbnails may be 512×512); `plate_N_small.png` must still be
  exactly 128×128. 3 e2e tests in
  `tests/cli/e2e/test_thumbnail_passthrough.cpp`.

### Summary

| Item | Detail |
|---|---|
| New source files | `src/cli/png_placeholder.{hpp,cpp}`, `tests/cli/unit/test_png_placeholder.cpp`, `tests/cli/e2e/test_thumbnail_passthrough.cpp` |
| Phase B test growth | +9 cases / +76 assertions (199→208 total) |
| Final suite | **208 cases / 966 assertions / 0 failures** |
| B.1 commit | `d0d315154` |
| B.2 commit | `e054819a5` |

- **Smoke-gate (Layer 2 / Bambu Studio):** `[ ]` pending user
  verification — open a CLI-produced .3mf; plate thumbnail should
  now show the original source image rather than a gray placeholder.

---

## Phase F — Cleanups (2026-05-22)

Targeted cleanups across three sub-phases. No new CLI surface.

### F.1 — Save-path polish (`864abad7a`)

- **`io.cpp` `fs::remove(bak)` overload fix:** pre-swap stale-.bak
  cleanup now uses the error_code overload (best-effort) rather than the
  throwing overload, matching the post-swap remove at line 302. A locked
  .bak from another process no longer propagates into the outer catch and
  surfaces as "rename failed:" before the rename even attempted.
- **`--verbose` no-op:** hidden from `--help` via `group("")` and marked
  intentional no-op in a comment. Wiring to stage callbacks would require
  >30 LOC across 5 register functions. Flag is still parsed so existing
  scripts don't break.

### F.2 — Code organization (`dd0e70886`, `0a5ce5ba0`)

- **All 10 typed exceptions in one file:** `BadCoverImage`, `InvalidField`,
  `BadAuxFile`, `AuxNameError`, `AuxCollisionError` moved from
  `project_tab_ops.hpp` to `exceptions.hpp` alongside the 5 Phase A
  bases. Include chain unchanged (`project_tab_ops.hpp` already includes
  `exceptions.hpp`).
- **Doc nit fixed:** comment at `project_tab_ops.hpp:99` now reads
  `"Auxiliaries/"` (matching the Bambu archive convention) instead of
  `"Auxiliary/"` (Orca convention).
- **`find_object_by_name` inlined and deleted:** sole caller in
  `commands/config.cpp` replaced with `std::any_of`; helper removed from
  `project_ops.hpp/.cpp`. Associated test and stale comment also removed.

### F.3 — Test coverage gaps (`ba627a119`)

- **Step a added to `merge_object_parts`:** empty `--parts` now throws
  `std::invalid_argument` before the object-lookup step, making it
  unit-testable.
- **7 new fail-fast pairing tests** in `test_project_ops_merge.cpp`:
  a→b, b→c, c→d, e→f, f→g, g→h, h→i.
- **2 dedicated step tests** added: non-MODEL_PART source (step f) and
  empty-mesh source (step g).
- **Vacuous-skip fixed** in `test_project_ops_config.cpp`: `if (!opt)
  return` replaced with `REQUIRE(opt != nullptr)` so the M1-unset loop
  assertion cannot be silently bypassed.

### Summary

| Item | Detail |
|---|---|
| Phase F test growth | +9 cases / +37 assertions (208→216 total) |
| Final suite | **216 cases / 1003 assertions / 0 failures** |
| F.1 commit | `864abad7a` |
| F.2 commits | `dd0e70886`, `0a5ce5ba0` |
| F.3 commit | `ba627a119` |

---

## Phase E — `--part` NAME rename (2026-05-22)

**Breaking change.** The `--part` option of `object set-filament` changes
type from integer index to string volume name, aligning with OrcaSlicer's
group-aware design.

### E.0 — Investigation

`ModelVolume::split` (Model.cpp:3503) assigns names as
`original_vol_name + "_" + std::to_string(idx + 1)`, so splitting an object
named `"twin"` produces volumes `"twin_1"`, `"twin_2"`, etc. The CLI's
`split_object_to_parts` pre-aligns the volume name to the object name
(project_ops.cpp:940) before calling split, so the naming is deterministic.

### E.1 — Implementation + tests + docs

**Breaking changes:**

- **`--part` type:** `INT` → `TEXT`. Any script passing `--part 0` will now
  receive exit 6 (unknown_reference) unless a volume happens to be named
  `"0"`.
- **Exit code for unknown part:** was exit 1 (usage_error), now exit 6
  (unknown_reference), matching how unknown object name is handled.
  Error message: `"part name '<NAME>' not found across <K> matching object(s)"`.

**New semantics:**

When `--part NAME` is given, all volumes named `NAME` across **all matched
objects** (the group matched by `--name`) receive the extruder stamp. Throws
`std::out_of_range` (exit 6) if no matching volume is found.

**Tests migrated:**

- `test_project_ops_objects.cpp` — two `[m3_part_filament]` tests rewritten:
  use `two_cubes.stl` + `split_object_to_parts` → real volume names
  `"twin_1"` / `"twin_2"`; unknown-name case now expects `std::out_of_range`
  (not `std::invalid_argument`).
- `test_object_merge.cpp` — step-h disagreement test updated from
  `--part 0` / `--part 1` to `--part twin_1` / `--part twin_2`.

### Summary

| Item | Detail |
|---|---|
| Phase E test growth | +6 assertions (216 cases / 1003→1009 assertions) |
| Final suite | **216 cases / 1009 assertions / 0 failures** |

## Phase G — Canonical aux folder layout (2026-05-26)

- [x] AuxFolder enum renamed to canonical names (`ModelPictures`,
      `ProfilePictures`, `BillOfMaterials`, `AssemblyGuide`, `Others`).
- [x] DesignerCover / ProfileCover decoupled into own folders + own basenames.
- [x] `--cover-name` selects existing image in folder; mutual exclusion +
      `sanitize_aux_name` enforced at CLI layer.
- [x] PNG + JPEG accepted (via `is_png_or_jpeg`).
- [x] `check_auxiliary_passthrough` + `check_cover_references_resolve`
      invariant guards live in the save path. `check_auxiliary_passthrough`
      compares the in-memory aux temp dir against the saved archive
      (redesigned during execution from the original pre-vs-post diff
      to avoid false positives on legitimate `aux remove` / `aux add
      --force` mutations).
- [x] `tests/cli/fixtures/test_reference.3mf` committed; round-trip
      test asserts canonical layout preservation (43 assertions).
- [x] Final suite: **266 cases / 1307 assertions / 0 failures**.
- [x] Manual GUI smoke (2026-05-27): user opened
      `smoke-out/02_full_build.3mf` in Bambu Studio and confirmed all
      Project tab fields populate (title, description, license,
      copyright, profile title, profile description), both real-image
      covers render (SAMPLE designer cover, ORIGINAL profile cover),
      the 4 MB Assembly Guide PDF is clickable and opens in a PDF
      viewer, Bill of Materials + Others files are listed, and the
      `smoke_cube` object renders in the 3D view on `Plate 01 test`.
      Build recipe: `bambu-cli object add` then `project info set`
      then `project profile set` then three `project aux add` calls
      with `--folder assembly-guide / bill-of-materials / others`.

## M11 — Layout operations (2026-05-29)

- [x] `plate center` (`project_ops::plate_center`)
- [x] `plate drop-to-bed` (`project_ops::plate_drop_to_bed`, hull-based min-Z)
- [x] `plate arrange` (`project_ops::plate_arrange`, libslic3r helpers)
- [x] `plate auto-orient` (`project_ops::plate_auto_orient`, orient + implicit drop)
- [x] `object auto-orient` (`project_ops::object_auto_orient`, group-by-name)
- [x] `object add` default placement: center + Z-drop (replaces sqrt-grid)
- [x] Manual GUI sign-off (Steps 16–20 of `docs/cli/manual-test.md`) — 2026-05-30, six smoke artifacts verified in Bambu Studio (one per verb plus the `object add` default-placement change)

Spec: `docs/superpowers/specs/2026-05-29-arrange-center-drop-orient-design.md`
Plan: `docs/superpowers/plans/2026-05-29-arrange-center-drop-orient.md`
Notes: `docs/cli/notes/2026-05-29-drop-to-bed-hull-vs-mesh.md`

## M12 — `project apply` batch-manifest verb (2026-06-01)

- [x] `project apply <in.3mf> --manifest m.json [--output out.3mf] [--dry-run]` registered as a `project`-subcommand
- [x] Manifest schema: `{"version":1,"operations":[{"op":...,...args}]}`; strict unknown-key/unknown-field rejection; 10,000-op cap
- [x] 14 mutating-verb handlers via `HandlerRegistry`/`HandlerEntry` (one entry per op):
  - `plate.add` / `plate.remove` / `plate.rename`
  - `plate.center` / `plate.drop-to-bed` / `plate.arrange` / `plate.auto-orient` (override `runtime_error → exit 7`)
  - `object.add` / `object.remove` / `object.set-filament`
  - `object.auto-orient` (override `runtime_error → exit 7`)
  - `object.split-to-parts` (override `invalid_argument → exit 7`)
  - `object.merge-parts` (override `invalid_argument → exit 7`)
  - `config.set` / `config.unset` (single-key OR batch `values:` / `keys:` form, mutually exclusive)
- [x] `ManifestFieldError` (subclass of `std::invalid_argument`) thrown by all schema validators; `exception_dispatch::dispatch` short-circuits it to exit 1 BEFORE the per-op `MutationExceptionMap` lookup, so manifest typos can't be misclassified as `invalid_state` on the four exit-7 verbs
- [x] `--dry-run` runs stages 1–5 of the dispatch flow and skips `save_project` (one boolean guard at stage 6, no `ProjectState` deep-copy)
- [x] `ConfigBatchError` carries `failing_key` context for mid-batch `config.set`/`config.unset` failures; surfaces in both the error message prefix and the `failing_key` field of the JSON error envelope
- [x] STL paths in the manifest resolve relative to the manifest file's directory (thread-local `g_manifest_dir`)
- [x] `exception_dispatch.{hpp,cpp}` refactor lifts the exception → exit-code table out of `commands/mutation_runner.hpp` (behaviour-preserving for every existing single-verb call site; 331 pre-existing tests stay green)
- [x] `emit_error` extended with optional `data` blob (merges keys at top level; backwards-compatible default)
- [x] Test coverage: +116 cases / +239 assertions (331/4032 → 447/4271). Breakdown:
  - unit/test_apply_helpers.cpp — 18 cases (require_only / parse_filament / parse_transform)
  - unit/test_apply_manifest.cpp — 11 cases (manifest header validation)
  - unit/test_project_apply_handlers.cpp — 79 cases (per-handler happy + rejection + override-shape + ConfigBatchError + functional reach-through)
  - e2e/test_project_apply.cpp — 12 cases (dry-run × 2, manifest × 4, schema-vs-semantic exit-7 × 5, 12-plate workflow × 1)
  - roundtrip/test_apply_roundtrip.cpp — 3 cases (empty-manifest roundtrip, sequential-vs-batch equivalence, plus one consequence assertion)
- [x] Manual GUI sign-off (Steps 21–24 of `docs/cli/manual-test.md`) — 2026-06-01, four smoke artifacts verified in Bambu Studio: 12-plate batch workflow, object.add with translate + drop-to-bed, plate.arrange via batch (4 cubes), mixed-ops batch (plate.add + 2×object.add + config.set + plate.arrange + plate.drop-to-bed). The dry-run / schema-typo / failing_key / exit-7 cases produce stderr text not visible files; they are covered by E2E tests instead.

Spec: `docs/superpowers/specs/2026-05-31-project-apply-batch-design.md`
Plan: `docs/superpowers/plans/2026-05-31-project-apply-batch.md`
Range: `029c51e85..7777688ab` (28 commits — 27 plan tasks + 1 polish fix `7777688ab` resolving final-review Issues 1 + 2 on optional-field type-checks and missing happy-path tests). Merge commit: `31529bf6e`.

## 2026-07-14 — Port to upstream v02.07.01.62 (latest GA)

Ports the entire `bambu-cli` effort (M0 through M12, all lettered
Phases, and both convergence rounds) from the prior 2.7-era base onto
upstream tag `v02.07.01.62`.

Spec: `docs/superpowers/specs/2026-07-14-port-cli-v208-design.md`
Plan: `docs/superpowers/plans/2026-07-14-port-cli-v208.md`
(both written for the original `v02.08.00.50` target and re-executed
unchanged — same playbook — against `v02.07.01.62`; see "Retarget
story" below.)

### Retarget story

The port was first done, and fully completed and verified, against
upstream tag `v02.08.00.50` earlier the same day (2026-07-14). Before
adopting it as `master`, GitHub's release metadata was checked and
showed `v02.08.00.50` and the newer `v02.08.01.55` both marked
`prerelease=true` — the 2.08 line is a beta/prerelease line, not yet
generally available. `v02.07.01.62` (published 2026-06-16) is the
latest release with `prerelease=false` — the latest public GA release.

Policy decision: `master` tracks the latest **GA** release, not the
latest tag. The 2.08 port was therefore re-targeted the same day: the
same playbook (spec + plan above) was re-executed against
`v02.07.01.62` instead. The completed 2.08 work was not discarded —
it is parked on branch `port-cli-v2.08` (tip `2e8ac75e6`) with its own
build dir (`build_v208`) and deps (`BambuStudio_dep_v208`) intact, to
be revisited when the 2.08 line goes GA.

### What carried

- All of `src/cli/` and `tests/cli/` — every command, every typed
  exception, every test file — carried forward **unchanged**.
- All sibling-fork divergence notes (profile storage, aux folder
  names, CLI link surface / stubs) — still accurate on `v02.07.01.62`.
- `docs/cli/`, `docs/superpowers/specs/`, `docs/superpowers/plans/` —
  full history retained.

### What was dropped (named)

Two upstream features present in the old (2.7-era) lineage do not
exist on the `v02.07.01.62` line and were **not** reintroduced by the
port (they are unrelated to `bambu-cli` and out of scope for this
effort):

- The `alternate_extra_wall` print feature.
- The camera-fullscreen GUI feature.

Both remain fully reachable in git history via the `archive/v2.7-cli`
tag (`6cb539d2f`), which is `201` commits past `v02.07.00.55`
(`git rev-list --count v02.07.00.55..archive/v2.7-cli`).

### Triage outcomes (expectation changes + upstream cause)

- **Zero source-code changes needed in `src/cli` or `tests/cli`.**
  `load_bbs_3mf` / `store_bbs_3mf` / `StoreParams`,
  `arrangement::arrange` + `update_arrange_params` +
  `update_selected_items_inflation` + `get_shrink_bedpts`
  (`Arrange.hpp`), and `orientation::orient` (`Orient.hpp`) are
  API-unchanged between the old base and `v02.07.01.62`. The CLI's
  link-surface narrowing (`stubs_for_libslic3r.cpp` no-opping
  `Slic3r::Http`, `BBL_Encrypt`, `LogSink`) is still both necessary
  (upstream's `libslic3r` still references `LogSink`) and sufficient
  (nothing new pulls in `Http` at CLI link time).
- **4 CMake portability fixes were carried over** (commit
  `6243afa37`) from the 2.08 attempt — min-CMake-version bumps and an
  explicit `Freetype::Freetype` link target. Re-applied cleanly on
  `v02.07.01.62`; build-graph fixes only, no CLI logic changed.
- **`add_subdirectory(cli)` hooks needed re-applying** (commit
  `6b76fb2c1`) in `src/CMakeLists.txt` and `tests/CMakeLists.txt`,
  since those files are upstream-owned and the port re-applies onto a
  fresh checkout of `v02.07.01.62` rather than merging.
- **Deps/build environment: no rebuild needed** (Windows) — this is
  the key practical difference from the 2.08 attempt. The **existing**
  2.7-era deps dir, `C:\Users\ildarcheg\Documents\GitHub\BambuStudio_dep`,
  works unchanged against `v02.07.01.62`; none of the 2.08-specific
  deps work (`BambuStudio_dep_v208`, the FFMPEG `.pc` relative-path
  patch, `-v 16` VS pinning for a deps rebuild) was needed here.
  - Build dir: `build_v20701`, configured with
    `cmake -S . -B build_v20701
    -DCMAKE_PREFIX_PATH=".../BambuStudio_dep/usr/local"
    -DSLIC3R_BUILD_TESTS=ON
    -DPKG_CONFIG_EXECUTABLE=C:/Strawberry/perl/bin/pkg-config.bat`.
    `v02.07.01.62` has `find_package(PkgConfig REQUIRED)`, so the `-D`
    is mandatory (without it, CMake picks Strawberry's extensionless
    `perl` script and configure fails).
  - `build_win.bat` on this tag auto-selects the newest installed VS
    (VS 2026 on this box); a future *deps* rebuild would need `-v 16`,
    but none was required this time.
  - `cli_tests.exe` has no `POST_BUILD` DLL-copy step; run with
    `build_v20701\src\cli\Release` and its `occt` DLL dir prepended to
    `PATH`.
  - Machine note: Windows Smart App Control blocked freshly built
    exes (CodeIntegrity `0xC0E90002`) until the user disabled it on
    2026-07-14.

### Test counts

- `cli_tests`: **447 cases / 4271 assertions, all green** — 3 runs on
  the `v02.07.01.62`-ported tree, including one randomized test order.
  Identical counts to the pre-port 2.7-era baseline (post-M12) and to
  the parked 2.08 port. No regressions, no new failures, no skipped
  tests.
- E2E smoke (manual, via `bambu-cli.exe` directly): `project init`
  from `tests/cli/fixtures/test_reference.3mf`, then `inspect` →
  plates:1 objects:1 filaments:4; re-init from the CLI's own output →
  identical counts; all invocations exit 0.

### Smoke-gate (Layer 2 / Bambu Studio)

`[ ]` — pending. No `v02.07.01.62`-produced 3MF has yet been opened in
Bambu Studio (GA) for manual sign-off. This is a new, not-yet-closed
open item (see `CLAUDE.md` "Open items").

### Commits

- `264000a80` — port(cli): bambu-cli tree onto `v02.07.01.62` (latest
  GA)
- `6b76fb2c1` — port(cli): re-apply `add_subdirectory(cli)` hooks in
  `src/` and `tests/`
- `6243afa37` — build: re-apply CMake portability fixes (min-version
  bumps + `Freetype::Freetype`)

Base tag: `v02.07.01.62` (`42d319c66`). Archive tag: `archive/v2.7-cli`
(`6cb539d2f`, 201 commits past `v02.07.00.55`). Parked prerelease
port: `port-cli-v2.08` (tip `2e8ac75e6`, base tag `v02.08.00.50` /
`a78684a11`). Port branch (this entry): `port-cli-v2.07.01`.

## 2026-08-24 — Port to upstream v02.08.02.61 (latest GA)

**Status: green.** The bambu-cli project (M0–M12 + convergence + the
twelve post-2.07-port quality commits) now sits on upstream tag
`v02.08.02.61` (`926a71925`), published 2026-08-21 and marked
prerelease=false.

### Why now

The 2026-07-14 retarget from 2.08 to `v02.07.01.62` happened for one
reason only: GitHub marked `v02.08.00.50` and `v02.08.01.55` as
prerelease. The 2.08 line has since gone GA — `v02.08.02.60` on
2026-08-14, then `v02.08.02.61` on 2026-08-21 — so the standing
policy ("`master` tracks the latest GA release, not the latest tag")
makes this a retarget trigger.

The CLI tree was taken from `master`, **not** from the parked
`port-cli-v2.08` branch: that branch is based on the 2.08.00.50
*beta* and its `src/cli` predates `161ed17f8`..`570ffbe03`.

### API-surface audit (v02.07.01.62 → v02.08.02.61)

Every libslic3r header `src/cli` includes was diffed:

- `load_bbs_3mf` / `store_bbs_3mf` / `StoreParams` — signatures
  **unchanged**.
- `Arrange.hpp`, `Orient.hpp` — **byte-identical**. `Config.hpp`
  unchanged.
- `bbs_3mf.hpp` — additive only. `PlateData` gains
  `mixed_filaments_info`, `default_ams_type`, `ams_list`,
  `pause_printing`, `support_material_on_wipe_tower`; two new
  structs (`AmsLoadUnloadTimeInfo`, `PlateMixedFilamentInfo`).
- `Model.hpp`, `PrintConfig.hpp`, `Preset.hpp` — removals confined
  to private `serialize()` bodies, `emboss_shape`,
  `nvtMaxNozzleVolumeType` and `s_last_timestamp`; none on the CLI's
  call surface.
- Link targets `libslic3r`, `cereal`, `boost_headeronly`,
  `OpenSSL::Crypto` all still defined.

**Zero changes were needed to `src/cli` or `tests/cli` source.**
`git diff master:src/cli HEAD:src/cli` is empty, likewise
`tests/cli` and `docs/cli`.

### Carried non-CLI delta — narrowed

Upstream has since absorbed most of what `master` carried:

- **10** `cmake_minimum_required` bumps to 3.5 (was 13). Only
  sub-projects declaring *below* 3.5 are raised. `src/admesh`,
  `src/boost` and `cmake/modules/FindOpenVDB.cmake` now declare 3.13
  upstream — applying master's literal 3.5 would **downgrade** them.
- `src/libslic3r/CMakeLists.txt` `Freetype::Freetype` — **dropped**,
  shipped upstream.
- All 6 macOS/Clang-21 hunks — **dropped as obsolete**. Upstream fixed
  each independently, in several cases better: the same
  `check_cxx_compiler_flag` probe without master's
  `VERSION_GREATER 15` gate; `ASSIMP_BUILD_ZLIB` made
  APPLE-conditional rather than unconditionally OFF; the wxWidgets
  policy floor; and `static inline wxMediaState` with an Xcode-26
  rationale comment in `MediaPlayCtrl.h` / `wxMediaCtrl2.h`, a
  superset of master's `int` workaround. Re-applying master's would
  have regressed them.
- `deps/CMakeLists.txt` keeps the `-DCMAKE_POLICY_VERSION_MINIMUM=3.5`
  line: Windows gets it via `DEP_CMAKE_OPTS`
  (`deps-windows.cmake:60`), but macOS/Linux set that variable to
  something else, so they would have no floor.

### One real fix required

`-DSLIC3R_BUILD_TESTS=ON` failed at the CMake generate step:

    CMake Error in tests/slic3rutils/CMakeLists.txt:
      Target "libslic3r_gui" contains relative path in its
      INTERFACE_INCLUDE_DIRECTORIES: "./dist/include"

On MSVC `deps/FFMPEG/FFMPEG.cmake` copies a prebuilt archive verbatim,
and its `*.pc` files carry `prefix=./dist`.
`pkg_check_modules(LIBAV ...)` (`src/slic3r/CMakeLists.txt:807`) feeds
that relative path into `libslic3r_gui`, which CMake rejects once
another directory consumes the target. **Not a port regression** — the
same recipe and consumer exist at `v02.07.01.62`; upstream CI never
sees it because it builds with tests off. Fixed reproducibly via
`deps/FFMPEG/fix_pc_prefix.cmake` as a post-copy step.

### Build environment (this machine — Windows was reinstalled)

The `C:\Users\ildarcheg\...` paths from earlier entries **no longer
exist**. Current setup:

- Deps: `C:\Users\ildar\Documents\BambuStudio_dep_v20802`, built
  fresh at the 2.08 revision (973 MB, Boost 1.84).
  `cmake .. -G "Visual Studio 17 2022" -A x64 -DDESTDIR=<deps> -DDEP_DEBUG=OFF`
- Build dir: `build_v20802`, configured with
  `-DCMAKE_PREFIX_PATH=<deps>/usr/local -DSLIC3R_BUILD_TESTS=ON`
  `-DPKG_CONFIG_EXECUTABLE=C:/Strawberry/perl/bin/pkg-config.bat`
  (mandatory — Strawberry ships both `pkg-config` and
  `pkg-config.bat`, and CMake picks the extensionless Perl script
  otherwise).
- Toolchain: VS 2022 Community 17.14.39, MSVC 14.44.35207
  (`MSVC_VERSION` 1944 → `DEP_VS_VER 17` / `msvc-14.3`), Windows
  SDK 10.0.26100.0, Strawberry Perl 5.42.
- **CMake 3.31.6, VS-bundled** — deliberately not `Kitware.CMake`
  4.4.2, the only version winget offers. CMake 4.x hard-errors on
  `cmake_minimum_required` below 3.5, which ten sub-projects still
  declare at this tag.
- Build only `cli_tests` / `bambu-cli`, `--parallel 2`. Never the
  `BambuStudio` GUI target (known LNK2038, out of scope).

### Test counts

- `cli_tests`: **471 cases / 4406 assertions, all green** — 2 runs,
  one with `--order rand`. Identical counts both runs.
- The **447 / 4271** figure quoted in earlier entries is *stale*, not a
  regression: it was recorded at `486a702ad`, before the twelve
  quality commits that followed. `TEST_CASE` macro count in
  `tests/cli` went 448 → 472 over that range, matching the +24 case
  delta exactly.
- E2E smoke: `project init --template tests/cli/fixtures/test_reference.3mf`,
  then `inspect` → plates:1 objects:1 filaments:4; re-init from the
  CLI's own output → identical counts; `--json` Shape A well-formed;
  all invocations exit 0.

### Smoke-gate (Layer 2 / Bambu Studio)

`[x]` — **signed off 2026-08-24.** `bcli_smoke.3mf`, produced by the
`v02.08.02.61`-built CLI, was opened in Bambu Studio 02.08.02.61 (host
version matches the port's base tag exactly) and **sliced
successfully**.

The slice matters more than the open: loading only proves the 3MF
parses, whereas slicing drives config resolution, per-object overrides
and geometry through the full BS pipeline. A CLI-authored project that
slices clean is the strongest evidence available that the 2.08 port
produces genuinely valid output, not merely loadable output.

Artifact: `C:\Users\ildar\Documents\bambu-cli-signoff\bcli_smoke.3mf`,
generated by the deployed `bambu-cli-bin\bambu-cli.exe` running steps
2–12 of `docs/cli/manual-test.md` (16 CLI operations, 0 failures). Final
state as the recipe specifies: 2 plates (`Plate 01 test`,
`FinalLayout`), 2 objects (`000_01_test_cylinder`,
`000_01_test_bambu_cube`), both extruder 4, 4 filament slots.

**Scope of this sign-off:** the Step 15 final-state check. The
per-step intermediate visuals (four objects on Plate-2 before the
removals, the 0.5 mm project line width, the 0.4 mm per-object
override) are NOT covered — those states no longer exist in the final
artifact, and verifying them needs a snapshot per checkpoint. This is
the first GUI sign-off in the port lineage since M12 (2026-06-01).

### Follow-up, explicitly out of scope

2.08's mixed (virtual) filaments — `PlateData::mixed_filaments_info`
and `ams_list` — are neither read nor written by the CLI. Teaching it
about them is a *feature*, not part of this port.

### Commits

- `d20120c3a` — port(cli): bambu-cli tree from master onto `v02.08.02.61`
- `427b51399` — port(cli): re-apply `add_subdirectory(cli)` hooks
- `02bf7265c` — build: re-apply the carried CMake portability delta
  (narrowed for 2.08.02.61)
- `9458735f7` — build(deps): rewrite the ffmpeg prebuilt's relative
  pkg-config prefix

Base tag: `v02.08.02.61` (`926a71925`). Rollback tag:
`archive/v2.07.01-cli` (`570ffbe03`). Port branch (this entry):
`port-cli-v2.08.02`.

### Addendum (2026-08-24, same day) — install target + promotion

Two follow-ups landed after the port entry above was first written, so
its "not yet promoted" wording no longer holds.

**`66dfe6b21` — install target.** The `# --- Install (out of scope for
v1) ---` placeholder at the end of `src/cli/CMakeLists.txt` is gone.

    cmake --install <build> --config Release --component bambu-cli --prefix <dir>

stages **12 files / 16.3 MB**: `bambu-cli.exe` plus `TKBRep`, `TKCDF`,
`TKernel`, `TKG2d`, `TKG3d`, `TKGeomBase`, `TKLCAF`, `TKMath`,
`msvcp140`, `vcruntime140`, `vcruntime140_1`. The set is computed by
`file(GET_RUNTIME_DEPENDENCIES)` walking the real PE import graph at
install time, not hardcoded, so an OCCT bump cannot silently produce a
broken payload. Cross-checked against an independent `dumpbin`
dependency walk — same 11 DLLs.

Scale of what this replaces: the `POST_BUILD` step mirrors the entire
deps `bin/` directory next to the exe, so the raw build output is
~259 MB (56 DLLs plus `openssl.exe`, `ffmpeg.exe`, `tiff*.exe`,
`vdb_print.exe`). Only 16.3 MB of it is reachable from `bambu-cli.exe`.

Two non-obvious constraints, both learned by hitting them:

- The rules live in a **COMPONENT**. A bare `cmake --install` runs every
  rule in the project, including the GUI's
  `install(DIRECTORY resources ...)`, whose DESTINATION is baked at
  configure time and ignores `--prefix`; it fails trying to write
  `C:/Program Files/BambuStudio/resources`.
- `cmake_policy(SET CMP0087 NEW)` is mandatory. The file declares 3.13
  compatibility, so without it `$<TARGET_FILE:bambu-cli>` inside
  `install(CODE)` arrives as an unexpanded literal.

`InstallRequiredSystemLibraries` is deliberately unused: the MSVC
runtime DLLs live in the deps `bin/` dir and are resolved by the same
walk, so the staged directory runs without the VC++ redistributable.

Verified: staged copy runs from an unrelated cwd under a stock PATH
(`--version`, `project init`, `--json inspect`, `plate list`, all exit
0); `cli_tests` still 471 / 4406 green after the change.

**Promotion.** `master` was moved from `570ffbe03` to `66dfe6b21`, so it
now tracks `v02.08.02.61` per the standing policy. Not a fast-forward —
the port begins at the upstream tag, so the histories are separate; the
old tip is preserved by `archive/v2.07.01-cli`.

**Deployment.** `C:\Users\ildar\Documents\bambu-cli-bin\` (expected by a
separate local app) did not survive the Windows reinstall and was
recreated by pointing `--prefix` at it. Verified in place. There is no
automatic sync — re-run the install after any rebuild the consumer
should pick up.

**Pushed 2026-08-24.** Order: rollback tag `archive/v2.07.01-cli` first
(it is the only thing keeping the overwritten `570ffbe03` reachable on
the remote), then `master` with `--force-with-lease`
(`570ffbe03...1f3e42224`, forced update), then `port-cli-v2.08.02`.
Verified with `git ls-remote`. The stale `port-cli-v2.08` beta branch
and `port-cli-v2.07.01` are still on the remote; retiring them means
deleting remote branches and was not authorised.

## 2026-12-03 — Port to upstream v02.09.02.62 (latest GA)

**Status: green, signed off in Bambu Studio (opened + sliced),
promoted and pushed 2026-12-03.** The bambu-cli project now sits on
upstream tag `v02.09.02.62` (`23a337589`), published 2026-11-24 and
marked prerelease=false, on branch `port-cli-v2.09.02`. `master` is
this port; see "Promotion + push" below.

### Why now

The 2.09 line went GA: `v02.09.01.70` (2026-11-03), then
`v02.09.02.62` (2026-11-24). The 2.08.03 / 2.08.04 releases in between
were betas and are skipped per the standing policy ("`master` tracks
the latest GA release"). `v02.09.01.70` is an ancestor of
`v02.09.02.62`, so going straight to the latest loses nothing.

`v02.09.02.62` descends linearly from `v02.08.02.61` (merge-base is the
old tag itself), 2,036 upstream commits.

### Method

Branch `port-cli-v2.09.02` from the tag, then cherry-pick the ten
commits `v02.08.02.61..a49bfacce` **verbatim** — so their subjects
still say "v02.08.02.61"; they describe what each commit does, and the
base is recorded here. Two conflicts, both "upstream appended a line
where ours goes", resolved by keeping both:

- `.gitignore` — upstream added `DeviceWebHtml/tools/out/`.
- `tests/CMakeLists.txt` — upstream added
  `add_subdirectory(material_color_label)`; ours now follows it.

`deps/FFMPEG/FFMPEG.cmake` auto-merged. Upstream restructured the MSVC
branch (URL now chosen per platform for ARM64); the `fix_pc_prefix`
step still runs inside that branch, after the archive copy.

### API-surface audit (v02.08.02.61 → v02.09.02.62)

Every libslic3r header `src/cli` / `tests/cli` includes was diffed;
`removed` lines were checked against both trees:

- `load_bbs_3mf` and the `Model` 3MF loader — three new **trailing,
  defaulted** parameters (`has_textures`, `has_unit`,
  `ExternalMixedFilamentInfo* external_mixed`). Source-compatible.
  `StoreParams` gains `qualified_assembly = false`. New free functions
  `is_bbs_project_3mf`, `stop_backup`.
- `Arrange.hpp` — one `std::cout` became `BOOST_LOG_TRIVIAL`.
  `Orient.hpp`, `ModelArrange.hpp`, `STL.hpp`, `PNGReadWrite.hpp`,
  `Semver.hpp`, `miniz_extension.hpp`, `Http.hpp` — **unchanged**.
- Removals, none used by `src/cli` or `tests/cli`: `ExtruderMax` and
  the zero-arg `get_extruders()` (`Model.hpp`); `get_filament_orders`,
  `reset_project_embedded_presets` (`Preset.hpp`); `has_any_issue`
  (`TriangleMesh.hpp`); `nvtE3DHighFlow`,
  `repair_nil_filament_max_volumetric_speed`,
  `update_values_from_multi_to_multi_2`, `nozzle_type` from the static
  config struct (`PrintConfig.hpp`); the logging helpers
  (`set_logging_level` & co., now in the new `Log.hpp`) and
  `PathSanitizer` (`Utils.hpp`).
- `LogSink.hpp` renamed `get_log_filaname_format` →
  `get_log_filename_format(log_dir, ...)` and added
  `is_consuming_on_this_thread()`. `stubs_for_libslic3r.cpp` defines
  no `LogSink` members — it stubs the `Http` / `BBL_Encrypt` symbols
  `LogSink.cpp` pulls in, and `Http.hpp` is byte-identical — so the
  stubs still cover the link. Confirmed by a clean `bambu-cli` link.

**Zero changes were needed to `src/cli` or `tests/cli` source**, for
the third port running. `git diff master HEAD -- src/cli tests/cli` is
empty.

### Carried non-CLI delta — unchanged

Same set as 2.08.02.61: 2 hooks, 10 `cmake_minimum_required` bumps,
the `deps/CMakeLists.txt` policy line, `.gitignore`, the ffmpeg fix.
All ten bumped sub-projects still declare below 3.5 at this tag, so
all ten still apply. (Observation, not changed: `src/clipper` also
declares 2.8.12 and was not in the set at 2.08 either. Harmless under
CMake 3.31; it would matter only under CMake 4.)

### Build environment changes

- **Deps rebuild was mandatory.** New dependency **OpenMeshCraft**
  (mesh booleans): `src/CMakeLists.txt` hard-errors without it unless
  `SLIC3R_ALLOW_MCUT_BOOLEAN=ON`. Recipe changes to OpenSSL, TBB, GMP,
  MPFR, Assimp, JPEG, OpenCV (ARM64/ARM64EC support plus security
  patches; the x64 paths are unchanged). Boost stays 1.84.
- Deps: `C:\Users\ildar\Documents\BambuStudio_dep_v20902` (946 MB),
  built from `deps/build_v20902` in ~15 min.
- Build dir: `build_v20902`, same flags as `build_v20802`. Configure +
  `bambu-cli` + `cli_tests` took ~5 min.
- **Trap: launch builds from the Windows PATH, not Git Bash.** In Git
  Bash `perl` resolves to Git's `/usr/bin/perl`, not Strawberry, and
  OpenSSL's `perl Configure` needs Strawberry. The deps build ran
  through a `.bat` that calls `VsDevCmd.bat -arch=x64 -host_arch=x64`
  (as `build_win.bat` does) with the machine+user PATH; its log
  confirms `C:\Strawberry\perl\bin\perl.exe`.
- **New upstream test linkage.** `tests/CMakeLists.txt` now gives the
  `test_common` INTERFACE target `/FORCE:UNRESOLVED` on MSVC (plus
  libcurl and OpenSSL). `cli_tests` links `test_common`, so it
  inherits the flag: a symbol missing from the stubs would now link
  with `LNK4088` instead of failing. This build produced **zero** LNK
  diagnostics. `bambu-cli.exe` does not link `test_common`, so it
  remains the strict link check of `bambu_cli_core`. Future ports:
  grep the `cli_tests` link output for `LNK4088`.

### Test counts

- `cli_tests`: **471 cases / 4406 assertions, all green** — 2 runs,
  one with `--order rand`. Identical to the 2.08.02.61 port.
- E2E smoke: `project init --template tests/cli/fixtures/test_reference.3mf`,
  then `inspect` → plates:1 objects:1 filaments:4; re-init from the
  CLI's own output → identical counts; `--json inspect` well-formed;
  `plate list` OK; all exit 0.

### Install + deployment

`cmake --install build_v20902 --config Release --component bambu-cli`
now stages **13 files / 17.1 MB**. The new one is **`libgmp-10.dll`**,
a direct import of `bambu-cli.exe` in 2.09 (confirmed independently
with `dumpbin /dependents`), found by the runtime-dependency walk
without any change to the install rules. The other 12 names are
unchanged.

The staged copy was verified from an unrelated cwd under a
System32-only PATH (`--version`, `project init`, `--json inspect`,
`plate list`, all exit 0), then installed over
`C:\Users\ildar\Documents\bambu-cli-bin\` and verified in place.
Rollback for the consumer: re-run the install from `build_v20802`,
which still exists (it leaves an unused `libgmp-10.dll` behind).

### Smoke-gate (Layer 2 / Bambu Studio)

`[x]` — **signed off 2026-12-03.** `bcli_smoke.3mf`, produced by the
deployed `v02.09.02.62`-built CLI, was opened by the user in Bambu Studio
02.09.02.62 (installed `bambu-studio.exe` FileVersion `02.09.02.62` —
host version matches the port's base tag exactly), looked correct, and
**sliced successfully**. As with 2.08.02.61, the slice is the
load-bearing part: it drives config resolution, per-object overrides and
geometry through the full BS pipeline, not just the 3MF parser.

Artifacts: `C:\Users\ildar\Documents\bambu-cli-signoff\v02.09.02.62\`
(the 2.08.02.61 artifact one level up is untouched).
`bcli_smoke.3mf` was generated by
`bambu-cli-bin\bambu-cli.exe` running steps 2–14 of
`docs/cli/manual-test.md`: 28 invocations (the same 16 mutating ops in
steps 2–12 as last time, plus the list/inspect checks and steps 13–14),
0 failures; full output in `run.log` there. Final state as the recipe
specifies: 2 plates (`Plate 01 test`, `FinalLayout`), 2 objects
(`000_01_test_cylinder`, `000_01_test_bambu_cube`), both extruder 4, 4
filament slots; project `line_width` set (0.5) and then unset.

**Scope of this sign-off:** the Step 15 final-state check, same as
2.08.02.61. New this time: a snapshot was saved after every step that
has a `[BS layer-2 check]` — `step02_init`, `step03_two_plates`,
`step04_four_objects`, `step06_project_line_width`,
`step07_object_line_width` (`.3mf`) — so the per-step intermediate
visuals are now *checkable*. They were NOT reviewed in BS as part of
this sign-off.

### Promotion + push (2026-12-03, user-approved)

`master` was moved from `a49bfacce` to `6c0f53b0e` (the sign-off
commit) and published in the required order:

1. `git push origin archive/v2.08.02-cli`: the rollback tag went FIRST,
   because it keeps `a49bfacce` (the commit the force-push overwrites)
   reachable on the remote.
2. `git push --force-with-lease=master:a49bfacce origin master`
   (`a49bfacce...6c0f53b0e`, forced update). It is not a fast-forward
   because the port begins at the upstream tag. The lease was pinned to
   the explicit old SHA rather than to the remote-tracking ref.
3. `git push -u origin port-cli-v2.09.02`.

Verified with `git ls-remote`:
- `master` and `port-cli-v2.09.02` are both at `6c0f53b0e`.
- `archive/v2.08.02-cli` is annotated tag object `3a3727056`, which
  peels to `a49bfacce`.

The Git Credential Manager login was still cached from the 2026-08-24
session, so all three pushes ran from a non-interactive shell; no
terminal was needed this time. Commits pushed after this one move both
branches by fast-forward.

**Old-branch cleanup (same day, user-approved).** The superseded port
branches were retired, each preserved by a tag before deletion:

| Branch | Tip | Preserved by |
|---|---|---|
| `port-cli-v2.08.02` | `a49bfacce` | `archive/v2.08.02-cli` (same commit) |
| `port-cli-v2.07.01` | `486a702ad` | `archive/v2.07.01-cli` (an ancestor of `570ffbe03`) |
| `port-cli-v2.08` | `2e8ac75e6` | new tag `archive/v2.08.00-beta-cli` |

The new `archive/v2.08.00-beta-cli` tag (the stale `v02.08.00.50` beta
port, never promoted) was pushed first. Then all three remote branches
were deleted in one push, each with a `--force-with-lease` pinned to the
tip above. The local `port-cli-v2.08.02` was deleted as well.

Verified with `git ls-remote`: the only port branches left are `master`
and `port-cli-v2.09.02`. The fork's unrelated remote branches were not
touched.

The `v20802` deps/build pair is still on disk as the consumer's rollback
build.

### Commits

- `07295de7b` — port(cli): bambu-cli tree (cherry-pick of `d20120c3a`)
- `31ba84747` — port(cli): re-apply `add_subdirectory(cli)` hooks
- `33923fe5f` — build: carried CMake portability delta
- `195730d2f` — build(deps): ffmpeg pkg-config prefix fix
- `47babd3c9` … `4e3c87481` — the six 2.08.02.61-era docs/install
  commits, replayed unchanged
- `40ed79b77` — docs(cli): this port entry and the 2.09 build environment
- `6c0f53b0e` — docs(cli): the Bambu Studio sign-off (the commit
  promoted to `master`)
- the push record above, committed after the push

Base tag: `v02.09.02.62` (`23a337589`). Rollback tag:
`archive/v2.08.02-cli` (`a49bfacce`). Port branch (this entry):
`port-cli-v2.09.02`.

## 2026-12-03 — macOS arm64 build of the v02.09.02.62 port

**Status: green on macOS.** The same `master` tree was built and tested
on the Mac (Apple Silicon, CMake 4.3.2, Ninja, Apple clang 21 from
Command Line Tools 27.0). It needed two source fixes. Both are latent
issues the Windows build cannot hit.

### Fixes

- `65dfe49d4`: **`bambu-cli` is a plain executable on macOS.**
  `BuildMac.sh` configures with `-DCMAKE_MACOSX_BUNDLE=ON`, which made
  the CLI a `bambu-cli.app` bundle. The install rule from `e1951b955`
  (`install(TARGETS bambu-cli RUNTIME DESTINATION .)`) is then a
  configure error ("no BUNDLE DESTINATION"). The fix sets
  `MACOSX_BUNDLE FALSE`. The Mac binary is now
  `build/arm64/src/cli/bambu-cli`. This has no effect on Windows.
- `0a448b011`: **`cli_tests` aborted at exit** (code 134, "mutex lock
  failed") after every test had passed, so CTest failed `cli:all`. The
  cause was in `fresh_temp_path()`: it registered its temp-path cleanup
  with `std::atexit` before the cleanup's function-local mutex and
  vector were first constructed. Those statics were therefore destroyed
  before the handler ran. MSVC tolerates locking a destroyed mutex;
  libc++ throws. (MSVC does not crash, but the cleanup did nothing
  there either. See the Windows re-verify entry below.) The statics
  are now constructed before the handler is registered. The hook came
  from `a1e166df1` (2026-07-15, under `archive/v2.07.01-cli`), carried
  in by `07295de7b`.

### Build environment (Mac)

- **SDK trap.** Command Line Tools 27 point `MacOSX.sdk` at 27.0. Its
  libc++ warns that deployment targets below 11.0 are unsupported, and
  TBB builds with `-Werror`, so the deps build fails.
  `deps/CMakeLists.txt` forces the deps target to 10.15, which means
  `BuildMac.sh -t 11.0` does not help. Workaround: export
  `SDKROOT=/Library/Developer/CommandLineTools/SDKs/MacOSX26.5.sdk` for
  the deps build and for the slicer configure and build.
- Deps rebuilt in `deps/build/arm64` (OpenMeshCraft, as on Windows).
- CMake 4 needs `-DCMAKE_POLICY_VERSION_MINIMUM=3.5`, because
  `src/clipper` and `tests/cpp17` still declare a minimum below 3.5.

### Test counts

- `cli_tests`: **471 cases / 4406 assertions, all green, clean exit**.
  This matches Windows. `ctest -R cli:all` (random order) passed on 2
  runs, plus one direct default-order run.
- E2E smoke tests, all exit 0:
  - A fresh project: `project init`, `plate add`, `object add`,
    `config set` ×3 and `project info set --title`. `inspect` then
    reported plates:2 objects:1 filaments:4, and the config values were
    present in `Metadata/project_settings.config`.
  - `project init --template` from the reference fixture, then
    `inspect` → plates:1 objects:1 filaments:4.

### Self-contained install on macOS (fixed the same day)

The first Mac build linked two dylibs from outside the deps bundle:
`libzstd` from a miniconda install (`@rpath/libzstd.1.dylib`) and
`libImath-3_2` from Homebrew. The output of
`cmake --install --component bambu-cli` died in `dyld` (exit 134),
because the install rewrites the rpath to `@executable_path/../Frameworks`
(the GUI bundle's rpath, top-level `CMakeLists.txt`).

**Root cause.** Neither dylib supplies a single symbol. `nm -m -u` lists
no import from either; ld64 records every dylib on the link line by
default. They reach the link line by two routes:

- **Imath 3.** `cmake/modules/FindOpenVDB.cmake` (upstream, unchanged)
  tries `find_package(Imath CONFIG)` before the deps bundle's static
  IlmBase 2.5, and found Homebrew's. OpenVDB 8.2 uses its own
  `openvdb::math::internal::half`, so nothing calls into Imath.
- **zstd.** The deps bundle's `boost_iostreams-config.cmake` does
  `find_dependency(zstd)`, because the deps build found a zstd (here
  miniconda's) and built Boost's zstd filter. The CLI never uses that
  filter, and `libblosc.a` carries its own zstd.

**Fix.** Both changes are in `src/cli/CMakeLists.txt` and apply to
Apple only:

- `bambu-cli` links with `-dead_strip_dylibs`. The binary now loads only
  `/usr/lib` and `/System` libraries. AppKit, bz2 and lzma dropped out
  too, since they were unused as well.
- **Install guard.** A macOS `install(CODE)` runs
  `file(GET_RUNTIME_DEPENDENCIES)` on the staged copy. If it loads
  anything outside `/usr/lib` and `/System/Library`, the install fails
  with the offending names rather than staging a binary that cannot
  start. The guard was checked both ways:
  - Before the fix, it failed the install, naming the Homebrew Imath
    (resolved) and `@rpath/libzstd.1.dylib` (unresolved).
  - After the fix, the install passes.

The macOS install stages 1 file, `<prefix>/bambu-cli` (63.7 MB). There
is nothing else to stage, because every dependency is static. The
staged copy was run from `/` under `env -i PATH=/usr/bin:/bin`:
`--version`, the full smoke sequence above and `--json inspect`, all
exit 0. `cli_tests` stayed green (471 / 4406, clean exit; CTest
`cli:all` passed). The Mac deployment at `~/Documents/bambu-cli-bin/` is
now installed with:

```
cmake --install build/arm64 --component bambu-cli --prefix ~/Documents/bambu-cli-bin
```

Not changed: `cli_tests` still lists Imath on its link line (it prints an
ld version warning). It is never installed, so this is harmless. The deps
bundle's Boost.Iostreams still depends on whatever zstd the deps build
found. That matters only to a consumer that uses the zstd filter.

## 2026-12-03 — Windows re-verify after the macOS fixes (`39703b48e`)

**Status: green on Windows, no redeploy needed.** `master` and
`port-cli-v2.09.02` were fast-forwarded from `d4311a92a` to `39703b48e`
(the five macOS commits above). The working tree was clean. Then
`build_v20902` was rebuilt and re-tested, using the usual recipe: the
same `.bat` / VsDevCmd setup, VS-bundled CMake 3.31.6, and
`--parallel 2`, building only `bambu-cli` and `cli_tests`.

### Build

- **Configure:** a clean regenerate. The only diagnostics are the usual
  third-party ones: `cmake_minimum_required` deprecations, plus
  OpenVDB and CGAL find-module warnings. None come from `src/cli` or
  `tests/cli`.
- **Changes that reach Windows:** only `0a448b011`
  (`tests/cli/test_helpers.cpp`). The `src/cli/CMakeLists.txt` changes
  are inside `if(APPLE)`, or set `MACOSX_BUNDLE FALSE`, which Windows
  ignores.
- **`cli_tests`:** `test_helpers.cpp` recompiled and `cli_tests.exe`
  relinked. The `cli_tests` and `bambu-cli` link logs contain no
  `LNK4088` and no `LNK` codes at all.
- **`bambu-cli.exe`:** relinked anyway, because every configure
  regenerates `build_v20902/src/libslic3r/BuildInfo.cpp`, which holds
  the build time and commit. The result differs from the deployed
  `bambu-cli-bin\bambu-cli.exe` in only 4 bytes: the link timestamp in
  the PE header and in the debug directory. The BuildInfo strings are
  not in the binary at all; `/OPT:REF` drops them, since nothing in
  `src/cli` calls `build_time()` / `build_commit()`. So the deployed
  binary was left as it is.

### Tests

- `cli_tests`: **471 cases / 4406 assertions, all green, exit 0**, with
  the `PATH` from CLAUDE.md.
- **Temp cleanup, compared against the old binary.** The pre-fix
  `cli_tests.exe` (`d4311a92a`) was saved before the rebuild, and both
  were run the same way. `%TEMP%` was compared before and after each
  run:

  | Binary | Result | `bambu_cli_test_*` left by the run |
  |---|---|---|
  | `d4311a92a` (old order) | 471 / 4406, exit 0 | 1: `…_157_bakswap.3mf` (8 bytes) |
  | `39703b48e` (fixed) | 471 / 4406, exit 0 | 0 |

  So `0a448b011` fixes Windows too, not only macOS. MSVC does not
  crash on the old order, but the atexit cleanup silently did nothing:
  the handler ran after the registry vector was destroyed, and it
  swapped out an empty list. On Windows exactly one path per run
  depends on that cleanup. It comes from the `atomic_copy: squatted
  .bak path ...` test (`tests/cli/roundtrip/test_save_atomic.cpp:95`).
  Its own `fs::remove(dst, ignore)` (line 119) runs while the
  `std::ifstream in` from line 112 is still open. Windows refuses to
  delete an open file, and the error is ignored. The file is closed by
  the time exit cleanup runs, so a working handler removes it, which
  the fixed one does. Not changed: the test still leaves the deletion
  to the exit handler. Scoping `in` would let the test clean up after
  itself.
- Older `bambu_cli_test_*` leftovers from earlier runs today (16) are
  still in `%TEMP%`. A complete run of either binary does not produce
  them, so they likely come from interrupted runs. They are safe to
  delete.

### Install

`cmake --install build_v20902 --config Release --component bambu-cli
--prefix <scratch>` staged **13 files, 17,978,272 bytes (17.1 MB)**,
the same file set as `bambu-cli-bin`. All 12 DLLs are byte-identical;
`bambu-cli.exe` differs only by the link timestamp noted above.

## 2026-12-04 — Three CLI fixes: placement, UTF-8 arguments, log output (`bambu-cli 0.2.0`)

These came out of reviewing the agent guide for building 3MFs from STLs
(`docs/cli/3mf-from-stl-guide.md`, added in the same change). Each was
reproduced with the deployed binary before it was fixed. `--version` now
prints `bambu-cli 0.2.0`, so a caller can tell a fixed binary from an old
one.

### 1. `object add` placed off-centre STLs wrongly

- **Cause.** `load_stl` centres the mesh and keeps the STL's bounding-box
  centre `c` in the volume offset. The GUI then calls
  `ModelObject::center_around_origin()` on import (`Plater.cpp`), which
  moves `c` out of the volume. The CLI never did, and computed placement
  from the centred mesh. So `c` was silently added to every pose:
  - auto mode: the part sat off the plate centre by `c.xy` and floated by
    `c.z` (an STL modelled on z=0 floated by half its height);
  - manual mode: rotation and scale pivoted about the STL origin, and the
    off-bed check tested a box that was not where the part went. A part
    could pass the check and still land off its plate.
  The committed fixture STLs are all origin-centred, which hid it. Most
  real exports are not: in a sample of 60 abox STLs, 31 were off-centre in
  XY and most sat well away from z=0.
- **Fix** (`src/cli/project_ops.cpp`, `add_object_to_plate`). Call
  `center_around_origin(false)` on the scratch object after `load_stl`, as
  the GUI does, then `invalidate_bounding_box()`: `ModelObject::translate`
  leaves the raw-mesh bbox cache stale, and the deep copies inherit it. The
  bbox now comes from `raw_mesh_bounding_box()`.
- **New semantics.** Auto mode: centred on the plate and resting on the
  bed, whatever the STL origin. Manual mode: `translate` is where the
  centre of the part's bbox goes, and `rotate` / `scale` act about that
  centre. The instance matrix is still T·R·S, as the M6 spec says, and the
  off-bed check (scaled footprint before rotation) now measures the real
  placement. The `--translate` / `--rotate` / `--scale` help says so.
- **abox A/B.** Seven real kits (abox, bbox, cbox, dbox, sbox; 125 parts)
  were built through abox's own `threemf_builder.build_3mf` with the old
  and the new binary. Every part kept its plate, and every world bbox
  matched to within 0.0046 mm. abox always finishes with drop-to-bed,
  center or arrange, and its manual parts sit at the bed centre, so its
  output does not change.

### 2. Non-ASCII command-line arguments failed on Windows

- **Cause.** `main(int, char**)` receives the ANSI code page. A title with
  an en dash or `×` was stored as invalid UTF-8, and the post-save guard
  then failed to re-load it: exit 8 (the Phase G symptom). Characters
  outside the code page were lost outright. Paths with such characters
  could not be opened at all.
- **Fix.**
  - `src/cli/main.cpp`: `boost::nowide::args` rebuilds `argc` / `argv` as
    UTF-8 from the UTF-16 command line, and
    `boost::nowide::nowide_filesystem()` makes `boost::filesystem::path`
    read narrow strings as UTF-8. Both are what the GUI does at startup.
    `TMPDIR` is read with `boost::nowide::getenv`.
  - Every narrow file open in `src/cli` now takes UTF-8:
    - four `std::ifstream`s became `boost::nowide::ifstream`;
    - two `mz_zip_reader_init_file` calls (miniz's ANSI `fopen`) became
      `Slic3r::open_zip_reader` / `close_zip_reader`;
    - `flush_to_disk` uses `_wsopen_s`.
  - The thumbnail guard's comment claimed `open_zip_reader` "may fail on
    8.3 shortname paths in TEMP". An 8.3 path is ASCII, and the rest of
    the guard already used `open_zip_reader` on the same paths. The
    comment and its echo in `commands/project.cpp` are gone.
- **Tests.** `spawn_cli` now hands args to `CreateProcessW` as UTF-16, the
  way a shell does. Before, it passed narrow args, which went through the
  ANSI code page and came back intact by accident: that is why commit
  `cddaaa4b4` found the argv bug impossible to reproduce. The two existing
  non-ASCII e2e cases now exercise the real path.

### 3. A libslic3r log line corrupted `--json` stdout

- **Cause.** No Boost.Log sink was installed, so Boost.Log's fallback sink
  printed every record to **stdout**. `plate arrange` logs an error
  record (no resources dir in the CLI), so `json.loads(stdout)` failed.
- **Fix** (`src/cli/main.cpp`). A synchronous `text_ostream_backend` sink
  on `std::clog` (stderr), formatted as `bambu-cli: [<severity>] <msg>`.
  The default level is fatal-only. `--verbose`, until now a hidden no-op,
  raises it to info and is listed in `--help`. Like `--json`, it must come
  before the command group.

### Verification (Windows, `build_v20902`)

- Build: `bambu-cli` and `cli_tests`, `--parallel 2`, no `LNK4088`.
- `cli_tests`: **479 cases / 4488 assertions, all green, exit 0**, twice.
  That is the 471 / 4406 baseline plus eight new cases:
  - `unit/test_object_placement.cpp` (5): auto, translate, rotate+scale
    about the centre, the off-bed check, and a save/load round trip, all
    with generated off-centre boxes;
  - `e2e/test_cli_utf8_and_logging.cpp` (3): non-ASCII paths and names on
    the command line, and clean `--json` stdout with and without
    `--verbose`.
  No `bambu_cli_test_*` left in `%TEMP%`.
- **Red checks.**
  - The new and updated e2e cases, run against the old 0.1.0 exe: 5 of 5
    fail, the em-dash title with `invariant_violation` as in Phase G.
  - The placement unit tests on the old placement code: 4 of 5 fail. For
    example, the raised corner box came out centred at (148, 138) with its
    bottom at z = 35. The round-trip case passes either way by design.
- **Guide checks** through the installed exe:
  - the `where.py` world-bbox report shows every part on the bed and on
    its plate, and an auto-added raised corner box lands exactly on the
    plate centre;
  - `--json project apply` with `plate.arrange` gives one JSON document
    on stdout and an empty stderr;
  - from PowerShell, a Cyrillic / `×` folder, an en-dash file name and a
    `×` / en-dash / umlaut title round-trip exactly.
- Install: `cmake --install build_v20902 --config Release --component
  bambu-cli --prefix <scratch>` stages **13 files, 18,008,992 bytes**. It
  is the same file set as before, with all 12 DLLs byte-identical; only
  `bambu-cli.exe` grew, by 30,720 bytes.
- **Deployed 2026-12-04** to the Windows `bambu-cli-bin` (the downstream
  consumer): 13 files, 18,008,992 bytes, only `bambu-cli.exe` changed.
  The 0.1.0 copy is kept in `bambu-cli-bin.0.1.0`.

### Verification (macOS, `build/arm64`)

- The build had no new warnings in `src/cli` or `tests/cli`.
- `cli_tests` passed 479 / 4488, exit 0, and `ctest cli:all` (random
  order) passed.
- The install guard passes and stages one self-contained file. The Mac's
  `bambu-cli-bin` now holds that 0.2.0 build.
- The guide checks were repeated. The abox A/B covered 7 kits, 111
  parts, with no plate changes and a max difference of 0.0001 mm. It
  covered abox, bbox and dbox only: cbox and sbox STLs are not exported
  on the Mac.
- It led to three guide clarifications:
  - `bambu_cli_path()` needs its path constants;
  - the separators in `config list` output;
  - `--changed-only` hides keys set to their default.

## 2026-12-11 — Per-plate pause at layer (`bambu-cli 0.3.0`)

Plan: `docs/superpowers/plans/2026-12-11-plate-pause-at-layer.md`
(revision 4). Uncommitted at the time of this entry. Pauses go through
libslic3r's own `Model::plates_custom_gcodes` and `store_bbs_3mf`; no
upstream change.

### Feature

- **Commands:** `plate add-pause <in> --plate <name> [--layer N,...]
  [--z MM,...]`, `plate remove-pause ... (--layer / --z | --all)` and the
  read-only `plate list-pauses <in> [--plate <name>]`.
  - `--layer N` pauses before layer N (N >= 2), stored at the layer top
    `first + (N-1)*h`.
  - `--layer` needs a regular grid. It is refused with exit 7 "use --z"
    under raft, precise Z, an object layer-height override, a variable
    profile, a height range, multi-nozzle-diameter mode, or a missing
    `layer_height`.
  - Add checks run in plan order: usage (1), plate (6), grid-dependent
    usage (1), state (7), grid (7), top layer (7), conflicts (5 for a
    pause, 7 for another item type).
  - `list-pauses` reports every per-layer item with a status:
    `above_top` > `off_grid` > `layer_unknown` > `ok`.
- **Manifest ops** `plate.add-pause` / `plate.remove-pause` (`plate`,
  `layers`, `z`, `all`). After the op loop, and on `--dry-run`, the pauses
  the run added are re-checked against the final state. A failure is exit 7
  with the add step's `step` / `op`.
- **`inspect`** gains `pause_count` (project-wide); its text adds
  `pauses: N`.
- `run_mutation` gains a `MutationOutput{message, data}` overload for the
  pause verbs' JSON `data`.

### Two pre-existing bugs fixed

- **Save crash.** `store_bbs_3mf` null-dereferences `machine_pause_gcode`
  (or `template_custom_gcode`) when the key is missing and a pause (or
  template) item exists. This affected GUI-authored pauses too.
  - `save_project` now refuses such a project first with exit 7,
    `machine_pause_gcode missing; plate <n> has pause items`, leaving no
    scratch file.
  - Project-level `config unset` of either key, and `config set` of an
    empty `machine_pause_gcode`, are refused with exit 7 while matching
    items exist. This covers single and batch forms.
- **`plate remove` left pauses on the wrong plate.** It now re-keys
  `plates_custom_gcodes`: drop the removed plate's entry, shift higher
  keys down, drop orphans. `plate add` clears an orphan entry at its new
  index. The GUI's `delete_plate` still has this bug, so this is an
  intentional divergence (`open-items.md`).
- Logged, not fixed (`open-items.md`): `plate remove` leaves the removed
  plate's `wipe_tower_x/y` entry; later plates' thumbnails shift in
  unsliced projects; plate verbs need a `--plate-index`.

### Version

- `src/cli/main.cpp`: `bambu-cli 0.2.0` → `0.3.0`. No test asserts the
  string (`test_json_and_exit_codes.cpp` checks only the exit code).

### Verification (Windows, `build_v20902`)

- Build: `bambu-cli` and `cli_tests`, `--parallel 2`, exit 0, no compile
  errors, no `LNK4088`.
- `cli_tests`: **571 cases / 5598 assertions, all green, exit 0** (580 /
  5776 after the review addendum below). That
  is 479 / 4488 plus 92 new cases in 8 files:
  - `unit/test_plate_pauses.cpp` (38), `unit/test_apply_pauses.cpp` (15),
    `unit/test_custom_gcode_plates.cpp` (10);
  - `e2e/test_plate_pauses.cpp` (10), `e2e/test_apply_pauses.cpp` (8),
    `e2e/test_custom_gcode_config.cpp` (5);
  - `roundtrip/test_custom_gcode_save.cpp` (4),
    `roundtrip/test_plate_pauses_save.cpp` (2).

  The run left no new `bambu_cli_test_*` in `%TEMP%`.
- **Smoke, real binary.** Scratch project from `tests/cli/fixtures/reference.3mf`
  (0.2 mm layers, `M400 U1`) plus `cube.stl` (10 mm, top layer 50) and
  `cylinder.stl`:
  - `--version` → `bambu-cli 0.3.0`.
  - `add-pause --layer 13` → `layer 13 (z 2.6)`. `--json add-pause --layer
    20,40 --z 1.0` → `pauses` at layers 5 / 20 / 40, z 1 / 4 / 8.
  - `list-pauses --json` → `ok` items with `layer` and `z`. `inspect
    --json` → `pause_count: 5`.
  - Refusals, each with the expected exit:
    - `--layer 1`: 1;
    - a repeat of layer 13: 5;
    - `--z 2.65`: 1, naming 2.6 (layer 13) and 2.8 (layer 14);
    - `--z 0.2`: 1;
    - `--layer 9999`: 7, top layer 50;
    - unknown plate: 6;
    - `--layer 6 --z 1.2`: 1, same layer;
    - `config unset` of `machine_pause_gcode`, or `config set` of it to
      empty: 7;
    - `--layer` after an object `layer_height` override: 7 "use --z".
      `list-pauses` then shows `layer_unknown`.
  - `remove-pause --layer 20 --z 8` removed two. Exits for bad input: no
    match 6; `--layer 1` 1; `--all` with `--z` 1; no target 1. `--all` on
    a plate without pauses: exit 0, `removed: []`.
  - `plate remove` of an emptied middle plate moved the third plate's
    pause to plate 2, as did the manual-test Step 25 recipe. Its saved
    `custom_gcode_per_layer.xml` has `top_z` 2.6 on plate 1 and 4 on
    plate 2, `type="1"`, `gcode="M400 U1"`, mode `MultiAsSingle`.
  - Manifests:
    - add-pause, then `config.set print_sequence "by object"`, under
      `--dry-run`: exit 7, `step: 1`, `op: plate.add-pause`, message
      ending `(re-checked after the last step)`, nothing written;
    - add then remove in one run: exit 0;
    - `"layers": []` and `"layers": [1]`: exit 1.
- Docs: `reference.md` (three verbs, two ops, re-check, `pause_count`,
  refusals, save precheck), a "Pauses" section in
  `3mf-from-stl-guide.md`, `manual-test.md` Step 25, `open-items.md`,
  `architecture.md`.

### Still pending

- **GUI sign-off** (`manual-test.md` Step 25): slider tick, pause G-code,
  GUI-save XML diff, `plate remove` in Bambu Studio. Not done.
- **macOS** build and suite run: not done.
- **Deploy** to `bambu-cli-bin`: not done, and waits for the sign-off.
  The consumer still has 0.2.0.
- orca-cli parity for pauses (`open-items.md`).

### Review addendum (same day)

Five fixes from the final review round:

1. **`--dry-run` now runs the save precheck.** `check_custom_gcode_keys` is
   declared in `io.hpp`; `project apply` calls it after the pause re-check
   on dry and real runs (exit 7, `invalid_state`). `save_project` keeps its
   own call. The `--dry-run` caveat in `reference.md` is gone.
2. **Actionable messages.** The save precheck and the `config set`/`unset`
   refusals name `plate N ('name')` and the next step (`config set ...
   --key machine_pause_gcode`, or `plate remove-pause ... --all`; template
   items: remove them in Bambu Studio). A map key with no plate is named
   `custom G-code map key K (no such plate)`; it is still checked, since
   the exporter writes every key, and any `plate remove` drops it.
3. **Re-check catches a lost grid.** `AddedPause::added_in_grid` (from the
   new `PausePoint::grid`) records that the add ran in grid mode. If the
   plate has left grid mode by the end (a raft, an object layer-height
   override, ...), the re-check fails with exit 7 on the add step:
   `layer mapping changed since the pause was added: <reason>; re-add it
   with --z`. New `plate_grid_blocker` reuses the grid-guard code. A `--z`
   add made in non-grid mode is unaffected.
4. **Text z precision.** New `format_z`: 6 decimals, trailing zeros and
   `.` trimmed (`100.1375`, not `100.138`). Used by every pause message
   and the pause verbs' text output; JSON unchanged.
5. **`list-pauses` status `first_layer`** for an item the slicer fires
   before layer 1: grid mode, in layer 1's window or below (`layer` stays
   1 when exactly on its top); non-grid, at or below the first layer's top
   (+1e-4). Precedence `above_top` > `first_layer` > `off_grid` >
   `layer_unknown` > `ok`.

Docs: `reference.md` (dry-run, precheck and refusal messages, re-check,
statuses, text precision); `3mf-from-stl-guide.md` notes that `status`
describes height only (by-object, spiral vase or an empty pause G-code
still list `ok`; check `config list`).

Verification (Windows, `build_v20902`): build exit 0, no `LNK4088`;
`cli_tests` **580 cases / 5776 assertions, all green**. The 9 new cases:
`unit/test_plate_pauses.cpp` +3 (`first_layer`, `format_z`,
`PausePoint::grid` / `plate_grid_blocker`), `unit/test_apply_pauses.cpp`
+1 (lost grid, four sections), `unit/test_custom_gcode_plates.cpp` +1
(refusal messages), `roundtrip/test_custom_gcode_save.cpp` +1 (orphan key;
the precheck test now asserts the next-step text),
`e2e/test_apply_pauses.cpp` +3 (lost grid incl. `--dry-run`, non-grid
`--z` add unaffected, `--dry-run` save precheck).

## 2026-12-11: plate pauses, review round 4

Another independent review of `43de21cdb` (per-plate pause at layer).
It confirmed the layer math, the top/window handling against
`ToolOrdering::assign_custom_gcodes`, the `plate remove` re-key, manifest
apply ordering and the error envelopes. It found one bug and four smaller
issues, all fixed:

1. **Bug: a raft's lift was ignored.** On a plate without a regular layer
   grid, the top check compared `--z` with the objects' bounding-box top.
   A raft lifts every object layer by its thickness plus the contact gap
   (`Slicing.cpp` `create_from_config`: `object_print_z_min`), so valid
   pauses in the top ~1 mm of a rafted object were refused (exit 7) and
   listed as `above_top`. `make_pause_ctx` now adds each rafted object's
   lift, taken from libslic3r's own `PrintObject::slicing_parameters`
   (the call the GUI's layer editor makes; no upstream change). With a
   raft in `multi_nozzle_diameter_mode` the raft heights depend on the
   slice-time layer grid and automatic raft filament, so the top check is
   skipped there (`PauseCtx::top_known`).
2. **The orphan-key hint looped.** It suggested a standalone `plate add`
   then `plate remove`, but `plate add` saves first and is refused by the
   same check. It now suggests one `project apply` manifest that adds and
   removes a scratch plate.
3. **Guide called `layer_unknown` a problem.** It is the normal status of
   a `--z` pause on a plate without a regular grid; `3mf-from-stl-guide.md`
   and `reference.md` now say so.
4. **Top tolerance used an unused layer height.** `h_max` (half of which
   is the slack above the top) now counts the project `layer_height` only
   for objects that print with it.
5. Header comment for `ListedPlateItem::status` now lists `first_layer`.

Verification (Windows, `build_v20902`): build exit 0, no `LNK4088`;
`cli_tests` **584 cases / 5812 assertions, all green** (+4 cases in
`unit/test_plate_pauses.cpp`: raft lift (project and object), gap
snapping with `independent_support_layer_height` off, an object's
`raft_layers 0` cancelling the lift, raft in multi-nozzle mode; plus
revised `h_max` sections and the orphan hint followed through to a
successful save in `roundtrip/test_custom_gcode_save.cpp`). Binary smoke:
reference + 10 mm cube + `raft_layers 3`: `--z 10.2` and `10.6` added
(were exit 7), `11.2` refused naming the 10.9 mm top, `list-pauses`
reports `layer_unknown`.

## 2026-12-11: plate pauses, Bambu Studio check (Step 25, partial)

Files built with the `build_v20902` binary (working tree including review
round 4) by the `manual-test.md` Step 25 recipe: `apply` exit 0,
`steps_applied: 8`; `list-pauses` printed z=2.6 layer 13 on "Plate 01
test" and z=4 layer 20 on "PauseC", both `ok`; after `plate remove
--name Spacer` and `plate center --plate PauseC`, both pauses stayed with
their plates (now plates 1 and 2). Opened in Bambu Studio by the user:
**check A** (one pause tick per plate at the intended layer, none on
Spacer) and **check D** (after the plate removal, each plate shows only
its own pause) **passed**. Checks B (exported G-code) and C (GUI Save As
XML comparison) were not run.

## 2026-12-11: bambu-cli 0.3.0 deployed and pushed (Windows)

Local `master` was rebased onto `origin/master` (`2a151b810`, the
CLAUDE.md blank-line fix pushed earlier), so the plate-pause commits went
up as a fast-forward: no forced push, no archive tag. Deploy:
`bambu-cli-bin` backed up to `bambu-cli-bin.0.2.0`, then
`cmake --install build_v20902 --component bambu-cli` (exit 0, 13 files,
~18.2 MB). `bambu-cli --version` prints `bambu-cli 0.3.0`. Smoke of the
installed copy with only `System32` on `PATH`: the Step 25 manifest
applied (8 steps, exit 0) and `list-pauses` matched; template
`project init` + `inspect` gave plates 1, objects 1, filaments 4. Mac
build and test of 0.3.0 still to do.

## 2026-12-11: bambu-cli 0.3.0 on macOS

Closes the "Mac build and test of 0.3.0 still to do" above.

- **Pull:** `git pull --ff-only origin master` fast-forwarded the Mac's
  `master` from `2a151b810` to `2d43de2bd` (4 commits: the plate-pause
  plan, feature, review round 4 and the Windows deploy record). No local
  commits, no forced push.
- **Build:** `SDKROOT` pinned to `MacOSX26.5.sdk`, then
  `cmake --build . --target bambu-cli cli_tests` in the existing
  `build/arm64` (CMake 4.3.2, Ninja, Apple clang 21). Exit 0. Ninja
  re-ran CMake by itself for the new test files; no manual reconfigure.
  Only the usual upstream header warnings and the known Imath/zstd
  `ld` version warnings.
- **Tests:** `cli_tests.app/Contents/MacOS/cli_tests`: all passed,
  584 test cases / 5812 assertions, the same as Windows.
- **Deploy:** `~/Documents/bambu-cli-bin` backed up to
  `~/Documents/bambu-cli-bin.0.2.0`, then
  `cmake --install build/arm64 --config Release --component bambu-cli
  --prefix ~/Documents/bambu-cli-bin`: exit 0, one file (`bambu-cli`,
  ~63.9 MB), the Apple install guard passed and `otool -L` lists only
  `/usr/lib` and `/System/Library`. `bambu-cli --version` prints
  `bambu-cli 0.3.0`.
- **Smoke of the installed binary**, all exit 0:
  - Step 25 of `manual-test.md` (CLI part): the 8-op manifest applied
    (`"steps_applied":8`); `list-pauses` printed "Plate 01 test" pause
    z=2.6 layer=13 ok, "Spacer" 0 pauses, "PauseC" pause z=4 layer=20
    ok. After `plate remove --name Spacer` and `plate center --plate
    PauseC`, both pauses were kept and PauseC is plate 2.
  - Fresh project from `build.md` "Post-build smoke": init, plate add,
    object add, three `config set`, then `inspect` gave plates 2,
    objects 1, filaments 4, pauses 0.
- The Bambu Studio layer-2 checks of Step 25 (slider, G-code, GUI save
  round trip) were not run on the Mac.

## 2026-12-16: per-plate custom G-code at layer (bambu-cli 0.4.0, not deployed)

Plan `docs/superpowers/plans/2026-12-16-plate-custom-gcode-at-layer.md`,
steps 1 to 8. New `plate add-gcode` / `plate remove-gcode` and manifest
ops `plate.add-gcode` / `plate.remove-gcode`: a Custom item
(`{z, Custom, 1, "", text}`, `type="4"` in `custom_gcode_per_layer.xml`)
at a layer, with the same `--layer` / `--z` rules, state guards and
conflict checks as pauses, minus `machine_pause_gcode`. `list-pauses`
gives a `custom` item's text (`gcode` in JSON, its first line in text).
Text rules in `src/cli/custom_gcode_text.cpp`: `--gcode` unescapes `\n`,
`\r`, `\\`; `--gcode-file` and manifest `gcode` are verbatim; at most
1023 bytes (the GUI editor's limit); strict UTF-8; no control characters
but tab and newline; no lines starting with a G-code processor tag. The
pause code was refactored into type-generic `add_layer_items` /
`remove_layer_items` / `check_layer_item_z`; `AddedPause` carries its
type, so `apply`'s re-check covers custom items and names
`plate.add-gcode`. Docs: reference, guide (bed-drop recipe),
manual-test Step 26, open-items, architecture.

- **Characterization first.** `unit/test_pause_messages.cpp` pins the
  pause messages and exit codes verbatim; it passed before the refactor
  and still passes after it.
- **Pre-existing test fix.** Under CTest's `--warn NoAssertions`, three
  `unit/test_plate_pauses.cpp` cases failed (setup-only `SECTION`s). Each
  section now asserts `plate_grid_blocker`'s result. The 0.3.0 runs were
  green only because they ran without that flag.
- **Plan correction.** The plan's test example `;CHANGE_LAYER` is not a
  reserved tag: the tags start with a space, so only `; CHANGE_LAYER`
  (at the start of the line) is one. Noted at the end of the plan.

Verification (Windows, `build_v20902`): build exit 0, no `LNK4088`;
`cli_tests --order rand --warn NoAssertions` **632 cases / 6581
assertions, all green** (new: `unit/test_pause_messages.cpp`,
`unit/test_plate_custom_gcode.cpp`, `unit/test_apply_custom_gcode.cpp`,
`e2e/test_plate_custom_gcode.cpp`, `e2e/test_apply_custom_gcode.cpp`,
`roundtrip/test_custom_gcode_layer_save.cpp`). Binary smoke
(`--version` prints `bambu-cli 0.4.0`): reference + 10 mm cube, the
guide's recipe from a file at layer 50 (`line_count` 10) and
`--gcode "M117 hi\nG4 S1"` at layer 13 added; `add-pause --layer 13`
exit 7; `--gcode "; CHANGE_LAYER"` exit 1; `list-pauses` text and JSON
as documented; `remove-gcode --layer 13` then `--all` left no items.

Still to do: GUI sign-off (Step 26, with 0.3.0's open checks B and C),
the printer test of the recipe, the macOS build and test, then deploy.

## 2026-12-16: custom G-code review fixes (bambu-cli 0.4.0, not deployed)

An independent review of `262112ba5` found no code bugs, and confirmed that
the refactor left the pause commands unchanged: about 40 pause scenarios
gave byte-identical output from the 0.3.0 and 0.4.0 binaries. Fixed, with
details in the plan's review note:

- **The recipe could crash a print.** Every layer's G-code passes through
  `GCodeEditor`, which reads moves as absolute and drops a move with an
  already-set feedrate whose absolute-read length is 0. So the recipe's
  `G1 Z100 F600` vanished whenever the nozzle sat at Z 100 with F600 set,
  and `G1 Z-100` then drove the print into the nozzle.
  - The recipe now sets `G1 F600` on its own line and its moves carry no
    F. It is 11 lines.
  - `add-gcode` refuses a `G0`-`G3` move with an X/Y/Z word and an F word
    after `G91` (exit 1).
  - The docs no longer say the text reaches the printer "as written".
- **The marker check was too narrow.** It now also refuses:
  - `CustomTags`, `; Z_HEIGHT:`, and the object-label and PA-calibration
    markers;
  - `;V<code>` lines, which the processor runs as commands;
  - GCodeEditor's own markers.
  - The commit message of `262112ba5` and the entry above claimed the
    wider check before this fix.
- `reference.md` no longer claims every re-check failure says
  "custom G-code".
- Smaller fixes:
  - a UTF-16 `--gcode-file` is exit 1 ("save it as UTF-8");
  - a folder given as `--gcode-file` is exit 2;
  - the typed-untracking test now fails without the type match;
  - Step 26's G-code search window is wider;
  - the manifest's field-before-value check order is documented.

Verification (Windows, `build_v20902`):
- Build exit 0, no `LNK4088`.
- `cli_tests --order rand --warn NoAssertions`: **633 cases / 6665
  assertions, all green**.
- Binary smoke:
  - the new recipe is added (`line_count` 11);
  - the old `G1 Z100 F600` form, `;VM400 U1` and a PowerShell `Out-File`
    file are exit 1;
  - a folder is exit 2.

## 2026-12-16: bambu-cli 0.4.0 deployed and pushed (Windows), bed-drop test file

Deployed at the owner's request, before the Bambu Studio sign-off
(Step 26) and the printer test.
- Push: local `master` was rebased onto `origin/master` (`306839ce2`,
  the Mac's 0.3.0 record), so the three custom G-code commits went up
  as a fast-forward: no forced push, no archive tag. The rebase changed
  only `CLAUDE.md` and `status.md`, so the build and the 633 / 6665 run
  above still stand. The feature commit is now `262112ba5` (was
  `4f6955166`).
- `bambu-cli-bin` was backed up to `bambu-cli-bin.0.3.0`.
- Then `cmake --install build_v20902 --component bambu-cli`: exit 0, 13
  files, 17.4 MB.
- With only `System32` on `PATH`, `bambu-cli --version` prints
  `bambu-cli 0.4.0`.

Test project for the printer, built only with the installed copy, in
`C:\Users\ildar\Documents\bambu-cli-signoff\bed-drop-a1\`:
- Template: `tests/cli/fixtures/local/temp_project_for_bambu_studio.3mf`
  (Bambu Lab A1, 0.4 nozzle, 0.20mm Standard, first layer 0.2,
  `printable_height` 256).
- `project init`, then a 4-step manifest: rename the plate to "Cube", add
  `000_01_test_cube.stl` (10 mm cube), `plate.center`, and
  `plate.add-gcode` at layer 2 from `bed-drop.gcode` (the guide's recipe).
- Result:
  - `list-pauses` shows one `custom` item at z 0.4, layer 2, `ok`, 11
    lines;
  - the 3MF's `custom_gcode_per_layer.xml` holds it as `type="4"` with the
    text in `extra` and `gcode`.
- On the A1, `G1 Z100` lifts the gantry after layer 1.
- Not yet sliced in Bambu Studio or printed. Mac build and test of
  0.4.0 still to do.

## 2026-12-16: bambu-cli 0.4.0 on macOS

Closes the "Mac build and test of 0.4.0 still to do" above.

- **Pull:** `git pull --ff-only origin master` fast-forwarded the Mac's
  `master` from `306839ce2` to `cd0458342` (4 commits: the custom G-code
  plan, feature `262112ba5`, review fixes `d3b02de75` and the Windows
  deploy record). No local commits, no forced push.
- **Build:** `SDKROOT` pinned to `MacOSX26.5.sdk`, then
  `cmake --build . --target bambu-cli cli_tests` in the existing
  `build/arm64` (CMake 4.3.2, Ninja 1.13.2, Apple clang 21). Exit 0,
  about 2.5 minutes. Ninja re-ran CMake by itself for
  `src/cli/custom_gcode_text.cpp` and the six new test files; no manual
  reconfigure. No new warnings: the usual upstream header warnings, the
  known Imath/zstd `ld` version warnings, and one in the CLI tree that
  the 0.3.0 entry did not record:
  - `-Wdangling-gsl` at `tests/cli/unit/test_plate_pauses.cpp:439`,
    `for (const auto& i : bambu_cli::list_pauses(s, P1)[0].items)`.
  - The line came in with `9f1742b73` (0.3.0), so the 0.3.0 build
    compiled it too.
  - It is a real C++17 dangling temporary: the loop reads `items` of a
    vector destroyed before the loop starts, and the test passes by
    luck. Left for a separate fix.
- **Tests:** `cli_tests.app/Contents/MacOS/cli_tests --order rand --warn
  NoAssertions`: all passed, 633 test cases / 6665 assertions, the same
  as Windows.
- **Deploy:** `~/Documents/bambu-cli-bin` copied (`cp -R`) to
  `~/Documents/bambu-cli-bin.0.3.0`, then
  `cmake --install build/arm64 --config Release --component bambu-cli
  --prefix ~/Documents/bambu-cli-bin`: exit 0, one file (`bambu-cli`,
  ~63.9 MB), the Apple install guard passed and `otool -L` lists only
  `/usr/lib` and `/System/Library`. `bambu-cli --version` prints
  `bambu-cli 0.4.0`.
- **Smoke of the installed binary**, a bash script in a temp folder:
  - Step 26 of `manual-test.md` (CLI part, translated to bash): the
    recipe written with `printf` (UTF-8, no BOM), the Cyrillic text as
    `\u` escapes in the manifest. `"steps_applied":5`, and `list-pauses`
    printed the three lines shown there byte for byte (custom z=2.6
    layer=13 with the Cyrillic text, pause z=4 layer=20, custom z=10
    layer=50 "(+10 more lines)"). Raw UTF-8 Cyrillic in the manifest
    gave the same output.
  - Refusals of `plate add-gcode --plate "Plate 01 test" --layer 40` on
    a cube project, each leaving the file unchanged:
    - a `--gcode-file` with `G91` / `G1 Z100 F600` / `G90`: exit 1,
      "relative move with a feedrate (line 2: G1 Z100 F600)";
    - `--gcode ";VM400 U1"`: exit 1, the slicer-marker message;
    - a folder as `--gcode-file`: exit 2;
    - a UTF-16 `--gcode-file` (`iconv -t UTF-16`, BOM `FE FF`): exit 1,
      "save it as UTF-8".
  - The A1 bed-drop project, as on Windows: `project init` from
    `tests/cli/fixtures/local/temp_project_for_bambu_studio.3mf`, then the
    4-op manifest (rename the plate to "Cube", add
    `000_01_test_cube.stl` as "cube", `plate.center`, `plate.add-gcode`
    at layer 2 from the guide's 11-line `bed-drop.gcode`).
    `"steps_applied":4`; `list-pauses` printed custom z=0.4 layer=2 ok
    (+10 more lines). `Metadata/custom_gcode_per_layer.xml` holds one
    `type="4"` layer with the recipe in both `extra` and `gcode`.
- The Bambu Studio checks of Step 26 (A to D) and the printer test were
  not run on the Mac.

## 2026-12-17: test fix, dangling list in a raft pause test (macOS)

Fixes the `-Wdangling-gsl` warning recorded in the entry above.
`tests/cli/unit/test_plate_pauses.cpp`, test case "add_pauses: a raft
raises the non-grid top", ranged over
`bambu_cli::list_pauses(s, P1)[0].items`. In C++17 the returned vector
is destroyed before the loop starts, so the loop read freed memory.
- The list now lives in a local, and the test requires one plate with 3
  items before checking each item's status.
- **The old loop checked nothing.** The suite went from 6665 to 6675
  assertions: 4 are the new `REQUIRE`s, and the other 6 are the loop's
  `CHECK`s (3 items in each of the 2 sections), which never ran before.
  Windows reported the same 6665, so the loop was empty there too.

Verification (Mac, `build/arm64`): build exit 0, the warning is gone;
`cli_tests --order rand --warn NoAssertions` **633 cases / 6675
assertions, all green**. Windows has not run it yet: expect 633 / 6675
there. Until it has, `CLAUDE.md`'s "Last green" stays at 633 / 6665.
No product change: `bambu-cli` was not rebuilt and the deployed 0.4.0
stands.

## 2026-12-17: raft pause test fix confirmed on Windows

Pulled `c76717068` and `ee2f3dbad` as a fast-forward and rebuilt
`bambu-cli` and `cli_tests` in `build_v20902`: exit 0, no `LNK4088`.
`cli_tests --order rand --warn NoAssertions`: **633 cases / 6675
assertions, all green**, the same as the Mac. `CLAUDE.md`'s "Last green"
is now 633 / 6675 on both machines.
- `bambu-cli.exe` was relinked: the 2026-12-16 rebase had rewritten the
  `src/cli` files, which changed their timestamps but not their content.
  `git diff bc03c9350 HEAD -- src` is empty, so the source is the one the
  deployed 0.4.0 was built from. `bambu-cli-bin` was not reinstalled.

## 2026-12-18: plate pictures, `plate set-thumbnail`, Designer (`bambu-cli 0.5.0`)

Asked for after a user found that projects composed with 0.4.0 show the
template's picture on plate 1. Not committed, pushed or deployed when this
entry was written; `bambu-cli-bin` still holds 0.4.0.

New:
- `plate set-thumbnail` and the manifest op `plate.set-thumbnail`.
- `--designer` in `project info set`; `designer` in `show` (7 fields) and
  `clear`.
- A plate's pictures and their metadata are dropped when the plate looks
  different from what was loaded, decided once, at save.

Fixed, all present in 0.4.0:
- `plate remove` gave each later plate the picture of the one before it.
- Every save stored the carried-over `plate_N.png` upside down: the decoder
  already returned the rows bottom-up and the CLI flipped them again. The
  tests missed it because the fixtures' pictures are fully transparent; the
  new tests draw their own asymmetric ones.
- A damaged `plate_N.png` in the project ended the process inside libpng with
  exit 0 (on Windows) and no output file. A 16-bit one came out garbled.
- Every save renumbered the objects (`identify_id`), so after an object was
  removed the kept `pick_N.png` of other plates named the wrong objects. Saves
  now use `SaveStrategy::UseLoadedId`, as Bambu Studio's command line does.

Not done: drawing the pictures in the CLI (`open-items.md`).

Verification (Windows, `build_v20902`): build exit 0, no `LNK4088`.
`cli_tests --warn NoAssertions`, split over parallel processes: **649 cases /
8099 assertions, all green**.
- Smoke with the installed Bambu Studio 02.09.02.65 (`--export-3mf`) on a
  three-plate project: it drew the missing pictures, kept the one set with
  `set-thumbnail`, and kept the designer, the pause and the custom G-code. CLI
  edits of the result (add a plate, remove the first, replace a part) kept
  the pictures of the untouched plates pixel for pixel, and every
  `pick_N.png` colour matched an object id on its plate. A second
  `--export-3mf` redrew only the changed plate.
- The 0.4.0 files for the flip, the damaged picture and the 16-bit picture
  now come out right; the damaged one becomes the placeholder, exit 0.
- `manual-test.md` Step 27: its commands ran as written. Its two window
  checks are open. The guide's `bambu3mf.py`, with the new `designer`
  argument, built a three-plate project.
- macOS: not built or run yet.

## 2026-12-18: bambu-cli 0.5.0 deployed and pushed (Windows)

Deployed at the owner's request, before the Bambu Studio window checks
(`manual-test.md` Step 27) and the macOS build.
- The feature commit is `f94b55e6b`. `origin/master` had not moved since
  `ee2f3dbad`, so it goes up as a plain fast-forward: no merge, no forced
  push, no archive tag.
- `bambu-cli-bin` was backed up to `bambu-cli-bin.0.4.0`.
- Then `cmake --install build_v20902 --component bambu-cli`: exit 0, 13
  files, 17.4 MB. Only `bambu-cli.exe` changed. It is the build that ran
  the 649 / 8099 suite.
- With only `System32` on `PATH`, the installed copy prints
  `bambu-cli 0.5.0`. On a scratch project drawn by Bambu Studio it removed
  the first plate (the next plate kept its own pictures), set a plate
  picture and the designer, and refused a damaged PNG with exit 4.

Still to do: Step 27's window checks, and the Mac build and test (expect
649 cases).

## 2026-12-18: Designer check passed, two corrections to the 0.5.0 docs

The owner opened test projects built with the installed 0.5.0 in Bambu Studio
on the Mac. The Project tab first came up empty, then showed "Jane & Co" under
the title once the project had a title and a description. So Step 27's Designer
check is signed off. The picture check is still open. No code change.

Two things the docs had wrong or missing:
- **The Project tab needs a title and a description.** Its page
  (`resources/web/model_new/index.js`) switches to "Please add the project
  information" when either is empty, which hides the designer. Confirmed by
  running that page in a browser with neither, one and both.
- **A `set-thumbnail` picture doesn't survive a save in the window.**
  `Plater::export_3mf` redraws all pictures of every plate, and Preview's plate
  list does the same before it is shown. Step 27 had expected the list to show
  the picture. This is read from the 02.09.02.62 source, not yet seen in the
  window. Bambu Studio's command line keeps the picture, as tested before.

`reference.md`, the guide and Step 27 now say so.

## 2026-12-18: 0.5.0 plate pictures signed off in Bambu Studio (Mac)

The owner ran Step 27's picture check on the Mac, with the files built by the
installed 0.5.0 on Windows. It passed, so Step 27 is signed off.
- Cube and cone project: Preview's plate list shows the cube and the cone.
  Plate 2's stored picture is the one set with `set-thumbnail`, so this also
  confirms that Preview draws its own.
- The same project with the cube replaced by a cylinder: plate 1 shows the
  cylinder, not the cube, and the plate slices.
- Saved from the window under a new name, it shows the cylinder in the home
  screen's recent files, which read `Metadata/plate_1.png` from the file. The
  CLI's own file shows plain gray there, as intended: the old cube picture is
  gone.

Still to do: the 0.5.0 build and tests on the Mac (expect 649 cases).

## 2026-12-18: `project info set --designer-id` (`bambu-cli 0.5.1`)

Asked for by a user of 0.5.0, on condition that a preset id causes no trouble.
Not committed, pushed or deployed when this entry was written;
`bambu-cli-bin` still holds 0.5.0.

- `--designer-id <digits>` sets `DesignerUserId`. With `--designer` both are
  kept; `--designer` alone still empties the id. Not digits: exit 1
  (`store_bbs_3mf` writes the id without XML escaping). No designer name in the
  project: exit 7.
- `project info show` prints `designer_id` (8 fields).

What was checked first (source 02.09.02.62, installed Bambu Studio 02.09.02.65):
- **Opening:** the loader reads the id only when the project has a designer
  name. Nothing reads it afterwards except the save.
- **Saving:** `Plater::export_3mf` keeps the stored id when there is a designer
  name, and never compares it with the signed-in account. Without a name it
  writes the signed-in account's id.
- **Uploading:** "Publish to MakerWorld" opens the website;
  `Plater::publish_project` is empty. So any check would be on MakerWorld's
  side.
- **MakerWorld:** no rule, error or staff reply about the id was found. A real
  MakerWorld file carries a 10-digit one
  (https://github.com/ChromeTokyo/MosaicoKeyboard/pull/8). Its FAQ suggests
  adjusting another designer's 3MF and uploading it as a profile, which should
  leave the original designer's id in the file. That is inference, not a test.

Verification (Windows, `build_v20902`): build exit 0, no `LNK4088`; **651 cases
/ 8138 assertions, all green**. A project with a name and an id went through
Bambu Studio's `--export-3mf` and `--slice` with both unchanged.

Not done: a save in the signed-in window, a MakerWorld upload
(`open-items.md`), the macOS build.

## 2026-12-21: `bambu-cli 0.5.1` committed, deployed and pushed

- Commit `7efe3bece`: `project info set --designer-id`, and the Step 27
  sign-off on the Mac. The code is as verified on 2026-12-18 (651 cases /
  8138 assertions); the `build_v20902` binary was newer than every file in
  `src/cli`.
- Deployed: `bambu-cli-bin` holds 0.5.1, and 0.5.0 is kept in
  `C:\Users\ildar\Documents\bambu-cli-bin.0.5.0`. Checked with the installed
  binary: `--version`, a designer with an id, non-digits (exit 1), and
  `--designer` alone emptying the id.
- Pushed to `origin/master`, a fast-forward from `5ab445a20`.

Still to do: the 0.5.1 build and tests on the Mac (expect 651 cases), a
MakerWorld upload with a preset id.

### Per-nozzle values on dual-nozzle printers (no CLI change)

A user of 0.5.0 builds from an A1 template, sets `outer_wall_speed` "70" on an
object, and switches the printer to an X2D in Bambu Studio. The object then
shows the X2D preset's 500 and 50. Checked by slicing X2D projects with the
installed Bambu Studio 02.09.02.65, both nozzles Standard or both High Flow:
- An object's per-nozzle value (`print_options_with_variant`) is taken by its
  position in `print_extruder_variant`. A single "70" reached only Direct
  Drive Standard. With High Flow nozzles the outer wall ran at the preset's
  500, limited to 278 and 153 mm/s by the filament's flow. With
  "70,70,70,70,70,70" it ran at 70 on both.
- Switching the A1 project to the X2D with Bambu Studio's command line kept
  the object's value as the single "70".
- Not tested: a filament on the second (Bowden) nozzle, which Bambu Studio's
  command line would not place there, and the window.

The owner decided against changing `config set` or converting projects between
printers. The guide now says to give one value per nozzle type and to build
each printer's project from its own template.

## 2026-12-21: bambu-cli 0.5.1 on macOS

Closes "the 0.5.1 build and tests on the Mac" above.

- **Pull:** `git pull --ff-only origin master` fast-forwarded the Mac's
  `master` from `ee2f3dbad` to `9e05a64f0` (5 commits: 0.5.0 `f94b55e6b`
  and its Windows deploy record, the 0.5.0 doc corrections `5ab445a20`,
  0.5.1 `7efe3bece` and its Windows deploy record). No local commits,
  nothing forced.
- **Build:** `SDKROOT` pinned to `MacOSX26.5.sdk`, then
  `cmake --build . --target bambu-cli cli_tests` in the existing
  `build/arm64`. Exit 0, about 2.5 minutes. Ninja re-ran CMake by itself
  for `src/cli/plate_pictures.cpp` and the new test files; no manual
  reconfigure. No new warnings: the 10 distinct compiler warnings are the
  upstream header ones of the 0.4.0 build, plus the known Imath/zstd `ld`
  version and duplicate-library warnings. None in `src/cli` or
  `tests/cli`: the `-Wdangling-gsl` at `test_plate_pauses.cpp:439`,
  fixed in `ee2f3dbad`, is gone.
- **Tests:** `cli_tests --order rand --warn NoAssertions` in two
  processes at once, each with its own `TMPDIR`:
  `plate_arrange: too-many-objects -> PlacementFailure + state rollback`
  alone (1 case / 2403 assertions) and every other test (650 / 5735).
  Together **651 cases / 8138 assertions, all green**, the same as
  Windows.
- **Deploy:** `~/Documents/bambu-cli-bin` (0.4.0) copied (`cp -R`) to
  `~/Documents/bambu-cli-bin.0.4.0`, then
  `cmake --install build/arm64 --config Release --component bambu-cli
  --prefix ~/Documents/bambu-cli-bin`: exit 0, one file (`bambu-cli`,
  ~64.0 MB), the Apple install guard passed and `otool -L` lists only
  `/usr/lib` and `/System/Library`. `bambu-cli --version` prints
  `bambu-cli 0.5.1`. The installed binary has the UUID of the build that
  ran the tests.
- **Smoke of the installed binary**, a bash script in a temp folder:
  `project init` from
  `tests/cli/fixtures/local/temp_project_for_bambu_studio.3mf`, then
  `object add` of `tests/cli/fixtures/stls/cube.stl` as "cube" to
  "Plate 01 test" (the first name of `--json plate list`). Both exit 0;
  `plate_1.png` is now the gray 128x128 placeholder with no picture
  entries, so the template's picture is gone.
  - `project info set --designer "Jane & Co" --designer-id 2182617837`:
    `project info show` (text and JSON) prints both values.
    `3D/3dmodel.model` holds `Jane &amp;amp; Co`. That is upstream's own
    format: `store_bbs_3mf` escapes the name twice (`bbs_3mf.cpp` 7700
    and 7751) and the loader unescapes it twice.
  - `--designer-id 12x`: exit 1, "must be digits only", file unchanged.
  - `--designer ""` (exit 0), then `--designer-id 1` alone: exit 7,
    "needs a designer name", file unchanged.
  - `--designer "Jane & Co"` alone, on the project holding the id: the
    name stays and `designer_id` is `(empty)`.
  - `plate set-thumbnail --file tests/cli/fixtures/cover_smoke.png`:
    **exit 4, not the 0 the task expected**, "thumbnail is not a readable
    PNG", project unchanged. That is correct: the fixture is a 67-byte
    1x1 grayscale PNG whose `IDAT` is damaged (bad CRC, the zlib stream
    doesn't inflate, PIL can't read it either). The cover tests only check
    its signature. A readable 1x1 picture would exit 4 too: its side isn't
    a multiple of 128.
  - In its place, a generated asymmetric 512x512 RGBA PNG: exit 0, text
    and JSON as `reference.md` shows. `Metadata/plate_1.png` has the
    same pixels as the file (not flipped); `plate_1_small.png` is 128x128
    and equals a 4x4 box average of it; plate 1's only picture entry is
    `thumbnail_file` = `Metadata/plate_1.png`, and `_rels/.rels` makes it
    the file's picture. After one save more (`plate add P2`), plate 1's
    picture is unchanged and plate 2 has the placeholder and no entries.
- The Bambu Studio window checks and a MakerWorld upload were not run on
  the Mac.

## 2026-12-21: cover picture fixtures replaced

The Mac's 0.5.1 smoke test (above) found `tests/cli/fixtures/cover_smoke.png`
unreadable. Both cover fixtures were damaged:
- `cover_smoke.png` was a 1x1 grayscale PNG of 67 bytes. One byte of its pixel
  data was wrong (`62` where the usual compressed single black pixel has `63`),
  so the data didn't decompress, and the checksum didn't match either.
- `cover_smoke.jpg` (22 bytes) held only the JPEG header and the end marker,
  with no picture between them.
- Nothing noticed: the cover tests check only the first bytes, and `--cover`
  itself checks only the signature (`is_png_or_jpeg`).

Both are now the same real picture, made with Pillow: 128x128 RGB, light gray
(232,232,232) with a green square (0,174,66) at [8,8]-[55,55] and a dark bar
(40,40,40) at rows 104-119. PNG saved with `optimize=True` (291 bytes), JPEG
baseline at quality 90 (703 bytes). At 128x128 the PNG is also a valid
`set-thumbnail` picture.

New test `set_plate_thumbnail: the committed cover_smoke.png is a readable
picture` (roundtrip) loads the PNG with the CLI's own reader and checks that
the saved plate picture has its pixels. It fails on the old file and passes on
the new one (both checked). The JPEG has no such test, because the CLI has no
JPEG reader; Pillow reads it.

No change to the CLI itself, so no new version, and `bambu-cli-bin` is
unchanged.

Verification (Windows, `build_v20902`): build exit 0, no `LNK4088`; **652
cases / 8149 assertions, all green**. The Mac should get the same.

## 2026-12-21: cover picture fixtures confirmed on macOS

Pulled `acba50408` as a fast-forward from `cccab5bb0` and rebuilt
`bambu-cli` and `cli_tests` in `build/arm64` (`SDKROOT` pinned to
`MacOSX26.5.sdk`): exit 0. Only `roundtrip/test_plate_pictures.cpp` was
recompiled and `cli_tests` relinked; `bambu-cli` was not relinked. No
warnings in `src/cli` or `tests/cli`, only the known upstream header ones.
`cli_tests --order rand --warn NoAssertions`, with
`plate_arrange: too-many-objects` in a second process and each process
with its own `TMPDIR`: **652 cases / 8149 assertions, all green**, the
same as Windows. The installed 0.5.1 now takes the new `cover_smoke.png`
with `plate set-thumbnail` (exit 0, `plate_1.png` has its pixels), the
step that exited 4 in the smoke test above. `bambu-cli-bin` was not
reinstalled.

## 2026-12-23: editable texts and the plate lock (`bambu-cli 0.6.0`)

`object add-text` and the manifest op `object.add-text` add the kind of text
Bambu Studio's Text tool makes, mirrored and turned if asked, so that a buyer
can retype it. `plate lock` / `plate unlock` keep it in place. Design:
`docs/superpowers/specs/2026-12-23-add-text-object-design.md`; plan:
`docs/superpowers/plans/2026-12-23-add-text-object.md`. Built on the branch
`feat/object-add-text`; not merged, pushed or deployed.

**The mirror trap.** Bambu Studio splits an object's matrix with an SVD
(`Geometry::Transformation`, Eigen's `computeRotationScaling`). An exact mirror
has three equal singular values, so rounding decides which axis counts as
mirrored. With matrices as the 3MF stores them, opening or retyping a mirrored
text went wrong at 1810 of 3601 angles, and turning it or undo at 1772. The
user confirmed it in Bambu Studio 2.9.2.65: an exact mirror at 40° changed size
and orientation as soon as the text was opened. Scaling the mirrored axis by
1.00001 fixes it at every angle; the user retyped, saved, reopened, dragged and
turned such a file without a fault.

**Same letters as the program.** For the file the user retyped and saved
(`tests/cli/fixtures/text/mirrored_45.3mf`, "Jo & Al", Segoe Script 11) all
1316 points are the same, distance 0.000000 mm.

**Other facts found on the way:**
- Bambu Studio gives no warning when a text's font is missing (tried by the
  user), and by its source replaces it at the first edit.
- By the source, editing needs 2.9.1.70 or later: 2.8.4 drops the mirror when
  the text is turned, and up to 2.8.3 a retyped line is centred on its middle
  letter.
- The Text tool may reset bold when it opens a text, depending on the font it
  used last. Hence the note `--bold` prints.
- GDI replaces a missing font silently ("No Such Font" gave Arial), so the CLI
  compares the face it gets with the one asked for.

**Behaviour changes for existing projects:** `plate arrange`, `plate center`,
`plate auto-orient` and `object auto-orient` now refuse a locked plate (exit
7); they used to ignore the lock. `split-to-parts` and `merge-parts` refuse a
text. `plate list` JSON has a new `locked` array.

**Review.** A fresh review of the branch recomputed 162 layouts from the font
files (at most 0.000004 mm off) and led to these fixes, each with a test that
failed first: a cut-off `.ttc` crashed the CLI, because libslic3r reads every
font of a collection (now exit 4); two tests could not notice the mirror
scale being lost; `project apply` now passes on the notes of its steps; a font
not installed here gives a note; `--name ""` falls back to `Text`; a font
without a capital H is refused for `--cap-height`. It also found an abort at
exit that 0.5.1 has too (`open-items.md`, "Known gaps").

**Verification (Windows, `build_v20902`):** no `LNK4088`; **711 cases / 9004
assertions, all green** (59 new cases). A staged install (13 files) made an
envelope with an oval and a two-line name (`--fit 60x30`, mirrored, 45°, own
wall and brim settings, plate locked), and Bambu Studio 2.9.2.65 sliced it from
the command line: exit 0, no warnings, the letters in all four layers.

**Still open:** see `open-items.md`, "`object add-text` (0.6.0)".

## 2026-12-24: no more abort at exit, no more temp folders (branch `fix/exit-abort`)

Since the `v02.09.02.62` port, `bambu-cli` ended about once in 1000 runs with
`0xC0000409` after it had saved the file and printed its success line.

**Cause,** from crash dumps read against a link map: `~Model` hands the deletion
of its temp folder to libslic3r's backup thread, and a command exits right after
that. The manager's destructor, on Windows, gives up if the thread holds its
mutex, because it expects `ExitProcess` to have ended the thread already. That
holds for `BambuStudio.dll`, but in an `.exe` static destructors run first. The
mutex was then destroyed under the running thread, which threw
`boost::thread_resource_error`. The branch came with upstream's `355d71eee`
(2026-11-06); before it the destructor waited. The earlier guess, TBB, was wrong.

**Fix:** `~ProjectState` removes the folder itself, so the thread gets no work.
No upstream change. This also ends a leak nobody had noticed: the thread never
removed the folder, so every command left one or two under
`%TEMP%\bamboo_model` (88,979 folders, 9.4 GB on the Windows machine, most of
them from the stress tests of 2026-12-23).

**Verification (Windows):** stress runs, eight at a time: before the fix 11
aborts in 5,620 successful runs and 11,240 folders left; after it **0 aborts in
12,030 successful and 3,915 failing runs**, and no folder left by a successful
one. Five new cases that fail every time without the fix; **716 cases / 9018
assertions, all green**.

Not in the installed 0.5.1. The version stays `0.6.0`, which was not released.

### Deployed to `bambu-cli-bin` (Windows, 2026-12-24)

At the user's request, from the branch `fix/exit-abort` (which contains
`feat/object-add-text`), before the two branches are merged and before
`add-text` is signed off. The reason is the abort at exit in 0.5.1.

- 0.5.1 copied to `C:\Users\ildar\Documents\bambu-cli-bin.0.5.1`, then the
  component install: 13 files, `bambu-cli 0.6.0`, the same binary that passed
  the stress runs.
- The post-build smoke passed. One 10-step manifest (two plates, three parts,
  settings, arrange, center, drop-to-bed) run with both versions gave the same
  project, apart from ids and dates that differ on every run and the order of
  some entries, which also differs between runs of 0.5.1.
- None of the 426 `abox` project files checked has a locked plate, so the new
  refusal doesn't affect them.

### `add-text` options checked against the Text panel (Windows, 2026-12-24)

At the user's request: every setting above "Advanced settings" in Bambu
Studio 2.9.2's Text panel (text, font, size, bold, italic, text gap, line gap,
alignment) has an option in the installed 0.6.0. Each one, run alone on a
two-line text, changed only its own stored setting (`--bold` and `--italic`
also set the boldness and skew their buttons set), and the size of the letters
followed. All together, the command and the manifest op store the same settings
and the same letters. No code change.

The user reported manual test step 28 as OK. Save and reopen are not confirmed:
the test files on disk are unchanged. The comparison with files made in the
panel is still open (`open-items.md`).

### `object add-text` signed off (Windows, 2026-12-24)

By the user in Bambu Studio 2.9.2.65, with the installed 0.6.0:

- **Same letters as the panel.** Three texts made in the Text panel and saved:
  one line, two lines, and two lines left aligned with text gap 0.5, line gap
  1, bold and italic. Settings equal, every point of the letters at distance
  0.0 mm from ours. They are now `one_line.3mf`, `two_lines.3mf` and
  `styled.3mf` in `tests/cli/fixtures/text/` (`DesignerUserId` blanked).
- **Save and reopen.** `two-lines.3mf` and `name.3mf` (size 10.83, shown as 11),
  retyped and saved: same position, turn, mirror and size, and the new letters
  equal ours. `two-lines.3mf` was opened again and looked right.
- Suite with the new samples: **716 cases / 9087 assertions, all green**. No
  code change, so the installed binary stays.

Not compared with the program: right alignment. `--valign top` / `bottom` can't
be, the panel has no such buttons.

### Merged and pushed (2026-12-24)

At the user's request. `feat/object-add-text` and `fix/exit-abort` were replayed
on top of the Mac's `b2a16be3f`, which had not been pulled here; `src/` and
`tests/` are the same as in the tested version. `master` went forward without a
merge commit and was pushed to `origin` as a normal, not forced, push. The Mac
has not built 0.6.0 yet.

## 2026-12-24: bambu-cli 0.6.0 on macOS

Closes "The Mac has not built 0.6.0 yet" above. No code change was needed.

- **Pull:** `git pull --ff-only origin master` fast-forwarded the Mac's
  `master` from `b2a16be3f` to `06a697fec` (13 commits). No local commits,
  nothing forced.
- **Build:** `SDKROOT` pinned to `MacOSX26.5.sdk`, then
  `cmake --build . --target bambu-cli cli_tests` in the existing
  `build/arm64`: exit 0, about 3 minutes, deps untouched. No warnings in
  `src/cli` or `tests/cli`; the 10 distinct compiler warnings are the known
  upstream header ones, plus the known Imath/zstd `ld` warnings.
- **Tests:** `cli_tests --order rand --warn NoAssertions` in two processes at
  once, each with its own `TMPDIR`: `plate_arrange: too-many-objects` alone
  (1 case / 2403 assertions) and every other test (711 / 6577). Together **712
  cases / 8980 assertions, all green**. Windows has 716 / 9087. The `_WIN32`
  guards account for all of it, worked out before the run:

  | Guarded test | Cases | Assertions |
  |---|---|---|
  | Letters against Bambu Studio's (needs Segoe Script; one `SUCCEED` here) | 0 | -92 |
  | `load_installed_font` (3) and "says whether the face is installed" | -4 | -11 |
  | "a temp folder in use is left alone" (an open file blocks deletion) | -1 | -5 |
  | The note about a font that isn't installed | 0 | -1 |
  | "points to --font-file off Windows" (not on Windows) | +1 | +2 |

  So the comparison with letters made by Bambu Studio itself has not run on
  macOS.
- **Deploy:** `~/Documents/bambu-cli-bin` (0.5.1) copied to
  `~/Documents/bambu-cli-bin.0.5.1`, then the component install: exit 0, one
  file (~64.1 MB). `bambu-cli --version` prints `bambu-cli 0.6.0`, `otool -L`
  lists only `/usr/lib` and `/System/Library`, and the UUID is that of the
  build that ran the tests.
- **Smoke of the installed binary:** both sequences of `build.md` exit 0.
  `object add-text` ('John &\nMary', HarmonyOS Sans SC from
  `resources/fonts`, `--fit 40x20 --thickness 0.8 --rotate 45 --mirror --align
  left --char-gap 0.5 --line-gap 1 --italic`) gives **the same numbers as
  Windows to the last printed digit**: size 8.68, cap_height 6.3538, width
  29.8854, height 19.99, anchor [128, 128], bbox [101.3296, 107.5002, 0.0] to
  [133.6939, 131.4978, 0.8]. `font_installed` is `null`, as it should be here.
  - `object list` shows `text="John &\nMary" font="HarmonyOS Sans SC"
    size=8.68`.
  - `plate lock` exits 0; `plate arrange` on that plate then exits 7 and
    leaves the file as it was.
  - `--font "Arial"` exits 4 and points to `--font-file`.
  - Successful commands leave no folder of their own under
    `$TMPDIR/bamboo_model`, only the empty day folder. Failed ones still leave
    one each (`open-items.md`, "Known gaps").
- **macOS's own fonts:** `add-text --font-file --dry-run` with the text "John"
  on all 370 `.ttf`, `.ttc` and `.otf` files of `/System/Library/Fonts` and its
  `Supplemental` folder. No crash; every refusal is exit 4 with a message.
  - **102 work**, among them Arial, Arial Black, Arial Narrow, Avenir,
    Baskerville, Bodoni 72, Chalkduster, Charter, Comic Sans MS, Courier New,
    Didot, Georgia, Hiragino Sans GB, Impact, Noteworthy, Palatino, PT Sans, PT
    Serif, Rockwell, Snell Roundhand, STHeiti, Tahoma, Times New Roman,
    Trebuchet MS and Verdana. Eight of the 102 (New York, SF Compact, SF NS
    Mono and others) have a face name starting with a dot, macOS's mark for
    hidden system fonts, so they are a poor choice for a text others will edit.
  - **60 are refused as "not usable".** 54 have a family name for the Macintosh
    platform only: Helvetica, Helvetica Neue, Times, Courier, Menlo, Monaco,
    Geneva, Lucida Grande, Optima, Marker Felt, Apple SD Gothic Neo, American
    Typewriter, Apple Chancery, Big Caslon, Bradley Hand, Chalkboard, Cochin,
    Copperplate, Futura, Gill Sans, Herculanum, Hoefler Text, Papyrus,
    Phosphate, Savoye LET, Skia, Zapfino and others. Webdings and the three
    Wingdings have only a symbol character map, which `stb_truetype` doesn't
    take; `SFIndia.ttc` has CFF2 outlines; `NISC18030.ttf` lacks `head`, `hhea`
    and `hmtx`.
  - 51 are refused as a bold or italic style. Four of these are collections
    whose first font is bold (Avenir Next, Avenir Next Condensed, Kohinoor
    Gujarati, PT Mono), so their regular style can't be reached.
  - 157 have no Latin letters ("can't draw the character ..."), mostly Noto
    fonts for other scripts; they pass the font checks.
- Nothing was opened in Bambu Studio on the Mac.

## 2026-12-24: fonts with Macintosh names only (branch `feat/mac-font-names`)

`--font-file` refused 54 of macOS's own font files as "not usable" (entry
above), because `read_face_names` read Windows-platform names only. At the
user's request it now falls back to the Macintosh name. Not merged, pushed or
deployed; the version still says 0.6.0.

- **Which name:** platform 1, Roman, English, IDs 1 and 2, and only if the font
  has no Windows family name. For 53 of the 54 that is exactly the family name
  CoreText gives, which is what Bambu Studio lists on macOS. The other one,
  Hoefler Text Ornaments, has no Latin letters.
- A name that isn't plain ASCII or lies outside the file doesn't count. None of
  the 54 has such a name. Bold and italic are refused as before.
- **Tests:** six new cases (one of them macOS only, with Helvetica, Menlo and
  Monaco). Four failed before the change. The other two protect what already
  worked; each fails when the code is broken on purpose (Macintosh name
  preferred, non-ASCII accepted, no bounds check).
- **Verification (macOS):** no warnings in `src/cli` or `tests/cli`; **718
  cases / 9020 assertions, all green** (712 / 8980 plus 6 / 40). Windows should
  get 721 / 9123.
- **All 370 system fonts again,** text "John": 139 work (102 before), 6 are "not
  usable" (60), 52 are bold or italic (51), 173 lack the letters (157). Of the
  54, 37 work now, 16 have no Latin letters (Apple Braille, Symbol, Zapf
  Dingbats, Hebrew and Tibetan fonts, and others) and Bradley Hand is bold. For
  all 37 the stored name is the one macOS lists, and macOS finds the same file
  by it. The results of all other fonts are unchanged.

### Merged as `bambu-cli 0.6.1` and pushed (2026-12-24)

At the user's request. The version is now 0.6.1, so that it can't be taken for
the 0.6.0 installed on both machines. Full suite on the 0.6.1 build (macOS):
**718 cases / 9020 assertions, all green**; `add-text` with
`/System/Library/Fonts/Helvetica.ttc` stores the font as "Helvetica". `master`
went forward without a merge commit and was pushed to `origin` as a normal, not
forced, push.

Still to do: build and test 0.6.1 on Windows (expect 721 / 9123), and install it
on both machines, which still have 0.6.0.

### `bambu-cli 0.6.1` installed on macOS (2026-12-24)

At the user's request. Full suite again on the rebuilt binary: **718 / 9020,
all green**. `~/Documents/bambu-cli-bin` (0.6.0) copied to
`~/Documents/bambu-cli-bin.0.6.0`, then the component install: exit 0, prints
`bambu-cli 0.6.1`, same UUID as the tested build, only system libraries. Smoke:
the 0.6.0 `add-text` command gives the same data as before, `add-text` with
`Helvetica.ttc` works, `plate lock` exits 0 and `plate arrange` then 7, and
successful commands leave no folder. Windows still has 0.6.0.

### `bambu-cli 0.6.1` built and installed on Windows (2026-12-24)

At the user's request. `master` fast-forwarded from `06a697fec` to `7e9361a13`.
Build in `build_v20902`: exit 0, no `LNK4088`. Full suite: **721 cases / 9123
assertions, all green**, as the Mac entry predicted.

- `add-text --dry-run` with 0.6.0 and 0.6.1 on all 151 font files in
  `C:\Windows\Fonts` (`--font-file`) and 10 names (`--font`): the same output and
  exit code every time.
- `bambu-cli-bin` (0.6.0) copied to
  `C:\Users\ildar\Documents\bambu-cli-bin.0.6.0`, then the component install: 13
  files, prints `bambu-cli 0.6.1`, the same binary as the tested one. Smoke of
  the installed copy: `object add`, `add-text` by name and by file, `object
  list`, `plate lock`; `plate arrange` then exits 7.

### Layer height taper, `bambu-cli 0.7.0` (2026-12-24)

At the user's request, on branch `feat/layer-height-taper`: the upper part of an
object printed with layers that get slightly thinner one after another. Not
merged, pushed or installed. Design and plan:
`docs/superpowers/specs/2026-12-24-layer-height-taper-design.md`,
`docs/superpowers/plans/2026-12-24-layer-height-taper.md`.

- **New:** `object add --taper-from` (with `--taper-to`, `--taper-step`,
  `--taper-min`), `object set-taper`, `object remove-taper`; the manifest's
  `taper` in `object.add` and the ops `object.set-taper` and
  `object.remove-taper`, re-checked after the last step; layer heights in
  `object list`.
- **Notes:** any command that makes an object's variable layer heights stop
  fitting says so (`note:` / `data.notes`), because Bambu Studio drops them
  silently.
- **Fixed:** `plate drop-to-bed` and both `auto-orient` commands counted
  modifiers and support blockers, so a part with one below it was lifted off the
  bed. They also left the object's cached bounding box as it was.
- **Tests (Windows):** no `LNK4088`; **749 cases / 16097 assertions, all
  green** (721 / 9123 before).
- **Review** by a fresh agent: nothing critical, 9 findings, all reproduced. Five
  are fixed, each with a test that failed first: the bed error's advice didn't
  work after a refused `object add`; `project apply` reported old numbers when
  `precise_z_height` came after the slope; the note for
  `multi_nozzle_diameter_mode` claimed too much; a slope starting at the top got
  advice that didn't help; one note named the wrong reason. Left as they are:
  a raft added after a slope isn't refused (Bambu Studio keeps the slope on it;
  sliced), the `taper:` line reads oddly for a slope of one or two layers, notes
  repeat for each copy, two small code points.
- **Sliced with Bambu Studio 02.09.02.65,** no window, no warnings:

  | File | Reported | In the G-code |
  |---|---|---|
  | 30 mm box, `--taper-from 20` | 172 layers, top 30 | the same, 0.2 up to 20 mm, last 0.08 |
  | the same, `--taper-to 24 --taper-step 0.002` | 162, top 30.054 | the same, last 0.154 |
  | the same with `precise_z_height` | 162, top 30 | the same, last 0.143 |
  | cone tilted 30 degrees | 179, top 30.98 | 173, top 30.48: the tip is too small to print |
  | the box beside a 12 mm box without a slope | 172 | the same |

- **Not done:** the checks in Bambu Studio's window (`manual-test.md` Step 29),
  a real print, a build on macOS.

### `bambu-cli 0.7.0` merged, pushed and installed on Windows (2026-12-24)

At the user's request. `master` fast-forwarded from `47f99041d` to `6a56a7773`
(branch `feat/layer-height-taper`) and pushed to `origin` as a normal, not
forced, push. Rebuilt on `master`: exit 0, no `LNK4088`; **749 cases / 16097
assertions, all green**.

- `bambu-cli-bin` (0.6.1) copied to
  `C:\Users\ildar\Documents\bambu-cli-bin.0.6.1`, then the component install: 13
  files, prints `bambu-cli 0.7.0`, the same binary as the tested one. The first
  try failed with "Permission denied", because the old program had been started
  a moment before; nothing had changed, and the second try worked.
- Smoke of the installed copy: `object add --taper-from`, `add-text`, `object
  list`, `set-taper`, the note after a first layer change, `remove-taper`, `plate
  lock`; `plate arrange` then exits 7.
- Still open: `manual-test.md` Step 29 checks A to C in Bambu Studio's window, a
  real print, and the build and install on macOS, which has 0.6.1.

### `bambu-cli 0.7.0` built and installed on macOS (2026-12-24)

At the user's request. `master` fast-forwarded from `7e9361a13` to `fc9d670a7`
(10 commits), no local changes. No code change was needed.

- **Build:** `SDKROOT` pinned to `MacOSX26.5.sdk`, the existing `build/arm64`:
  exit 0, about 3 minutes, deps untouched. No warnings in `src/cli` or
  `tests/cli`, only the known upstream and `ld` ones.
- **Tests:** in three processes at once, each with its own `TMPDIR`: **746 cases
  / 15994 assertions, all green**, in 43 seconds. Windows has 3 cases and 103
  assertions more, the same gap as for 0.6.1; no test for one system only was
  added since.
- **Install:** `~/Documents/bambu-cli-bin` (0.6.1) copied to
  `~/Documents/bambu-cli-bin.0.6.1`, then the component install: exit 0, prints
  `bambu-cli 0.7.0`, same UUID as the tested build, only system libraries.
- **Slope, with the installed copy:** a 30 mm box with `--taper-from 20` gives 172
  layers, top 30, last 0.08 mm; the profile in the saved file has 344 pairs and
  ends at z 30. With `--taper-to 24 --taper-step 0.002` 162 layers, last 0.154;
  the tilted cone of `manual-test.md` Step 29 179 layers up to z 30.9808. All as
  on Windows.
- **Smoke:** `object list`, `remove-taper`, the note after a first layer change,
  `add-text` (same numbers as before, and with `Helvetica.ttc`), `plate lock`
  and both sequences of `build.md` exit 0; `plate arrange` on the locked plate
  exits 7 and leaves the file as it was. Successful commands leave no folder.
- **Not done on the Mac:** nothing was opened or sliced in Bambu Studio.
