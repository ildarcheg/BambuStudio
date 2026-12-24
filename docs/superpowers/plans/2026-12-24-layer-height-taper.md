# Layer Height Taper Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** `bambu-cli` can print the upper part of an object with layers that get slightly thinner one after another, from a height the user names down to the printer's minimum.

**Architecture:** A pure function turns "start, end, step, minimum" into Bambu Studio's own list of (z, height) pairs. Project-level functions put that list on objects, ask libslic3r whether the slicer would keep it, and remember the facts it depends on. The verbs, the manifest ops and the "slope was lost" checks are thin callers of those functions.

**Tech Stack:** C++17, libslic3r, CLI11, nlohmann::json, Catch2 v2.

**Spec:** `docs/superpowers/specs/2026-12-24-layer-height-taper-design.md`

## Global Constraints

- No upstream file changes, no `#include "slic3r/..."`. Build only `bambu-cli` and `cli_tests`, Release, `--parallel 2`, in `build_v20902`; build and run recipes are in `docs/cli/build.md`.
- Paths and names are UTF-8. Never open a file with `std::ifstream` in `src/cli`.
- Heights above the bed are compared with 0.0001 mm of slack; layer heights and steps with 0.000001 mm; bed contact and "did the height change" with 0.001 mm.
- The last stored pair is always `(HS, last height)`, where `HS` is `bounding_box().max.z()` as `slicing_parameters` reports it (`object_print_z_height()`).
- Everything a user types or reads uses the real top, `ModelObject::get_max_z()`.
- Exit codes: 1 bad options or values (`std::invalid_argument`, `ManifestFieldError`); 6 no such object (`std::out_of_range`); 7 the object or project doesn't allow it (`InvalidStateError`).
- Text and JSON output of existing commands must not change for projects without variable layer heights.
- Test tag for all new cases: `[taper]`, next to `[unit]`, `[roundtrip]` or `[e2e]`.
- Full suite = four `cli_tests` processes at the same time, each with its own `TEMP`: `"[e2e]"`, `"[roundtrip]"`, `"plate_arrange: too-many-objects*"`, and everything else (`~[e2e]~[roundtrip]~"plate_arrange: too-many-objects*"`). The baseline is 721 cases / 9123 assertions; the four parts must add up to that plus the new cases.
- Branch `feat/layer-height-taper` from `master`. Commit locally; never push. Version `0.7.0`.

## Review Focus

1. An object with its own `layer_height` (0.12 on a 0.2 project): the slope starts from 0.12. → Task 3
2. A text object, 0.8 mm high: the slope works and it stays a text. → Task 3
3. The same slope set twice: the second run gives the same result, because it starts from the setting and not from the stored heights. → Task 3
4. `--count 3`: every copy gets the slope; three JSON entries, one text line. → Task 4
5. A manifest that adds a pause by layer number and then a slope on the same plate: refused, naming the pause step, not silently moved. → Task 5

## Files

| File | Holds |
|---|---|
| `src/cli/layer_taper.hpp/.cpp` (new) | The slope rules; the facts about an object's stored heights; no project knowledge |
| `src/cli/project_ops.*` | Slopes by object name, snapshots, the list entry; the drop-to-bed fix |
| `src/cli/project_state.hpp` | The slopes this run set |
| `src/cli/commands/taper_output.hpp` (new) | The text line and JSON entry shared by the verbs and `project apply` |
| `src/cli/commands/mutation_runner.hpp` | Notes in every single command |

---

### Task 1: Rest on the bed, and forget old heights

`plate drop-to-bed`, `plate auto-orient` and `object auto-orient` count model parts only and clear the cached bounding box.

**Files:**
- Modify: `src/cli/project_ops.cpp` (`plate_drop_to_bed`, `object_auto_orient`; delete `instance_world_min_z`)
- Modify: `tests/cli/unit/unit_helpers.hpp/.cpp` (new STL writers), `tests/cli/unit/test_object_placement.cpp` (use the moved helper)
- Test: `tests/cli/unit/test_plate_layout.cpp`

**Interfaces (produces, namespace `bambu_cli_unit`):**
```cpp
// moved from test_object_placement.cpp, unchanged
std::string write_box_stl(const std::string& tag, float x0, float y0, float z0, float x1, float y1, float z1);
// Slic3r::make_cone(radius, height) written with Slic3r::store_stl
std::string write_cone_stl(const std::string& tag, double radius, double height);
```

- [ ] **Step 1:** Create the branch. Commit the spec and this plan: `docs: design and plan for the layer height taper`.
- [ ] **Step 2: Move `write_box_stl`, add `write_cone_stl`.** Build; run `"[unit]"`. Expected: green, same count as before.
- [ ] **Step 3: Write the failing tests**

```cpp
// Adds a 20x20x30 box resting on the bed, plus a modifier cube whose bottom is 5 mm below the bed.
Slic3r::ModelObject* add_box_with_low_modifier(ProjectState& state);

TEST_CASE("drop-to-bed ignores modifiers", "[unit][plate_layout][taper]") {
    // plate_drop_to_bed:
    CHECK(object->get_min_z() == Approx(0.).margin(1e-6));
    // lift the instance 7 mm, drop again: the part is back on the bed, not the modifier
    CHECK(object->get_min_z() == Approx(0.).margin(1e-6));
}
TEST_CASE("auto-orient leaves the part, not its modifier, on the bed", "[unit][plate_layout][taper]");
    // after object_auto_orient and after plate_auto_orient: get_min_z() == 0 (margin 1e-3)
TEST_CASE("a moved object's cached height is dropped", "[unit][plate_layout][taper]") {
    // a box added with tf translate (128,128,0), so half sunk; read bounding_box() first to fill the cache
    CHECK(object->bounding_box().max.z() == Approx(15.));
    plate_drop_to_bed(state, PLATE);
    CHECK(object->bounding_box().max.z() == Approx(30.));
    // write_cone_stl(10, 30) with tf rotate rx 30, dropped: bounding_box().max.z() is 35.98 (margin 0.01).
    // object_auto_orient; keep the value; invalidate_bounding_box(); the value read again is the same, and not 35.98
}
```

- [ ] **Step 4: Run** `cli_tests "[taper]"`. Expected: the first two fail with 5 instead of 0, the last with 15 instead of 30.
- [ ] **Step 5: Implement.** Both functions use `obj.get_instance_min_z(ii)` and call `invalidate_bounding_box()` on each object they changed.
- [ ] **Step 6: Run** `"[taper]"`, then `"[plate_layout]"`. Expected: green.
- [ ] **Step 7: Commit** `fix(cli): drop-to-bed and auto-orient count model parts only`

### Task 2: The slope rules

**Files:**
- Create: `src/cli/layer_taper.hpp`, `src/cli/layer_taper.cpp`
- Modify: `src/cli/CMakeLists.txt`, `tests/cli/CMakeLists.txt`
- Test: `tests/cli/unit/test_layer_taper.cpp`

**Interfaces (produces, namespace `bambu_cli`):**
```cpp
struct TaperParams {
    double                from = 0.;
    std::optional<double> to, step, min;
};
struct TaperGeometry {
    double slicer_height = 0.;   // HS
    double real_top      = 0.;   // T
    double first_layer   = 0.;
    double layer_height  = 0.;   // h0
    double min_height    = 0.;   // the printer's minimum
};
struct TaperPlan {
    std::vector<double> profile;  // z, height, z, height, ... as ModelObject::layer_height_profile
    double start = 0., end = 0.;  // layer tops where thinning starts and ends
    double step  = 0.;            // the given step, or the fitted one
};
// The checks that need no object: every value finite, from >= 0, step >= 0.0001. Throws std::invalid_argument.
void check_taper_values(const TaperParams& p);
// Calls check_taper_values. Throws std::invalid_argument for every other exit-1 case in the spec's "Errors".
TaperPlan plan_taper(const TaperGeometry& g, const TaperParams& p);
```

- [ ] **Step 1: Write the failing tests**

Helper: `sliced(geometry, plan)` runs `Slic3r::generate_object_layers` on `plan.profile`, with a `SlicingParameters` filled from the geometry (`max_layer_height` 0.28, or `h0` if that is higher). It returns the heights and tops of the layers whose middle is below `real_top`.

`TEST_CASE("taper: the layers the slicer makes", "[unit][taper]")`, on a 30 mm object with first layer 0.2, `h0` 0.2, minimum 0.08 unless the row says otherwise. Heights are checked to 1e-4:

| from | to | step | min | other | layers | start | end | last height | top |
|---|---|---|---|---|---|---|---|---|---|
| 20 | | | | | 172 | 20 | 30 | 0.08 | 30 |
| 20 | 27 | | | | 188 | 20 | 27 | 0.08 | 30.04 |
| 20 | | 0.002 | | | 181 | 20 | 28.34 | 0.08 | 30.02 |
| 20 | 24 | 0.002 | | | 162 | 20 | 24.048 | 0.154 | 30.054 |
| 20 | | 0.05 | | | 224 | 20 | 20.33 | 0.08 | 30.01 |
| 20 | 20.16 | | | | 225 | 20 | 20.16 | 0.08 | 30 |
| 20 | | | 0.1 | | 167 | 20 | 30 | 0.1 | 30 |
| 0 | | | | | 214 | 0.2 | 30 | 0.08 | 30 |
| 10 | | | | | 193 | 10 | 30 | 0.08 | 30 |
| 15 | | | | | 183 | 15 | 30 | 0.08 | 30 |
| 25 | | | | | 161 | 25 | 30 | 0.08 | 30 |
| 20.05 | | | | | 171 | 20.2 | 30 | 0.08 | 30 |
| 30 | | | | object 40 mm | 222 | 30 | 40 | 0.08 | 40 |
| 20 | | | | `h0` 0.12 | 266 | 20 | 30 | 0.08 | 30 |
| 20 | | | | `HS` 35.9808, `T` 30.9808 | 179 | 20 | 30.9808 | 0.08 | 30.9808 |

Also: for `step` 0.05 the first three thinner layers are 0.15, 0.10, 0.08. For the first row, `plan.step` is 0.001659 (margin 1e-6).

```cpp
TEST_CASE("taper: the stored list is one the slicer keeps", "[unit][taper]") {
    // Grid: slicer height {3.7, 12, 30, 59.95}; real top equal to it, or 5 mm lower where that leaves
    // more than 1 mm; (h0, min) {(0.2,0.08), (0.28,0.08), (0.12,0.08), (0.3,0.12)}; from at 0, 1/3, 2/3
    // and 0.9 of the real top; to none or halfway from `from` to the top; step none, 0.002 or 0.03.
    // 672 combinations; a std::invalid_argument is allowed, for at most 20 of them (the prototype refused 9).
    CHECK(profile[profile.size() - 2] == Approx(g.slicer_height).margin(1e-6));
    CHECK(profile[0] == 0.);
    CHECK(profile[1] == g.first_layer);
    // each sliced layer after the first == that layer's stored height (margin 2e-6); extra layers == the last one
    // heights never grow after the first layer
    // no `to`, no `step`: some layer top is within 1e-4 of the real top
}
TEST_CASE("taper: refused values", "[unit][taper]") {
    // all std::invalid_argument, 30 mm object unless stated; message contains the text on the right
    // from NaN, to inf                              "finite"
    // from -1                                       "--taper-from"
    // from 30                                       "30"
    // from 20, to 20                                "--taper-to"
    // from 20, to 30.01                             "30"
    // step 0, step 0.00009                          "0.0001"
    // min 0.07                                      "0.08"
    // min 0.2                                       "0.2"
    // from 20, to 20.15                             "no even slope" and "--taper-step"
    // h0 0.12, from 12.2, to 12.42                  "no even slope"
    // from 20.05, to 20.15, step 0.002              "thinner" and "20.2"
    // object 29.85 mm, from 29.7, step 0.002        "thinner" (the only thinner layer lies above the real top)
}
```

- [ ] **Step 2: Run** `"[unit][taper]"`. Expected: does not compile, `layer_taper.hpp` missing. Add empty functions returning `{}`; the new cases fail.
- [ ] **Step 3: Implement** the spec's "The rules", "Tolerances", "Stored form" and "The last pair", in that order. Only the last pair needs care:

```cpp
// after two pairs per layer were appended up to HS:
while (last_z > HS && z_before_last >= HS) drop_last_pair();
if (last_z >= HS) last_z = HS; else append(HS, last_height);
```

- [ ] **Step 4: Run** `"[unit][taper]"`. Expected: green.
- [ ] **Step 5: Commit** `feat(cli): work out a layer height taper`

### Task 3: Slopes on objects

**Files:**
- Modify: `src/cli/layer_taper.hpp/.cpp`, `src/cli/project_ops.hpp/.cpp`, `src/cli/project_state.hpp`
- Test: `tests/cli/unit/test_layer_taper_objects.cpp`, `tests/cli/roundtrip/test_layer_taper.cpp`

**Interfaces:**
- Consumes: Task 2; `write_box_stl`, `write_cone_stl`.
- Produces:
```cpp
// layer_taper.hpp
struct LayerHeightFacts {
    size_t              object_id = 0;    // ObjectID, never reused
    std::string         name;
    std::vector<double> heights;          // the stored list
    TaperGeometry       geometry;
    std::optional<bool> applies;          // would the slicer keep them? nullopt in multi_nozzle_diameter_mode
};
// nullopt: the object has no variable layer heights
std::optional<LayerHeightFacts> layer_height_facts(const Slic3r::ModelObject& object, const Slic3r::DynamicPrintConfig& project);
// What no longer fits, as the end of a sentence about the object; nullopt: nothing changed
std::optional<std::string> layer_heights_conflict(const LayerHeightFacts& before, const LayerHeightFacts& now);

struct TaperReport {
    std::string name;
    double from = 0., to = 0., layer_height = 0., end_height = 0., step = 0., top = 0.;
    int    layers = 0;
};
struct SetTaper {                          // a slope this run set
    LayerHeightFacts facts;
    TaperReport      report;
    int              step_index = 0;       // project apply: 1-based manifest step, 0 until stamped
    std::string      op;                   // project apply: that step's op
};

// project_state.hpp, in ProjectState
std::vector<SetTaper> set_tapers;

// project_ops.hpp
std::vector<TaperReport> taper_objects(ProjectState& state, const std::vector<int>& object_indices, const TaperParams& p);
std::vector<TaperReport> set_object_taper(ProjectState& state, const std::string& name, const TaperParams& p);
int  remove_object_taper(ProjectState& state, const std::string& name);   // how many objects had heights
std::vector<LayerHeightFacts> snapshot_layer_heights(const ProjectState& state);   // only heights that apply
std::vector<std::string> layer_height_notes(const std::vector<LayerHeightFacts>& before, const ProjectState& now);

struct ListedLayerHeights { double min = 0., max = 0.; std::optional<int> layers; std::optional<bool> applies; };
// ListedObject gets: std::optional<ListedLayerHeights> layer_heights;
```

Decisions the tests don't show:
- Checks run in this order: `check_taper_values`; per object `multi_nozzle_diameter_mode`, raft, bed contact, layer height already at the minimum (all exit 7); `plan_taper`; "would the slicer keep it" (exit 7). Nothing is stored until every object passed.
- "Would the slicer keep it" is `PrintObject::update_layer_height_profile` with a **copy** of the list; `false` means kept.
- The report's `layers`, `end_height` and `top` come from `generate_object_layers` with the object's effective `precise_z_height`, counting layers whose middle is below the real top.
- The exit-7 message for "would the slicer keep it" names the first layer height and the limits when that is the reason: `Bambu Studio would ignore the slope: the first layer height 0.3 is outside 0.08 to 0.28`.
- `taper_objects` replaces an older `set_tapers` entry of the same object; `remove_object_taper` erases it.
- `layer_height_notes` skips objects that are gone, that have an entry in `set_tapers`, or whose stored list changed.
- Notes go to `state.notes`: `object '<name>': replaced the variable layer heights it had`, and `object '<name>': its height ranges no longer set the layer height`.
- Conflict texts: `Bambu Studio will ignore its layer heights (the object's height changed)`, the same with `(the first layer height changed)`, `(the printer's layer height limits changed)` or `(multi_nozzle_diameter_mode is on)`; and, when the heights still apply, `its layer heights still use the old layer height`, `its layer heights were made for another object height` or `its layer heights were made for another minimum layer height`. A note is `object '<name>': <conflict>; run object set-taper again`.

- [ ] **Step 1: Write the failing unit tests.** Fixture: the local reference project (A1, 0.4 mm nozzle, 0.2 / 0.2 mm, limits 0.08 to 0.28, four filament slots), with a 20x20x30 box named `tower` added automatically.

```cpp
TEST_CASE("set-taper: report and stored heights", "[unit][taper]");
    // from 20: one report {"tower", 20, 30, 0.2, 0.08, ~0.001659, top 30, layers 172}; one set_tapers entry
    // from 20, to 24, step 0.002: 162 layers, end_height 0.154, top 30.054
    // the same with project precise_z_height=1: 162 layers, end_height 0.1432, top 30.0 (margin 1e-3)
    // again with precise_z_height=0 on the object only: 0.154
TEST_CASE("set-taper: an object's own layer height counts", "[unit][taper]");      // layer_height 0.12 on the object: 266 layers
TEST_CASE("set-taper: every object with that name", "[unit][taper]");              // boxes of 30 and 40 mm: tops 30 and 40
TEST_CASE("set-taper: twice gives the same", "[unit][taper]");                     // equal lists; one set_tapers entry; note "replaced"
TEST_CASE("set-taper: a tilted cone reaches the minimum at its real top", "[unit][taper]");
    // cone 10/30, rotate rx 30, drop-to-bed, from 20: 179 layers, end_height 0.08, top 30.9808; facts.applies == true
TEST_CASE("set-taper: a text stays a text", "[unit][taper]");                      // 0.8 mm text, from 0.4: 5 layers, top 0.8, is_text()
TEST_CASE("set-taper: a low modifier doesn't count as the object's bottom", "[unit][taper]");   // Task 1's object: accepted
TEST_CASE("set-taper: refused objects", "[unit][taper]");
    // unknown name                                          std::out_of_range
    // half sunk (translate without z)                       InvalidStateError, "drop-to-bed" and "set-taper"
    // raft_layers 1 on the object; multi_nozzle_diameter_mode on; layer_height 0.08   InvalidStateError
    // initial_layer_print_height 0.3                        InvalidStateError, "first layer"
    // two `tower`s, one half sunk: throws, and the other one has no heights
TEST_CASE("remove-taper", "[unit][taper]");                                        // returns 1, then 0; unknown name: std::out_of_range
TEST_CASE("height ranges: a note", "[unit][taper]");                               // layer_config_ranges[{2,4}] with layer_height 0.1
TEST_CASE("object list: layer heights", "[unit][taper]");
    // none: nullopt. After from 20: {0.08, 0.2, 172, true}. After initial_layer_print_height 0.24: applies false, layers nullopt.
    // multi_nozzle_diameter_mode on: both nullopt
TEST_CASE("notes when heights stop fitting", "[unit][taper]");
    // snapshot, clear set_tapers, change, then layer_height_notes; each gives one note containing the text:
    // config initial_layer_print_height 0.24     "first layer height changed"
    // config layer_height 0.16                   "old layer height"
    // config min_layer_height 0.1                "limits changed"
    // min_layer_height "0.08,0.16,0.16,0.16" from the start, then set_object_filament(3)    "limits changed"
    //   (filament 3, not 2: libslic3r looks the limit up one place lower than the slot)
    // tilted cone: object_auto_orient            "object's height changed"
    // offset z - 5 on the instance (then invalidate), snapshot, plate_drop_to_bed: no note, the heights didn't apply before either
    // plate_arrange, plate_center, set_object_filament(3) with equal limits, remove_object: no note
```

- [ ] **Step 2: Write the failing roundtrip tests**

```cpp
TEST_CASE("taper: heights survive save and load", "[roundtrip][taper]");
    // objects a, tower, b; slope on tower; save, load: tower's list equal (margin 1e-6) and applies == true, a and b have none
    // remove a, save, load: tower still has its list, b none
```

- [ ] **Step 3: Run** `"[taper]"`. Expected: does not compile; with empty bodies the new cases fail.
- [ ] **Step 4: Implement.** `layer_height_facts` reads `PrintObject::slicing_parameters(project, object, float(object.bounding_box().max.z()))`, as `make_pause_ctx` does.
- [ ] **Step 5: Run** `"[taper]"`, then `"[unit]"` without the slow case. Expected: green.
- [ ] **Step 6: Commit** `feat(cli): set and remove a taper on objects`

### Task 4: The commands

**Files:**
- Create: `src/cli/commands/taper_output.hpp`
- Modify: `src/cli/commands/object.cpp`, `src/cli/commands/mutation_runner.hpp`
- Test: `tests/cli/e2e/test_object_taper.cpp`

**Interfaces:**
- Consumes: Task 3. `add_object_to_plate` returns the first copy's index in `ObjectRef::object_idx`; the copies follow it.
- Produces (`taper_output.hpp`, inline):
```cpp
nlohmann::json taper_json(const TaperReport& r);   // keys and order as in the spec's "Output"; numbers rounded to 4 decimals
std::string    taper_line(const TaperReport& r);
// "taper: 172 layers; 0.2 mm up to z 20, then about 0.0017 mm thinner per layer, down to 0.08 mm at z 30"
std::vector<std::string> taper_lines(const std::vector<TaperReport>& reports);   // identical lines once
```

`run_mutation` (both forms) takes `snapshot_layer_heights` after loading. After the mutator it collects `state.notes` plus `layer_height_notes`. Each note becomes a `\nnote: ` line in text mode and an entry of `data.notes` in JSON mode, appended to a `notes` array that is already there. Without notes the output is exactly what it was.

- [ ] **Step 1: Write the failing tests**

```cpp
TEST_CASE("object add --taper-from", "[e2e][taper]");
    // exit 0; stdout has "object added: tower" and the line above, word for word
    // --json: data.tapers == [{"name":"tower","from":20.0,"to":30.0,"layer_height":0.2,"end_height":0.08,"step":0.0017,"layers":172,"top":30.0}]
    // --count 3: three entries, the text line once
    // without --taper-from: the JSON reply has no "data"
TEST_CASE("object set-taper and remove-taper", "[e2e][taper]");
    // set-taper --taper-from 20 --taper-to 24 --taper-step 0.002: "taper set: tower", 162 layers
    // object list: ` layer-heights=0.154-0.2 layers=162`; JSON "layer_heights": {"min":0.154,"max":0.2,"layers":162,"applies":true}
    // after config set initial_layer_print_height 0.24: ` layer-heights=ignored`; "layers": null, "applies": false
    // remove-taper: "taper removed: tower"; object list as before the slope
    // remove-taper again: exit 0, "no variable layer heights on: tower"
TEST_CASE("taper: errors write nothing", "[e2e][taper]");
    // --output to a new path, and in place with the file's bytes compared:
    // exit 1: set-taper without --taper-from; object add with only --taper-to, only --taper-step, only --taper-min;
    //         --taper-from abc, nan, 20,5, -1, 30; --taper-to 31; --taper-step 0; --taper-min 0.05
    // exit 6: set-taper --name nobody        exit 7: object add --translate 80,128 --taper-from 20
TEST_CASE("a command that loses a slope says so", "[e2e][taper]");
    // config set initial_layer_print_height 0.24: exit 0, "note: object 'tower': Bambu Studio will ignore its layer heights"
    // --json: data.notes has that text; for `config set` there is no other data
    // object add-text --bold on the same project: data.notes still has its own note about bold, once
    // plate arrange: no "note:"
```

- [ ] **Step 2: Run** `"[e2e][taper]"`. Expected: exit 1 from CLI11, "The following argument was not expected: --taper-from".
- [ ] **Step 3: Implement** the shared option group (`--taper-from`, `--taper-to`, `--taper-step`, `--taper-min`), `set-taper`, `remove-taper`, the list output and the notes. `--taper-to`, `--taper-step` or `--taper-min` without `--taper-from` throws `std::invalid_argument("--taper-to, --taper-step and --taper-min need --taper-from")`. Help texts say "mm above the bed" and name the defaults.
- [ ] **Step 4: Run** `"[taper]"`, then `"[e2e]"`. Expected: green.
- [ ] **Step 5: Commit** `feat(cli): object add --taper-from, set-taper, remove-taper`

### Task 5: Manifests

**Files:**
- Modify: `src/cli/apply_helpers.hpp/.cpp`, `src/cli/commands/project_apply.cpp`, `src/cli/commands/project_apply_internal.hpp`
- Test: `tests/cli/unit/test_apply_taper.cpp`, `tests/cli/e2e/test_apply_taper.cpp`

**Interfaces:**
- Consumes: Task 3 (`SetTaper`, `layer_heights_conflict`, `snapshot_layer_heights`, `layer_height_notes`), Task 4 (`taper_output.hpp`).
- Produces:
```cpp
TaperParams parse_taper(const nlohmann::json& step);   // apply_helpers.hpp; step["taper"]; ManifestFieldError
// project_apply_internal.hpp
class TaperRecheckError : public InvalidStateError { /* step_index(), op(), as AddedPauseRecheckError */ };
void recheck_tapers(ProjectState& state);   // drops entries whose object or heights are gone; throws for the earliest step
```

`run_apply` stamps every `set_tapers` entry whose `step_index` is 0 after each step, with the step's number and op. It runs `recheck_tapers` right after `recheck_added_pauses`, and reports it the same way. `layer_height_notes` for heights that were in the input go into `data.notes` without a step prefix.

- [ ] **Step 1: Write the failing tests**

```cpp
// unit: shape errors, all ManifestFieldError
    // taper is 20, [], "20"; {} (no from); {"from":"20"}; {"from":20,"foo":1}; {"from":20,"to":true}
    // object.set-taper without name or taper; object.remove-taper with taper
// unit: object.add with {"from":20,"to":24,"step":0.002} stores the same list as set_object_taper; "count":2 stores two
// unit: recheck_tapers
    // add with taper, then object.auto-orient on a tilted cone: throws, step 1, "object's height changed" (this fails if the cached height is read)
    // then config.set initial_layer_print_height 0.24 / layer_height 0.16: throws, names the step that set the slope
    // then object.remove, or object.remove-taper: no throw, entry gone
    // then object.set-taper again after the change: no throw, reported for the later step
    // plate.arrange, plate.center, plate.lock after it: no throw
// e2e
TEST_CASE("project apply: tapers", "[e2e][taper]");
    // [object.add with taper, plate.arrange]: exit 0; stdout has "step 1: taper: 172 layers; ..."; data.tapers[0] is the entry of `object add` plus "manifest_step":1
    // the same with --dry-run: the same data.tapers, no file
    // no taper in the manifest: "data" has no "tapers"
    // [object.add translate {x,y} , plate.drop-to-bed, object.set-taper]: exit 0
    // [object.add translate {x,y} with taper, plate.drop-to-bed]: exit 7, step 1, nothing written
    // [object.add with taper, config.set layer_height 0.16], also with --dry-run: exit 7, step 1, op "object.add", nothing written
    // [plate.add-pause layers [13], object.set-taper]: exit 7, step 1, op "plate.add-pause", "layer mapping changed"
    // slope already in the input, manifest changes initial_layer_print_height: exit 0, data.notes has "will ignore its layer heights"
```

- [ ] **Step 2: Run** `"[taper]"`. Expected: the new cases fail, because the field and the two ops are unknown.
- [ ] **Step 3: Implement.** Entries of `data.tapers` are `taper_json(report)` plus `manifest_step`, in step order. A slope that a later step replaced or removed is not listed.
- [ ] **Step 4: Run** `"[taper]"`, `"[project_apply]"`, then `"[e2e]"`. Expected: green.
- [ ] **Step 5: Commit** `feat(cli): tapers in project apply`

### Task 6: Docs, version, and Bambu Studio

**Files:**
- Modify: `src/cli/main.cpp` (`bambu-cli 0.7.0`), `docs/cli/reference.md`, `docs/cli/3mf-from-stl-guide.md`, `docs/cli/manual-test.md`, `docs/cli/architecture.md`, `docs/cli/open-items.md`, `docs/cli/status.md`, `CLAUDE.md`

- [ ] **Step 1: Version** 0.7.0 in `main.cpp` and at the top of `reference.md`. Run the test that checks `--version`, if there is one.
- [ ] **Step 2: `reference.md`:** options and errors in `object add`; new sections `object set-taper` and `object remove-taper`; `object list`; `data.notes` under "Output"; the manifest table, the `taper` field type and the end check; in "drop-to-bed" and "auto-orient", that only model parts count. Take the contents of the spec's "What users must know" and "The bed rule".
- [ ] **Step 3: Guide:** a section "Thinner layers towards the top" after "Editable names": the one-option example, the order for parts placed with `translate` (add, drop, `set-taper`), the slope before pauses, and prime towers. `architecture.md`: one bullet on the two heights and the last pair. `CLAUDE.md`: one bullet under "CLI conventions that are easy to break", and the new "Last green" numbers.
- [ ] **Step 4: Full suite** (four parts at once). Expected: all green, the count is 721 plus the new cases. Check the link output for `LNK4088`.
- [ ] **Step 5: Slice with the installed Bambu Studio.** Write files with the new build into the scratchpad, then run, each with its own `--datadir`, at most four at a time:

```
bambu-studio --datadir <empty folder> --slice 1 --outputdir <folder> --export-3mf out.3mf <in>.3mf
```

Count `; Z_HEIGHT:` lines in `plate_1.gcode`; the last one is the top. `result.json` must have `"return_code": 0`.

| File | Layers | Top |
|---|---|---|
| 30 mm box, `--taper-from 20` | 172 | 30.0 |
| the same, `--taper-to 24 --taper-step 0.002` | 162 | 30.05 |
| the same with `precise_z_height` 1 | 162 | 30.0 |
| cone 10/30 turned 30 degrees, dropped, `--taper-from 20` | 173 of the 179 reported (the tip is too small to print) | 30.48 |
| the same box beside a 12 mm box without a slope | 172 | 30.0 |

- [ ] **Step 6: `manual-test.md` Step 29** "thinner layers towards the top (0.7.0)": the commands that write the owner's sample files into `bambu-cli-signoff\taper-0.7.0`, and unticked `[BS check]` boxes: A, the Variable Layer Height panel shows the slope; B, drag it, then Smooth, then Reset; C, save, reopen, slice. `open-items.md`: 0.7.0 is not signed off yet, and no real print was made.
- [ ] **Step 7: `status.md`:** a dated entry with the test counts and the slicing table.
- [ ] **Step 8: Commit** `docs(cli): layer height taper; bambu-cli 0.7.0`

Installing 0.7.0 into `bambu-cli-bin`, merging and pushing are not part of this plan; each needs the owner's word.
