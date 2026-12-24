# bambu-cli — branches, ports and pushes

Policy and procedure for moving the CLI onto a new upstream release and
publishing it. Each port's own record (API audit, test counts, sign-off,
commits) is its dated entry in `status.md`.

## Policy

- `master` tracks the **latest GA** upstream release (GitHub
  `prerelease=false`), not the latest tag. The 2026-07-14 retarget away
  from 2.08 happened only because `v02.08.00.50` / `v02.08.01.55` were
  prerelease. 2.08 later went GA (`v02.08.02.60` 2026-08-14,
  `v02.08.02.61` 2026-08-21), and so did 2.09 (`v02.09.01.70`
  2026-11-03, `v02.09.02.62` 2026-11-24).
- Each port starts from the upstream tag, not from the old `master`, so
  the two are separate histories. Promoting a port is therefore a forced
  update of `master`. The old tip must be kept reachable by an
  `archive/*` tag that is pushed first.
- `git log <base-tag>..master` is the authoritative commit list (today:
  `git log v02.09.02.62..master`). Do not hardcode a HEAD SHA in
  `CLAUDE.md` or here; it drifts.

## Current state (2026-12-04; check with `git ls-remote origin`)

- `master` is the `v02.09.02.62` port, promoted and pushed 2026-12-03
  from `port-cli-v2.09.02`. Both branches point at the same commit on
  `origin`. Later commits move both by fast-forward, so no force is
  needed until the next retarget.
- The only port branches are `master` and `port-cli-v2.09.02`. The old
  ones were deleted 2026-12-03 (user-approved), each tag-covered first.
  The fork's other remote branches (`v1.x`, `release/…`, `copilot/…`,
  `cross-project-convergence`, …) are not part of this project's port
  hygiene; leave them alone.

## Archive tags

All pushed to `origin` (checked with `git ls-remote` 2026-12-04). They
are the only record of the old ports. A clone may lack some locally:
`git fetch origin tag <name>`.

| Tag | Commit | What it preserves |
|---|---|---|
| `archive/v2.08.02-cli` | `a49bfacce` (annotated tag object `3a3727056`) | `master` before the 2.09 promotion; tip of the deleted `port-cli-v2.08.02` |
| `archive/v2.07.01-cli` | `570ffbe03` | `master` before the 2.08 promotion; contains the deleted `port-cli-v2.07.01` tip `486a702ad` (an ancestor) |
| `archive/v2.08.00-beta-cli` | `2e8ac75e6` | the deleted `port-cli-v2.08`: the port onto the `v02.08.00.50` beta, stale and never promoted |
| `archive/v2.7-cli` | `6cb539d2f` | the entire pre-port 2.7-era lineage |

## Port playbook

Spec and plan: `docs/superpowers/specs/2026-07-14-port-cli-v208-design.md`
and `docs/superpowers/plans/2026-07-14-port-cli-v208.md`. They were
written for the `v02.08.00.50` beta and have been re-executed unchanged
for every port since.

1. Branch `port-cli-v<version>` from the GA tag.
2. Cherry-pick the `<old-base-tag>..master` commits **verbatim** (their
   subjects keep the old version number; the new base is recorded in
   `status.md`).
3. Diff every libslic3r header that `src/cli` / `tests/cli` include, and
   check removals against both trees.
4. Rebuild deps if a recipe changed (`build.md`), build, run
   `cli_tests`, check the `cli_tests` link log for `LNK4088`, run the
   post-build smoke.
5. Bambu Studio sign-off: run `manual-test.md` with the installed CLI to
   produce `bcli_smoke.3mf`, and have the user open AND slice it in the
   matching Bambu Studio version.
6. Promote and push (below), only with the user's approval.

The 2.07, 2.08 and 2.09 ports needed zero changes to `src/cli` or
`tests/cli` source.

## Carried non-CLI delta

The only upstream files the project changes. Checked 2026-12-04 with
`git diff --stat v02.09.02.62 master -- . ':!src/cli' ':!tests/cli' ':!docs'`:

- 2 hooks: `add_subdirectory(cli)` in `src/CMakeLists.txt` and
  `tests/CMakeLists.txt`.
- 10 `cmake_minimum_required` bumps to 3.5: `src/Shiny`, `src/earcut`,
  `src/glu-libtess`, `src/imgui`, `src/imguizmo`, `src/libigl`,
  `src/minilzo`, `src/miniz`, `src/qhull`, `src/semver`. Bump only where
  upstream is still *below* 3.5: `src/admesh`, `src/boost` and
  `cmake/modules/FindOpenVDB.cmake` are at 3.13 and must NOT be
  downgraded. `src/clipper` (2.8.12) was never in the set; it matters
  only under CMake 4.
- The `-DCMAKE_POLICY_VERSION_MINIMUM=3.5` line in `deps/CMakeLists.txt`
  (Windows also gets it via `DEP_CMAKE_OPTS`; macOS/Linux would
  otherwise have no floor).
- `.gitignore` (the manual-smoke output dirs).
- The ffmpeg pkg-config fix: `deps/FFMPEG/FFMPEG.cmake` +
  `deps/FFMPEG/fix_pc_prefix.cmake` (see `build.md`).
- `CLAUDE.md`.

Absorbed upstream by 2.08; do NOT re-apply: the `Freetype::Freetype`
fix and all six macOS/Clang-21 hunks (`check_cxx_compiler_flag` probe,
`ASSIMP_BUILD_ZLIB`, the wxWidgets policy floor, `MediaPlayCtrl.h` /
`wxMediaCtrl2.h`). Upstream's versions are in several cases strictly
better.

## Copied from the GUI

`object add-text` (0.6.0) has to make the same letters as Bambu Studio's Text
tool, whose layout code lives in the GUI library. `src/cli/text_layout.cpp`
holds a copy. At every port, diff these between the old and the new tag:

| Original | Copy, or what depends on it |
|---|---|
| `src/slic3r/GUI/Jobs/EmbossJob.cpp`: `calc_position_points`, `calc_line_align_shifts`, `calc_position_points_by_lines` | `letter_positions`, `align_shift`, `text_positions` |
| same: `create_all_char_mesh`, `calc_project_tran`, `calc_mesh_offset`, `SAFE_SURFACE_OFFSET`, `CreateObjectTextJob` | `build_text_mesh` |
| same: `GenerateTextJob::get_sub_mesh_tran` | `text_letter_transformation` |
| `src/slic3r/GUI/Gizmos/GLGizmoText.cpp`: `get_text_info`, `set_default_boldness`, `update_default_italic`, `line_gap_mm_to_font_points`, `TextDataBase::create_shape`, `create_default_styles` | `make_text_info` |
| same: `select_facename`, and `WxFontUtils::create_font_file` | `text_font.cpp` |
| same: `load_init_text`, `update_text_tran_in_model_object`, `absorb_text_scale_into_parameters`, `normalize_absorbed_text_scale`, `generate_text_tran_in_world` | the replay in `tests/cli/unit/test_text_edit_replay.cpp` |
| `GLGizmoText.hpp`: `CUR_FONT_VERSION` | `TEXT_TOOL_VERSION` |
| Eigen's `computeRotationScaling` (`src/eigen/.../Transform.h`), used by `Geometry::Transformation` | `TEXT_MIRROR_SCALE` |

Two tests notice a change that matters: `[text_layout]` compares our letters
with files Bambu Studio saved (`tests/cli/fixtures/text/`), and `[text_replay]`
replays the tool's edits at every angle. The fixtures are only as new as the
version that saved them: after a port, let the user retype and save one again
in the new Bambu Studio, blank its `DesignerUserId`, and add it.

## Promotion push sequence

Run only with the user's explicit approval, in this order:

1. Push the rollback tag FIRST: `git push origin archive/<name>`. It is
   the only thing keeping the overwritten `master` tip reachable on the
   remote.
2. `git push --force-with-lease=master:<old-master-sha> origin master`.
   Pin the lease to the explicit old SHA, not to the remote-tracking
   ref.
3. `git push -u origin port-cli-v<version>`.
4. Verify with `git ls-remote`.

Other clones (the Mac): after a forced promotion, reset the local
`master` to `origin/master`, as the Mac did on 2026-07-15 and
2026-12-03. A plain pull would try to merge two separate histories.

Retiring old port branches: tag-cover each tip first (push the new tag
first), then delete the remote branches in one push, each with a
`--force-with-lease` pinned to its expected tip. Verify with
`git ls-remote`.

**Auth.** Git Credential Manager cannot show its dialog from a
non-interactive shell (`fatal: User cancelled dialog`). If a push fails
that way, run that one push from a real terminal; the rest reuse the
cached credential. This bit the first push after the 2026-08-24 Windows
reinstall; on 2026-12-03 the credential was still cached.

## Push history

- **2026-07-14:** the `v02.07.01.62` port, same order. Its tip is
  preserved as `archive/v2.07.01-cli`.
- **2026-08-24:** the `v02.08.02.61` port (`570ffbe03...1f3e42224`,
  forced). `status.md`, 2026-08-24 entry, "Addendum". Its tip is
  preserved as `archive/v2.08.02-cli`.
- **2026-12-03:** the `v02.09.02.62` port (`a49bfacce...6c0f53b0e`,
  forced), then the old-branch cleanup. `status.md`, 2026-12-03 port
  entry, "Promotion + push".
