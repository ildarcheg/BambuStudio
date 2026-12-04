# bambu-cli — session context

## What this project is
A standalone GUI-free CLI (`bambu-cli.exe`) that composes BBS `.3mf`
projects by driving libslic3r's load/store directly. Lives under
`src/cli/` + `tests/cli/`. Parallel to the sibling `orca-cli` initiative
in the OrcaSlicer fork formerly checked out at
`C:\Users\ildarcheg\Documents\GitHub\OrcaSlicer` (read-only reference;
feature-parity is the explicit goal). **That checkout no longer exists
on this machine** — re-clone it before relying on any sibling
comparison below.

## Architecture in one paragraph
`bambu_cli_core` static lib holds all logic; both the `bambu-cli` exe and
the `cli_tests` Catch2 binary link it (no drift). All mutations go
through libslic3r's own `load_bbs_3mf` / `store_bbs_3mf` / `Model` /
`DynamicPrintConfig` / `PlateData` / `print_config_def` — no upstream
monkey-patching, no `#ifdef`s, only an `add_subdirectory(cli)` hook in
`src/CMakeLists.txt:28` and `tests/CMakeLists.txt:39`. Save path is a
`.bak`-swap atomic pattern (ported from OrcaSlicer M11) in
`src/cli/io.cpp:284-310` with a three-check post-write invariant guard
(rels target resolution / per-plate thumbnails / vector-config
roundtrip). Link surface is deliberately narrowed via
`src/cli/stubs_for_libslic3r.cpp` no-opping `Slic3r::Http`,
`BBL_Encrypt`, and `LogSink` (see "divergences" below). Layout ops
(`plate center` / `drop-to-bed` / `arrange` / `auto-orient` and
`object auto-orient`, M11) reuse libslic3r's own
`arrangement::arrange` + `update_arrange_params` +
`update_selected_items_inflation` + `get_shrink_bedpts`
(`src/libslic3r/Arrange.hpp`) and `orientation::orient`
(`src/libslic3r/Orient.hpp`); no new `libslic3r_gui` link surface.
The `project apply` batch-manifest verb (M12) dispatches a JSON
manifest of mutations against the same `project_ops` functions in a
single load/save cycle via a `HandlerRegistry` of
`HandlerEntry{ fn, overrides }` (one entry per op). Schema-shape
errors throw `ManifestFieldError` (a `std::invalid_argument`
subclass) which `exception_dispatch::dispatch` short-circuits to
exit 1 *before* the per-op override lookup. (Since 2026-07-15,
split-to-parts / merge-parts mesh-state errors throw a typed
`InvalidStateError` → exit 7 via the built-in ladder and those verbs'
`invalid_argument → 7` override maps are gone; merge's bad
`--filament` is exit 1 like every other verb. auto-orient's
`runtime_error → 7` override is the only one left.)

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
- **stdout is output only:** a Boost.Log sink sends libslic3r's log to
  stderr, fatal-only unless `--verbose`. Without a sink, Boost.Log's
  fallback prints to stdout and breaks `--json`.

## Sibling-fork divergences — LEGITIMATE, do not try to "fix"
- **Profile storage:** Bambu reads `model.profile_info` directly via
  `store_bbs_3mf` (no metadata-item mirror). Orca mirrors into
  `metadata_items["ProfileTile"]` (upstream typo). See
  `docs/cli/notes/2026-05-21-bbs-profile-storage.md` for the format-level
  reason.
- **Aux folder names:** Bambu's canonical layout is `Model Pictures` /
  `Profile Pictures` / `Bill of Materials` / `Assembly Guide` / `Others`
  (TitleCase + spaces, per `src/slic3r/GUI/Auxiliary.hpp:75` and
  `src/slic3r/GUI/Project.cpp:214-226`, verified against
  `tests/cli/fixtures/test_reference.3mf`). The CLI emits exactly these
  names. (Prior versions of this note incorrectly stated
  `Pictures` / `Bom` / `AssemblyGuide` — that was a CLI bug, since
  fixed; see `docs/cli/notes/2026-05-26-aux-folder-canonical-layout.md`.)
  Orca uses lowercase-hyphenated; we explicitly do not match Orca here.
- **CLI link surface:** `bambu_cli_core` requires
  `stubs_for_libslic3r.cpp` because Bambu's `libslic3r` itself references
  `LogSink` (verified 2026-05-22: removing stubs → `LNK1120`, 8
  unresolved externals from `libslic3r.lib(LogSink.obj)`) and pulls
  `Http` via `libslic3r_gui`. Orca's `libslic3r` has no `LogSink`
  reference, so Orca needs no stubs. Do NOT propose removing them here.

## Misattribution to watch for
`.bak`-swap atomic save originated in OrcaSlicer M11 — Bambu ported it
FROM Orca. The comment in `src/cli/io.cpp:284-310` is correct.

## Branch state (as of 2026-12-03)
- `master` **is** the `v02.09.02.62` port, promoted and **pushed
  2026-12-03** from `port-cli-v2.09.02`; both labels point at the same
  commit, locally and on `origin`.
  `git log v02.09.02.62..master` is authoritative for the commit list.
  Do NOT hardcode a HEAD SHA here, it drifts.
- 2.09 went GA on `v02.09.01.70` (2026-11-03) and `v02.09.02.62`
  (2026-11-24). The port used the same playbook: the ten
  `v02.08.02.61..master` commits cherry-picked verbatim onto the tag,
  zero `src/cli` / `tests/cli` changes, 471 / 4406 green, deps rebuilt
  (new required dep OpenMeshCraft). `bcli_smoke.3mf` opened and SLICED
  in Bambu Studio 02.09.02.62. Full record: the 2026-12-03 entry in
  `docs/cli/status.md`.
- The push was a forced update (`a49bfacce...6c0f53b0e`), not a
  fast-forward. Each port starts from the upstream tag rather than from
  the old `master`, so the two are separate histories. The old tip is
  kept by rollback tag `archive/v2.08.02-cli`, pushed first. See "Push
  record" below.
- The bullets below about the 2.08 port are history. They explain why
  the carried delta looks the way it does, and stay true for 2.09
  except where noted.
- The previous `master` was the `v02.08.02.61` port, promoted and
  pushed 2026-08-24 from `port-cli-v2.08.02` (that branch has since
  been deleted; its tip is tag `archive/v2.08.02-cli`).
- **Why the retarget:** the 2.08 line went GA (`v02.08.02.60`
  2026-08-14, `v02.08.02.61` 2026-08-21, both prerelease=false). The
  2026-07-14 retarget away from 2.08 happened *only* because
  `v02.08.00.50` / `v02.08.01.55` were prerelease. Policy is unchanged:
  `master` tracks the latest GA release, not the latest tag.
- **Zero changes were needed to `src/cli` or `tests/cli` source**, same
  as the 2.07 port. `load_bbs_3mf` / `store_bbs_3mf` / `StoreParams`
  signatures are unchanged and `Arrange.hpp` / `Orient.hpp` are
  byte-identical between `v02.07.01.62` and `v02.08.02.61`. `PlateData`
  gained fields (mixed filaments, AMS load/unload times,
  `pause_printing`) but only additively.
- **The carried non-CLI delta shrank.** Upstream has absorbed most of
  it: the `Freetype::Freetype` fix, and all six macOS/Clang-21 hunks
  (`check_cxx_compiler_flag` probe, `ASSIMP_BUILD_ZLIB`, the wxWidgets
  policy floor, `MediaPlayCtrl.h` / `wxMediaCtrl2.h`) now ship upstream,
  in several cases as strictly better versions. Do NOT re-apply them.
  What remains: 2 hooks, 10 `cmake_minimum_required` bumps to 3.5 (only
  where upstream is still *below* 3.5 — `src/admesh`, `src/boost` and
  `FindOpenVDB.cmake` are at 3.13 and must NOT be downgraded), the
  `deps/CMakeLists.txt` policy line, `.gitignore`, and the ffmpeg fix
  below.
- **Rollback / archive tags** (all pushed). These are the only record
  of the old ports:
  - `archive/v2.08.02-cli` (`a49bfacce`) is the `master` before the 2.09
    promotion, and the tip of the deleted `port-cli-v2.08.02`.
  - `archive/v2.07.01-cli` (`570ffbe03`) is the `master` before the 2.08
    promotion. It also contains the deleted `port-cli-v2.07.01` tip
    (`486a702ad`, an ancestor).
  - `archive/v2.08.00-beta-cli` (`2e8ac75e6`) is the deleted
    `port-cli-v2.08`: the port onto the `v02.08.00.50` beta, stale and
    never promoted.
  - `archive/v2.7-cli` (`6cb539d2f`) preserves the entire pre-port
    2.7-era lineage.
- **Old port branches were deleted 2026-12-03** (user-approved):
  `port-cli-v2.08.02`, `port-cli-v2.08` and `port-cli-v2.07.01`, each
  tag-covered first. The only port branches now are `master` and
  `port-cli-v2.09.02`. The fork's other remote branches (`v1.x`,
  `release/…`, `copilot/…`, `cross-project-convergence`, …) were left
  alone and are not part of this project's port hygiene.
- Last `cli_tests` run: **479 cases / 4488 assertions, all green** on
  Windows (2 runs, 2026-12-04) and on macOS (2026-12-04), after the
  three CLI fixes (`status.md`, 2026-12-04 entry): the 471 / 4406
  baseline plus 8 new cases. Before
  that: 471 / 4406 on the `v02.09.02.62`-ported tree (2 runs, 2026-12-03), identical to the
  `v02.08.02.61` tree (2 runs, one `--order rand`). The
  **447 / 4271** figure quoted in older notes is *stale*, not a
  regression — it was recorded at `486a702ad`, before the twelve
  quality commits; the `TEST_CASE` count in `tests/cli` went 448 → 472
  over that range. E2E smoke: `project init --template
  tests/cli/fixtures/test_reference.3mf`, then `inspect` → plates:1
  objects:1 filaments:4; re-init from the CLI's own output → identical
  counts; all exit 0.

## Build environment (Windows was REINSTALLED — 2026-08-24)
Every `C:\Users\ildarcheg\Documents\GitHub\...` path in older notes is
**gone**; that profile does not exist on this machine. Current setup:
- Deps: `C:\Users\ildar\Documents\BambuStudio_dep_v20802`, built fresh
  at the 2.08 revision (973 MB, Boost 1.84). Configure from
  `deps/build` with `-G "Visual Studio 17 2022" -A x64
  -DDESTDIR=<deps> -DCMAKE_BUILD_TYPE=Release -DDEP_DEBUG=OFF`.
- Build dir: `build_v20802`, configured with
  `-DCMAKE_PREFIX_PATH=<deps>/usr/local -DSLIC3R_BUILD_TESTS=ON
  -DPKG_CONFIG_EXECUTABLE=C:/Strawberry/perl/bin/pkg-config.bat`. That
  last `-D` is mandatory: Strawberry ships BOTH `pkg-config` and
  `pkg-config.bat`, and CMake picks the extensionless Perl script
  otherwise.
- Toolchain: VS 2022 Community 17.14.39, MSVC 14.44.35207
  (`MSVC_VERSION` 1944 → `DEP_VS_VER 17` / `msvc-14.3`), Windows SDK
  10.0.26100.0, Strawberry Perl 5.42.
- **Use the VS-bundled CMake 3.31.6**
  (`<VS>\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin`), NOT
  `Kitware.CMake` — winget only offers 4.4.2, and CMake 4.x hard-errors
  on `cmake_minimum_required` below 3.5, which ten sub-projects still
  declare at this tag.
- **2.09 port uses its own pair:** deps
  `C:\Users\ildar\Documents\BambuStudio_dep_v20902` (946 MB, Boost 1.84,
  adds OpenMeshCraft) built from `deps/build_v20902`, and build dir
  `build_v20902` (same flags as above). **This is the current pair**
  (2.09 was promoted 2026-12-03). Keep the `v20802` pair: it is the
  consumer's rollback build. Removing it is the user's call.
- **Launch builds from the Windows PATH, not Git Bash.** In Git Bash
  `perl` is Git's `/usr/bin/perl`, which breaks OpenSSL's
  `perl Configure` in the deps build. Run a `.bat` (via PowerShell with
  the machine+user PATH) that calls `VsDevCmd.bat -arch=x64
  -host_arch=x64` first, as `build_win.bat` does.
- **Since 2.09, `cli_tests` links with `/FORCE:UNRESOLVED`**, inherited
  from upstream's `test_common` target: a symbol missing from
  `stubs_for_libslic3r.cpp` would link with `LNK4088` instead of
  failing. Grep the `cli_tests` link output for `LNK4088`;
  `bambu-cli.exe` does not link `test_common` and stays the strict check.
- Build only `cli_tests` / `bambu-cli` with `--parallel 2` (higher
  parallelism OOMs MSVC's PCH). Never build the `BambuStudio` GUI
  target (known LNK2038, out of scope).
- `cli_tests.exe` has no `POST_BUILD` DLL-copy step — run it with
  `build_v20902\src\cli\Release` and `<deps>\usr\local\bin\occt`
  prepended to `PATH` (`build_v20802` with its own deps for the 2.08 tree).
- **ffmpeg pkg-config fix (`deps/FFMPEG/fix_pc_prefix.cmake`):** on
  MSVC the ffmpeg dep is a prebuilt archive copied verbatim, and its
  `*.pc` files carry a relative `prefix=./dist`.
  `pkg_check_modules(LIBAV ...)` (`src/slic3r/CMakeLists.txt:807`) feeds
  that into `libslic3r_gui`, and CMake rejects a relative entry in
  `INTERFACE_INCLUDE_DIRECTORIES` as soon as another directory consumes
  the target — which only `-DSLIC3R_BUILD_TESTS=ON` causes
  (`tests/slic3rutils`). Upstream CI builds with tests off and never
  sees it. NOT a port regression: the same recipe and consumer exist at
  `v02.07.01.62`.

## Push record
- **2026-12-03 (executed, user-approved).** Published in the same order:
  1. `git push origin archive/v2.08.02-cli`: the rollback tag went
     FIRST, because it keeps `a49bfacce` reachable on the remote.
  2. `git push --force-with-lease=master:a49bfacce origin master`
     (`a49bfacce...6c0f53b0e`, forced update). The lease was pinned to
     the explicit old SHA.
  3. `git push -u origin port-cli-v2.09.02`.

  Verified with `git ls-remote`. `origin/master` is now the
  `v02.09.02.62` port. The GCM credential was still cached, so no real
  terminal was needed; if a push fails with `User cancelled dialog`, run
  that one push from a real terminal. Later commits on the port move
  both branches by fast-forward: no force is needed until the next
  retarget.
- **2026-08-24 (superseded).** Published in the required
  order: (1) `git push origin archive/v2.07.01-cli` — the rollback tag
  FIRST, because it is the only thing keeping `570ffbe03` (the commit
  the force-push overwrites) reachable on the remote; (2)
  `git push --force-with-lease origin master`
  (`570ffbe03...1f3e42224`, forced update — the port begins at the
  upstream tag, so it is not a fast-forward); (3)
  `git push origin port-cli-v2.08.02`. Verified with `git ls-remote`.
  Its tip is preserved as tag `archive/v2.08.02-cli`.
  - Auth note: the Windows reinstall wiped the stored GitHub
    credentials. Git Credential Manager cannot show its dialog from a
    non-interactive shell (`fatal: User cancelled dialog`), so the
    first push of a session must be run from a real terminal; the rest
    reuse the cached credential.
- **2026-07-14 (superseded).** Same order, publishing the
  `v02.07.01.62` port. Its tip is preserved as tag
  `archive/v2.07.01-cli`.
- **2026-12-03 cleanup (executed, user-approved).** The new tag
  `archive/v2.08.00-beta-cli` was pushed first. Then the three old port
  branches were deleted in one push, each with a `--force-with-lease`
  pinned to its expected tip:
  - `port-cli-v2.07.01` (`486a702ad`)
  - `port-cli-v2.08` (`2e8ac75e6`)
  - `port-cli-v2.08.02` (`a49bfacce`)

  Verified with `git ls-remote`. The local `port-cli-v2.08.02` was
  deleted too. Every deleted tip is reachable from an `archive/*` tag.

## File layout
- `src/cli/` — entry (`main.cpp`), `io.{hpp,cpp}`,
  `project_ops.{hpp,cpp}`, `project_tab_ops.{hpp,cpp}`,
  `invariant_guard.{hpp,cpp}`,
  `json_output.{hpp,cpp}`, `exception_dispatch.{hpp,cpp}` (M12 — shared
  exception → exit-code dispatch with `ManifestFieldError` short-
  circuit), `apply_helpers.{hpp,cpp}` (M12 — `require_only` +
  `parse_filament` + `parse_transform` + `ConfigBatchError`),
  `exit_codes.hpp`, `exceptions.hpp` (includes `ManifestFieldError`),
  `stubs_for_libslic3r.cpp`, `nanosvg_impl.cpp`, `commands/` (one TU per
  top-level verb; `commands/project_apply.cpp` +
  `commands/project_apply_internal.hpp` host the M12
  `HandlerRegistry`), `extern/CLI11/CLI11.hpp` vendored.
- `tests/cli/` — `unit/`, `e2e/`, `roundtrip/` (populated by Round 1 —
  7 ported test files, `.gitkeep` removed); fixtures in
  `tests/cli/fixtures/local/` + `tests/cli/fixtures/stls/`.
- `docs/cli/` — `status.md`, `manual-test.md`, `notes/`.
- `docs/superpowers/specs/` and `plans/` — design docs + the
  4,835-line mega-plan (`2026-05-19-bambu-cli.md`). The two stray
  plan files mentioned in the audit (`2026-05-20-cli-audit-followups.md`,
  `2026-05-21-cli-sibling-parity.md`) are NOT currently in the tree;
  their work landed via the Phase A–F and convergence commits.

## Open items (carryover, not regressions)
- `docs/cli/status.md` manual GUI smoke gates still `[ ]` for M1–M10
  and Phases B/C/D — none of those 3MFs have been signed off in
  Bambu Studio. Signed-off milestones: M11 (2026-05-30) and M12
  (2026-06-01) from the pre-port 2.7-era lineage, and **the
  `v02.08.02.61` port itself (2026-08-24)** — `bcli_smoke.3mf` opened
  and SLICED successfully in Bambu Studio 02.08.02.61, the same version
  the CLI is built against. The successful slice is the load-bearing
  part: it drives config resolution and geometry through the full BS
  pipeline, not just the 3MF parser. The `v02.07.01.62` GA port never
  got one and now never will, having been superseded. That sign-off
  covers the Step 15 final-state check only, not the per-step
  intermediate visuals
  (see the status.md entry for exactly what is and is not covered).
  **The `v02.09.02.62` port was signed off the same way (2026-12-03)**
  — opened and SLICED in Bambu Studio 02.09.02.62. Its artifacts in
  `C:\Users\ildar\Documents\bambu-cli-signoff\v02.09.02.62\` also
  include per-step snapshots (`step02_*` … `step07_*.3mf`), so the
  intermediate visuals are now checkable, though not yet reviewed.
- 2.08 mixed (virtual) filaments — `PlateData::mixed_filaments_info`
  and `ams_list` — are neither read nor written by the CLI. They
  survive a load/store round-trip untouched. Teaching the CLI about
  them is a FEATURE, not port scope.
- `bambu-cli --verbose` (since 2026-12-04) shows libslic3r's log on
  stderr at info level. There is still no per-stage progress output of
  the CLI's own (the Phase F.1 deferral in `status.md`).
- ~~No `install(TARGETS bambu-cli)`~~ — resolved 2026-08-24. The CLI now
  has install rules in the **`bambu-cli` component**
  (`src/cli/CMakeLists.txt`):
  `cmake --install <build> --config Release --component bambu-cli --prefix <dir>`
  stages 12 files / 16.3 MB — the exe plus the eight OCCT and three MSVC
  runtime DLLs it actually loads, resolved by
  `file(GET_RUNTIME_DEPENDENCIES)` at install time (not hardcoded).
  On 2.09 it is **13 files / 17.1 MB** (17.2 MB from 0.2.0, which only
  grew the exe): `libgmp-10.dll` became a direct
  import, and the walk picked it up with no rule change.
  Two traps worth remembering: a **bare `cmake --install` fails** — it
  runs every rule in the project, including the GUI's
  `install(DIRECTORY resources ...)` whose DESTINATION is baked at
  configure time and ignores `--prefix`; and `cmake_policy(SET CMP0087
  NEW)` is required or the `$<TARGET_FILE:...>` genex inside
  `install(CODE)` arrives unexpanded. Do NOT ship the raw build output
  (`build_v20802\src\cli\Release`) — its `POST_BUILD` step mirrors the
  whole deps `bin/` dir, ~259 MB of which only 16.3 MB is reachable.
- **macOS (2026-12-04):** the same tree builds and passes 479 / 4488
  on Apple Silicon, and the Mac's `~/Documents/bambu-cli-bin` holds the
  0.2.0 build. The same `cmake --install ... --component bambu-cli`
  command stages a single self-contained `<prefix>/bambu-cli` there,
  since every dependency is static. Two Apple-only pieces in
  `src/cli/CMakeLists.txt` keep it that way, and neither should be
  removed:
  - `-dead_strip_dylibs` drops build-machine dylibs that supply no
    symbols: Homebrew Imath via `FindOpenVDB.cmake`, and conda zstd via
    the deps bundle's `boost_iostreams` config.
  - An install-time guard fails the install if the staged binary loads
    anything outside `/usr/lib` or `/System`.

  Mac builds need `SDKROOT` pinned to `MacOSX26.5.sdk`, because the SDK
  in Command Line Tools 27 breaks TBB. Details are in the macOS entry
  at the end of `docs/cli/status.md`.
- **Downstream consumer:** another local app expects the CLI at
  `C:\Users\ildar\Documents\bambu-cli-bin\bambu-cli.exe`. That directory
  is a plain `--prefix` target of the command above and was (re)created
  on 2026-08-24 — it did not survive the Windows reinstall. Re-run the
  install after any rebuild that the consumer should pick up; there is
  no automatic sync. **Since 2026-12-04 it holds `bambu-cli 0.2.0`**,
  the `v02.09.02.62` build from `build_v20902` with the 2026-12-04
  fixes. The 0.1.0 it held before is kept in
  `C:\Users\ildar\Documents\bambu-cli-bin.0.1.0` for rollback: copy it
  back over `bambu-cli-bin`. To roll the consumer back to the 2.08
  build, re-run the install from `build_v20802`.
- ~~Thumbnail passthrough compaction caveat~~ — resolved 2026-07-15:
  `rewrite_thumbnails` was eliminated entirely; thumbnails now travel as
  decoded RGBA through `store_bbs_3mf`'s own thumbnail path (see
  `docs/superpowers/specs/2026-07-15-thumbnail-passthrough-refactor.md`).
  Content-identical (byte-identical for CLI-produced sources).

## Detailed references
- `docs/cli/notes/2026-05-22-bambu-cli-audit.md` — full Round-0 audit
  (every file, every feature, every integration point with file:line).
- `docs/cli/notes/2026-05-22-cross-project-convergence-log.md` — what
  each Round-1 and Round-2 convergence item did and why (including the
  stubs-removal investigation outcome).
- `docs/cli/notes/2026-05-21-bbs-profile-storage.md` — why Bambu's
  profile storage differs from Orca's.
- `docs/cli/status.md` — milestone-by-milestone status (M0..M12 +
  Phases A..G + convergence).
- `docs/cli/manual-test.md` — 383-line manual GUI smoke recipe.
- `docs/superpowers/specs/2026-05-31-project-apply-batch-design.md` —
  M12 spec (1001 lines).
- `docs/superpowers/plans/2026-05-31-project-apply-batch.md` —
  M12 27-task TDD plan (2699 lines).
- `docs/superpowers/specs/2026-07-14-port-cli-v208-design.md` +
  `docs/superpowers/plans/2026-07-14-port-cli-v208.md` — the port
  spec/plan, originally written for the `v02.08.00.50` beta and
  re-executed unchanged (same playbook) against `v02.07.01.62` after
  the GA retarget; see `docs/cli/status.md` for the
  `v02.07.01.62` port entry.
