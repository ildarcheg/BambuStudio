# bambu-cli — build, test, install, deploy

The current procedure on both machines. The dated record of how each
step came about is in `status.md` (entries named below). When a
procedure changes, update this file and add a dated `status.md` entry.

Build only the `bambu-cli` and `cli_tests` targets. Never build the
`BambuStudio` GUI target (known LNK2038 on Windows, out of scope).
CTest registers the suite as `cli:all` (`cli_tests --order rand --warn
NoAssertions`).

Last green run: **479 cases / 4488 assertions**, on Windows (2 runs) and
on macOS, 2026-12-04, `bambu-cli 0.2.0`. Earlier counts are in
`status.md`. The **447 / 4271** figure in older entries is stale, not a
regression: it was taken at `486a702ad`, before twelve quality commits
raised the `TEST_CASE` count from 448 to 472.

## Windows (main build machine)

Windows was reinstalled on 2026-08-24. Every `C:\Users\ildarcheg\...`
path in older notes is gone; the profile is now `C:\Users\ildar`.

### Deps / build-dir pairs

| Tree | Deps (`<deps>`) | Deps built from | Build dir |
|---|---|---|---|
| **2.09, current** (`master` since 2026-12-03) | `C:\Users\ildar\Documents\BambuStudio_dep_v20902` (946 MB, Boost 1.84, adds OpenMeshCraft) | `deps/build_v20902` | `build_v20902` |
| 2.08, rollback | `C:\Users\ildar\Documents\BambuStudio_dep_v20802` (973 MB, Boost 1.84) | `deps/build` | `build_v20802` |

Keep the `v20802` pair: it is the downstream consumer's rollback build.
Removing it is the user's call.

### Toolchain

- VS 2022 Community 17.14.39, MSVC 14.44.35207 (`MSVC_VERSION` 1944 →
  `DEP_VS_VER 17` / `msvc-14.3`), Windows SDK 10.0.26100.0, Strawberry
  Perl 5.42.
- **CMake: the VS-bundled 3.31.6**
  (`<VS>\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin`), NOT
  `Kitware.CMake`: winget only offers 4.4.2, and CMake 4.x hard-errors on
  `cmake_minimum_required` below 3.5. Upstream declares that in ten
  sub-projects (the carried delta bumps them, see `porting.md`), and on
  `master` `src/clipper` (2.8.12) and `tests/cpp17` (3.1) are still below
  3.5 (checked 2026-12-04). The Mac gets past this with
  `-DCMAKE_POLICY_VERSION_MINIMUM=3.5` instead.
- **Launch builds from the Windows PATH, not Git Bash.** In Git Bash
  `perl` is Git's `/usr/bin/perl`, which breaks OpenSSL's
  `perl Configure` in the deps build. Run a `.bat` (via PowerShell with
  the machine+user PATH) that calls `VsDevCmd.bat -arch=x64
  -host_arch=x64` first, as `build_win.bat` does.

### Configure and build

- Deps, from `deps/build_v20902`: `-G "Visual Studio 17 2022" -A x64
  -DDESTDIR=<deps> -DCMAKE_BUILD_TYPE=Release -DDEP_DEBUG=OFF`. A deps
  rebuild is needed whenever a port changes a dep recipe (2.09 added
  OpenMeshCraft; `src/CMakeLists.txt` hard-errors without it unless
  `SLIC3R_ALLOW_MCUT_BOOLEAN=ON`).
- Slicer, build dir `build_v20902`:
  `-DCMAKE_PREFIX_PATH=<deps>/usr/local -DSLIC3R_BUILD_TESTS=ON
  -DPKG_CONFIG_EXECUTABLE=C:/Strawberry/perl/bin/pkg-config.bat`.
  The last `-D` is mandatory: Strawberry ships both `pkg-config` and
  `pkg-config.bat`, and CMake picks the extensionless Perl script
  otherwise.
- Build: `cmake --build build_v20902 --target bambu-cli cli_tests
  --config Release --parallel 2`. Higher parallelism OOMs MSVC's PCH.

### Link check

Since 2.09, `cli_tests` links with `/FORCE:UNRESOLVED`, inherited from
upstream's `test_common` target. A symbol missing from
`stubs_for_libslic3r.cpp` would then link with `LNK4088` instead of
failing. Grep the `cli_tests` link output for `LNK4088`.
`bambu-cli.exe` does not link `test_common` and stays the strict check.

### Run the tests

`cli_tests.exe` has no `POST_BUILD` DLL-copy step. Run it with
`build_v20902\src\cli\Release` and `<deps>\usr\local\bin\occt` prepended
to `PATH` (`build_v20802` with its own deps for the 2.08 tree).

### ffmpeg pkg-config fix (`deps/FFMPEG/fix_pc_prefix.cmake`)

On MSVC the ffmpeg dep is a prebuilt archive copied verbatim, and its
`*.pc` files carry a relative `prefix=./dist`.
`pkg_check_modules(LIBAV ...)` in `src/slic3r/CMakeLists.txt` feeds that
into `libslic3r_gui`, and CMake rejects a relative entry in
`INTERFACE_INCLUDE_DIRECTORIES` as soon as another directory consumes
the target, which only `-DSLIC3R_BUILD_TESTS=ON` causes
(`tests/slic3rutils`). Upstream CI builds with tests off and never sees
it. NOT a port regression: the same recipe and consumer exist at
`v02.07.01.62`.

## macOS (second machine)

Moved here from the Mac's auto memory on 2026-12-04 so that it is
versioned. Facts about one particular Mac (what is deployed where, local
rollback copies) stay in that Mac's auto memory. Recorded in `status.md`,
"2026-12-03 — macOS arm64 build of the v02.09.02.62 port".

Toolchain as of 2026-12-03: Apple Silicon, CMake 4.3.2, Ninja, Apple
clang 21 (Command Line Tools 27.0, Xcode.app 27.x).

Mac verifications so far: May 2026 (2.7-era base); 2026-07-15
(`v02.07.01.62` base, when the then-needed Clang-21 / CMake-4 hand fixes
had to be re-applied by hand, reusing the existing `deps/build/arm64`);
2026-12-03 and 2026-12-04 (`status.md`). On 2026-07-15 and 2026-12-03
the local `master` was first reset to the force-pushed `origin/master`.

### SDK trap: pin `SDKROOT` to `MacOSX26.5.sdk`

Command Line Tools 27 point `MacOSX.sdk` at 27.0. Its libc++ emits
`#warning "The selected platform is no longer supported"` for deployment
targets below 11.0, and TBB builds with `-Werror`, so the deps build
fails. `deps/CMakeLists.txt:178` FORCEs the deps target to 10.15, so
`BuildMac.sh -t 11.0` is silently ignored for deps.

Export `SDKROOT=/Library/Developer/CommandLineTools/SDKs/MacOSX26.5.sdk`
for the deps build AND for the slicer configure and build. CMake and the
`/usr/bin/c++` shim both honor it, and the cache then records
`CMAKE_OSX_SYSROOT`. If 26.5 ever disappears: patch the FORCE out and use
target 11.0.

### Recipe (2.09 base)

```bash
export SDKROOT=/Library/Developer/CommandLineTools/SDKs/MacOSX26.5.sdk
./BuildMac.sh -d -x            # deps -> deps/build/arm64 (rebuild was mandatory for 2.09: OpenMeshCraft)
DEPS=$PWD/deps/build/arm64/BambuStudio_deps
mkdir -p build/arm64 && cd build/arm64
cmake ../.. -G Ninja -DBBL_RELEASE_TO_PUBLIC=1 -DBBL_INTERNAL_TESTING=0 \
  -DCMAKE_PREFIX_PATH="$DEPS/usr/local" -DCMAKE_INSTALL_PREFIX="$PWD/BambuStudio" \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_MACOSX_RPATH=ON -DCMAKE_INSTALL_RPATH="$DEPS/usr/local" \
  -DCMAKE_MACOSX_BUNDLE=ON -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=10.15 \
  -DSLIC3R_BUILD_TESTS=ON -DCMAKE_POLICY_VERSION_MINIMUM=3.5
cmake --build . --target bambu-cli cli_tests
ctest -R cli:all --output-on-failure      # or run cli_tests directly
```

- `-DCMAKE_POLICY_VERSION_MINIMUM=3.5` is needed because CMake 4 rejects
  `src/clipper` (2.8.12) and `tests/cpp17` (3.1).
- Binary: `build/arm64/src/cli/bambu-cli`, a plain executable since
  `65dfe49d4` (2026-12-03; before that it was
  `bambu-cli.app/Contents/MacOS/bambu-cli`).
- Tests: `build/arm64/tests/cli/cli_tests.app/Contents/MacOS/cli_tests`.
- The May/July 2026 Clang-21 / CMake-4 hand fixes (Assimp zlib,
  wxWidgets precomp, MEDIASTATE enums, the enum-constexpr flag probe,
  `Freetype::Freetype`, the deps cmake floor) are obsolete: each is now
  upstream-native or in the carried delta. Do not re-apply them.
  `set_temporary_dir` in `src/cli/main.cpp` /
  `tests/cli/cli_tests_main.cpp` is in the CLI tree and survives ports.

## Install and deploy

The install rules are in the **`bambu-cli` component**
(`src/cli/CMakeLists.txt`):

```
cmake --install <build> --config Release --component bambu-cli --prefix <dir>
```

- **Windows** stages 13 files, about 17.2 MB for 0.2.0: `bambu-cli.exe`,
  eight OCCT DLLs, three MSVC runtime DLLs and `libgmp-10.dll` (a direct
  import since 2.09; it was 12 files / 16.3 MB on 2.08). The set is
  resolved by `file(GET_RUNTIME_DEPENDENCIES)` at install time, not
  hardcoded. `InstallRequiredSystemLibraries` is deliberately unused.
- **macOS** stages one self-contained file, `<prefix>/bambu-cli`
  (about 64 MB), because every dependency is static. Two Apple-only
  pieces in `src/cli/CMakeLists.txt` keep it that way; do not remove
  either:
  - `-dead_strip_dylibs` drops build-machine dylibs that supply no
    symbols: Homebrew Imath via `FindOpenVDB.cmake`, and conda zstd via
    the deps bundle's `boost_iostreams` config.
  - An install-time guard fails the install if the staged binary loads
    anything outside `/usr/lib` or `/System/Library`. If it fires, find
    the new stray package with `nm -m -u <binary>`, which shows the
    dylib each import comes from.

  `cli_tests` still lists Imath on its link line (an ld version
  warning). It is never installed, so this is harmless.

Traps:
- A **bare `cmake --install` fails**. It runs every rule in the project,
  including the GUI's `install(DIRECTORY resources ...)`, whose
  DESTINATION is baked at configure time and ignores `--prefix`.
- `cmake_policy(SET CMP0087 NEW)` is required, or the
  `$<TARGET_FILE:...>` genex inside `install(CODE)` arrives unexpanded.
- Do NOT ship or point anything at the raw build output. On Windows its
  `POST_BUILD` step mirrors the whole deps `bin/` dir (~259 MB, of which
  only ~16 MB is reachable). On macOS it lives in the gitignored build
  tree, so a reconfigure or `rm -rf build` breaks whatever points at it.

Deployed copies, re-installed by hand after a rebuild (there is no
automatic sync):
- Windows: `C:\Users\ildar\Documents\bambu-cli-bin\`, used by the
  downstream consumer. See "Downstream consumer" in the root
  `CLAUDE.md`.
- macOS: `~/Documents/bambu-cli-bin/bambu-cli`, the Mac mirror of the
  Windows path. That Mac's auto memory tracks what is deployed there.

## Post-build smoke

Both sequences must exit 0 everywhere.

- Template round trip (used for every port):
  `project init --template tests/cli/fixtures/test_reference.3mf`, then
  `inspect` → plates:1 objects:1 filaments:4. Re-init from the CLI's own
  output → identical counts. `--json inspect` is well-formed and
  `plate list` works.
- Fresh project (used for every macOS verification):

  ```bash
  CLI=build/arm64/src/cli/bambu-cli
  TMPL=tests/cli/fixtures/local/temp_project_for_bambu_studio.3mf
  STL=tests/cli/fixtures/local/stls/000_01_test_cube.stl

  $CLI project init --template $TMPL /tmp/test.3mf
  $CLI plate add --name "Test Plate" --output /tmp/test.3mf /tmp/test.3mf
  $CLI object add --plate "Test Plate" --stl $STL --name "test-cube" --output /tmp/test.3mf /tmp/test.3mf
  $CLI config set --key layer_height --value 0.3 --output /tmp/test.3mf /tmp/test.3mf
  $CLI config set --key wall_loops --value 5 --output /tmp/test.3mf /tmp/test.3mf
  $CLI config set --key process_notes --value "hello" --output /tmp/test.3mf /tmp/test.3mf
  ```

- The Bambu Studio check (open AND slice) follows `manual-test.md`. On
  macOS, open a file with `open -a BambuStudio <file>.3mf`.
