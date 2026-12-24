# bambu-cli

<!-- Maintainers: this file loads into every session on both machines.
Keep it under ~150 lines: rules that are easy to break, how to build,
test and install, and pointers. Dated history goes in
docs/cli/status.md; procedures and reference go in the other
docs/cli/*.md files listed at the end. HTML comments like this one are
stripped before Claude sees the file. -->

A standalone, GUI-free CLI (`bambu-cli`) that composes Bambu Studio
`.3mf` projects by driving libslic3r's own load/store. This repo is a
fork of Bambu Studio: the project owns only `src/cli/`, `tests/cli/`,
`docs/cli/` and its design docs in `docs/superpowers/`. Everything else
is upstream code.

It parallels the sibling `orca-cli` in an OrcaSlicer fork (read-only
reference; feature parity is the explicit goal). The old checkout at
`C:\Users\ildarcheg\Documents\GitHub\OrcaSlicer` is gone, and the Mac has
none either: re-clone it before relying on any sibling comparison.

Two machines share this repo through git: Windows (`C:\Users\ildar`)
does the main builds; a Mac (arm64) is the second machine. Only
checked-in files reach both. Upstream's `.gitignore` ignores `.claude`,
so anything under `.claude/` (rules, skills, settings) stays on the
machine that wrote it.

## Rules

- **Leave upstream alone.** All mutations go through libslic3r's own
  `load_bbs_3mf` / `store_bbs_3mf` / `Model` / `DynamicPrintConfig` /
  `PlateData` / `print_config_def`: no upstream monkey-patching, no
  `#ifdef`s. The only non-CLI changes are the carried delta listed in
  `docs/cli/porting.md`.
- Build only the `bambu-cli` and `cli_tests` targets, never the
  `BambuStudio` GUI target.
- `master` tracks the latest GA upstream release. Ports, promotions and
  pushes follow `docs/cli/porting.md`: the rollback `archive/*` tag is
  pushed FIRST, and the forced `master` push uses a lease pinned to the
  explicit old SHA.
- Don't hardcode a HEAD SHA in this file; it drifts.
  `git log v02.09.02.62..master` is the authoritative commit list.
- Record each milestone, port, verification, deployment or push as a
  new dated entry at the end of `docs/cli/status.md`.

## CLI conventions that are easy to break (since 2026-12-04, `bambu-cli 0.2.0`)

- **STL placement:** `add_object_to_plate` calls
  `center_around_origin(false)` on each loaded STL, as the GUI does on
  import. `--translate` is the position of the part's bbox centre, and
  rotation and scale pivot about it. Do not remove it: every committed
  fixture STL is origin-centred, so only the generated off-centre boxes in
  `tests/cli/unit/test_object_placement.cpp` notice.
- **UTF-8 everywhere:** `main()` rebuilds argv as UTF-8
  (`boost::nowide::args`) and calls `boost::nowide::nowide_filesystem()`.
  Every path in `src/cli` is UTF-8, so never open a file with
  `std::ifstream`, `mz_zip_reader_init_file` or a narrow `_sopen_s`. Use
  `boost::nowide::ifstream` / `Slic3r::open_zip_reader` / wide calls.
  `spawn_cli` passes UTF-16 args on Windows for the same reason.
- **Plate pictures (0.5.0):** `save_project` keeps a plate's pictures only
  while the plate looks as it did at load (`src/cli/plate_pictures.hpp`).
  The gray placeholder must not get a `thumbnail_file` entry, or Bambu Studio
  never redraws it. Keep `SaveStrategy::UseLoadedId`: `pick_N.png` encodes
  the object ids.
- **Text objects (0.6.0):** never centre or mirror a text's mesh; turn and
  mirror go in the instance, mirrored axis scaled by `TEXT_MIRROR_SCALE`
  (`src/cli/text_layout.hpp`). With an exact mirror Bambu Studio resizes or
  un-mirrors the text at the buyer's first edit. The layout code is a copy of
  GUI code: `docs/cli/porting.md`, "Copied from the GUI".
- **Layer heights (0.7.0):** the last pair of an object's
  `layer_height_profile` must sit at `bounding_box().max.z()`, or the slicer
  silently drops the list. That box is cached and too tall for tilted objects:
  call `invalidate_bounding_box()` after moving or turning an instance, and use
  `get_max_z()` / `get_min_z()` for what the user sees
  (`src/cli/layer_taper.hpp`).
- **stdout is output only:** a Boost.Log sink sends libslic3r's log to
  stderr, fatal-only unless `--verbose`. Without a sink, Boost.Log's
  fallback prints to stdout and breaks `--json`.
- **macOS link/install:** `-dead_strip_dylibs` and the install guard
  (Apple-only, `src/cli/CMakeLists.txt`) keep the Mac binary
  self-contained. Do not remove either.

## Sibling-fork divergences: legitimate, do not try to "fix"

- **Profile storage:** Bambu reads `model.profile_info` directly via
  `store_bbs_3mf` (no metadata-item mirror). Orca mirrors into
  `metadata_items["ProfileTile"]` (upstream typo). See
  `docs/cli/notes/2026-05-21-bbs-profile-storage.md` for the
  format-level reason.
- **Aux folder names:** Bambu's canonical layout is `Model Pictures` /
  `Profile Pictures` / `Bill of Materials` / `Assembly Guide` / `Others`
  (TitleCase + spaces, per `s_default_folders` in
  `src/slic3r/GUI/Auxiliary.hpp` and the `files["..."]` keys in
  `src/slic3r/GUI/Project.cpp`, verified against
  `tests/cli/fixtures/test_reference.3mf`). The CLI emits exactly these
  names. Orca uses lowercase-hyphenated; we explicitly do not match Orca
  here. (`Pictures` / `Bom` / `AssemblyGuide` was a CLI bug, since
  fixed: `docs/cli/notes/2026-05-26-aux-folder-canonical-layout.md`.)
- **CLI link surface:** `bambu_cli_core` requires
  `src/cli/stubs_for_libslic3r.cpp`. Bambu's `libslic3r` contains
  `LogSink.cpp`, which calls `Slic3r::Http` and `BBL_Encrypt` (real
  definitions live in `libslic3r_gui`); the stubs no-op those. Verified
  2026-05-22: removing the stubs → `LNK1120`, 8 unresolved externals
  from `libslic3r.lib(LogSink.obj)`. Orca's `libslic3r` has no `LogSink`,
  so Orca needs no stubs. Do NOT propose removing them here.
- **Misattribution to watch for:** the `.bak`-swap atomic save
  originated in OrcaSlicer M11, and Bambu ported it FROM Orca. The
  comment on `bak_swap` in `src/cli/io.cpp` is correct.

## Build and test

Full reference, including configure flags, toolchain versions and the
macOS recipe: `docs/cli/build.md`. Read it before configuring or
rebuilding deps.

Windows (main build machine):
- Current pair: build dir `build_v20902`, deps
  `C:\Users\ildar\Documents\BambuStudio_dep_v20902`. Keep the
  `build_v20802` pair: it is the consumer's rollback build.
- Launch builds from the Windows PATH, not Git Bash: a `.bat` that
  calls `VsDevCmd.bat -arch=x64 -host_arch=x64` first, as
  `build_win.bat` does. Use the VS-bundled CMake 3.31.6, not CMake 4.x.
- `cmake --build build_v20902 --target bambu-cli cli_tests --config
  Release --parallel 2`. Higher parallelism OOMs MSVC's PCH.
- `cli_tests` links with `/FORCE:UNRESOLVED`: grep its link output for
  `LNK4088`. `bambu-cli.exe` stays the strict link check.
- Run `cli_tests.exe` with `build_v20902\src\cli\Release` and
  `<deps>\usr\local\bin\occt` prepended to `PATH`.

macOS: pin `SDKROOT` to `MacOSX26.5.sdk` and configure with
`-DCMAKE_POLICY_VERSION_MINIMUM=3.5`; the recipe is in
`docs/cli/build.md`.

Last green (0.7.0, 2026-12-24): 749 cases / 16097 assertions on Windows. The Mac
last ran 0.6.1: 718 / 9020, when Windows had 721 / 9123; the difference is the
tests for one system only.
Nearly all of the run time is one test, `plate_arrange: too-many-objects`;
the rest can run beside it in parallel processes, each with its own `TEMP`.

## Install and deploy

The install rules are in the `bambu-cli` component:

`cmake --install <build> --config Release --component bambu-cli --prefix <dir>`

A bare `cmake --install` fails (it runs the GUI's rules too). Never ship
or point anything at the raw build output.

- **Downstream consumer:** another local app expects the CLI at
  `C:\Users\ildar\Documents\bambu-cli-bin\bambu-cli.exe`. That directory
  is a plain `--prefix` target of the command above and was (re)created
  on 2026-08-24 — it did not survive the Windows reinstall. Re-run the
  install after any rebuild that the consumer should pick up; there is
  no automatic sync. **Since 2026-12-24 it holds `bambu-cli 0.7.0`**
  (layer height taper, editable texts, plate lock), the `v02.09.02.62` build
  from `build_v20902`; `add-text` was signed off the same day, the taper is
  not yet (`docs/cli/open-items.md`).
  Earlier versions are kept for rollback: 0.6.1 in
  `C:\Users\ildar\Documents\bambu-cli-bin.0.6.1`, 0.6.0 in
  `C:\Users\ildar\Documents\bambu-cli-bin.0.6.0`, 0.5.1 in
  `C:\Users\ildar\Documents\bambu-cli-bin.0.5.1`, 0.5.0 in
  `C:\Users\ildar\Documents\bambu-cli-bin.0.5.0`, 0.4.0 in
  `C:\Users\ildar\Documents\bambu-cli-bin.0.4.0`, 0.3.0 in
  `C:\Users\ildar\Documents\bambu-cli-bin.0.3.0`, 0.2.0 in
  `C:\Users\ildar\Documents\bambu-cli-bin.0.2.0`, 0.1.0 in
  `C:\Users\ildar\Documents\bambu-cli-bin.0.1.0`; copy one back over
  `bambu-cli-bin`. To roll the consumer back to the 2.08 build, re-run
  the install from `build_v20802`.

## Where things are

| File | Holds |
|---|---|
| `docs/cli/build.md` | Build, test, install, deploy and post-build smoke, Windows and macOS |
| `docs/cli/porting.md` | Branch policy, port playbook, carried non-CLI delta, push sequence, archive tags |
| `docs/cli/open-items.md` | Open items, GUI sign-off state, known gaps, usage notes not yet in the guide |
| `docs/cli/architecture.md` | Architecture, file layout, design-doc pointers |
| `docs/cli/status.md` | Dated history: milestones M0–M12, Phases A–G, every port, verification and push |
| `docs/cli/3mf-from-stl-guide.md` | Agent guide: building 3MFs from STLs with the CLI |
| `docs/cli/reference.md` | Command reference: every command, option, output shape, exit code and manifest op |
| `docs/cli/manual-test.md` | Manual Bambu Studio smoke recipe (the sign-off procedure) |
| `docs/cli/notes/` | Dated design notes and audits |
