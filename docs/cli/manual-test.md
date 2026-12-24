# bambu-cli -- manual smoke test recipe (v1)

This recipe exercises the full v1 surface end-to-end against the canonical
local-realistic fixtures. Run it before every release. Each step documents the
expected exit code and output. Steps that interact with Bambu Studio are marked
**[BS layer-2 check]** -- the human performs those; the CLI steps can be
automated.

---

## Prerequisites

- `bambu-cli.exe` built at `build\src\cli\Release\bambu-cli.exe` (set `$cli`
  below to the actual path if different).
- Canonical fixtures committed under `tests\cli\fixtures\local\` in this repo:
  - `temp_project_for_bambu_studio.3mf` -- pre-configured reference
    (1 plate, 4 filament slots, AMS configured).
  - `stls\000_01_test_cube.stl`
  - `stls\000_01_test_cylinder.stl`
  - `stls\000_01_test_cone.stl`
  - `stls\000_01_test_bambu_cube.stl`
- Bambu Studio installed (used for layer-2 visual checks only).

Run this recipe from the repo root. Set these variables at the top of your
PowerShell session:

```powershell
$cli     = ".\build\src\cli\Release\bambu-cli.exe"
$out     = "$env:TEMP\bcli_smoke.3mf"
$ref     = ".\tests\cli\fixtures\local\temp_project_for_bambu_studio.3mf"
$stldir  = ".\tests\cli\fixtures\local\stls"
```

---

## Step 1: Verify the binary

```powershell
& $cli --version
& $cli --help
```

**Expected:**
- `--version` prints `bambu-cli 0.3.0` (exit 0).
- `--help` prints the subcommand list. The first line of the description reads
  `bambu-cli -- compose .3mf project files for Bambu Studio` (two hyphens, no
  em-dash). Exit 0.

---

## Step 2: project init (clone-and-verify)

```powershell
& $cli project init $out --template $ref
Write-Host "exit: $LASTEXITCODE"
```

**Expected:** exit 0. Stdout:
```
project init: clone-and-verify succeeded -> <path to $out>
```

**[BS layer-2 check]** Open `$out` in Bambu Studio. Verify it looks identical
to the reference template (same plate name, same filament configuration in the
AMS panel). Close BS.

---

## Step 3: plate add -- add a second plate

```powershell
& $cli plate add $out --name "Plate-2"
Write-Host "exit: $LASTEXITCODE"

& $cli plate list $out
Write-Host "exit: $LASTEXITCODE"
```

**Expected:**
- `plate add` exits 0. Stdout: `plate added: Plate-2 -> <path>`
- `plate list` exits 0. Stdout lists both plate names (one per line with index),
  e.g.:
  ```
  1  <original plate name>
  2  Plate-2
  ```

**[BS layer-2 check]** Open `$out` in BS. The plate selector at the top shows
two plates. Close BS.

---

## Step 4: object add -- place objects on Plate-2 with filament, transforms

```powershell
& $cli object add $out --plate "Plate-2" `
    --stl "$stldir\000_01_test_cube.stl" `
    --filament 1 --translate 30,30
Write-Host "exit: $LASTEXITCODE"

& $cli object add $out --plate "Plate-2" `
    --stl "$stldir\000_01_test_cylinder.stl" `
    --filament 2 --translate 80,30
Write-Host "exit: $LASTEXITCODE"

& $cli object add $out --plate "Plate-2" `
    --stl "$stldir\000_01_test_cone.stl" `
    --filament 3 --translate 30,80
Write-Host "exit: $LASTEXITCODE"

& $cli object add $out --plate "Plate-2" `
    --stl "$stldir\000_01_test_bambu_cube.stl" `
    --filament 4 --translate 80,80 --rotate 0,0,45 --scale 1.2
Write-Host "exit: $LASTEXITCODE"
```

**Expected:** each command exits 0. Stdout per command:
```
object added: <stem name> -> <path>
```

Verify with object list:

```powershell
& $cli --json object list $out
Write-Host "exit: $LASTEXITCODE"
```

**Expected:** exit 0. JSON contains `"object_count":4` and all four object names
in the `"objects"` array. Each object has an `"extruder"` field matching the
`--filament` value passed (1, 2, 3, 4 respectively).

**[BS layer-2 check]** Open `$out` in BS. Switch to Plate-2. Four objects are
visible, each rendered in its distinct AMS slot color. The bambu-cube is
rotated 45 degrees and visibly larger (1.2x scale). Close BS.

---

## Step 5: multi-copy object add (--count)

```powershell
& $cli object add $out --plate "Plate-2" `
    --stl "$stldir\000_01_test_cube.stl" `
    --filament 1 --count 3
Write-Host "exit: $LASTEXITCODE"

& $cli --json object list $out
Write-Host "exit: $LASTEXITCODE"
```

**Expected:** `object add` exits 0. The subsequent `object list` reports
`"object_count":7` (4 from step 4 + 3 copies from this step). All three new
copies are named `000_01_test_cube`.

---

## Step 6: config set -- project-level override

```powershell
& $cli config set $out --key line_width --value 0.5
Write-Host "exit: $LASTEXITCODE"

& $cli --json config list $out --changed-only
Write-Host "exit: $LASTEXITCODE"
```

**Expected:**
- `config set` exits 0. Stdout: `config set: project line_width=0.5 -> <path>`
- `config list --changed-only` exits 0. JSON output contains `"key":"line_width"`
  and `"value":"0.5"` in the `"entries"` array.

**[BS layer-2 check]** Open `$out` in BS. In the process settings panel, Line
width should show 0.5 mm as a project override.

---

## Step 7: config set --object -- per-object override

```powershell
& $cli config set $out --object "000_01_test_cube" --key line_width --value 0.4
Write-Host "exit: $LASTEXITCODE"
```

**Expected:** exit 0. Stdout:
```
config set: object '000_01_test_cube' line_width=0.4 -> <path>
```

**[BS layer-2 check]** Open `$out` in BS. Select the cube object on Plate-2.
In Object Settings, Line width shows 0.4 mm as a per-object override.

---

## Step 8: object set-filament -- retrofit existing object

```powershell
& $cli object set-filament $out --name "000_01_test_cylinder" --filament 4
Write-Host "exit: $LASTEXITCODE"

& $cli --json object list $out --plate "Plate-2"
Write-Host "exit: $LASTEXITCODE"
```

**Expected:**
- `set-filament` exits 0. Stdout: `set-filament: 000_01_test_cylinder -> 4`
- `object list` JSON shows `"extruder":4` for the cylinder entry.

---

## Step 9: object remove (with group-by-name)

```powershell
# Remove the cone (single object).
& $cli object remove $out --name "000_01_test_cone"
Write-Host "exit: $LASTEXITCODE"

# Remove all 3 copies of the cube added in step 5.
# group-by-name removes all ModelObjects sharing that name.
& $cli object remove $out --name "000_01_test_cube"
Write-Host "exit: $LASTEXITCODE"

& $cli --json object list $out
Write-Host "exit: $LASTEXITCODE"
```

**Expected:**
- Both `object remove` commands exit 0.
- The final `object list` reports `"object_count":2` (cylinder and bambu_cube
  remain on Plate-2). No entry for `000_01_test_cone` or `000_01_test_cube`.

---

## Step 10: plate rename

```powershell
& $cli plate rename $out --from "Plate-2" --to "FinalLayout"
Write-Host "exit: $LASTEXITCODE"

& $cli plate list $out
Write-Host "exit: $LASTEXITCODE"
```

**Expected:**
- `plate rename` exits 0. Stdout: `plate renamed: Plate-2 -> FinalLayout in <path>`
- `plate list` shows "FinalLayout" in place of "Plate-2".

---

## Step 11: plate remove (remove an empty plate)

First add a throwaway plate, then remove it:

```powershell
& $cli plate add $out --name "Throwaway"
Write-Host "exit: $LASTEXITCODE"

& $cli plate remove $out --name "Throwaway"
Write-Host "exit: $LASTEXITCODE"

& $cli plate list $out
Write-Host "exit: $LASTEXITCODE"
```

**Expected:**
- Both commands exit 0.
- Final `plate list` shows only the original plate and "FinalLayout" (no
  "Throwaway").

---

## Step 12: config unset

```powershell
& $cli config unset $out --key line_width
Write-Host "exit: $LASTEXITCODE"

& $cli --json config list $out --changed-only
Write-Host "exit: $LASTEXITCODE"
```

**Expected:**
- `config unset` exits 0. Stdout: `config unset: project line_width -> <path>`
- `config list --changed-only` exits 0. JSON output does NOT contain
  `"key":"line_width"` (the key was removed from the changed set).

---

## Step 13: JSON mode smoke check

```powershell
& $cli --json inspect $out
Write-Host "exit: $LASTEXITCODE"
```

**Expected:** exit 0. JSON stdout Shape A:
```json
{"status":"ok","code":"ok","message":"inspect ok","data":{"plate_count":2,"object_count":2,"filament_count":4}}
```

(Exact counts depend on the steps above. `plate_count` should be 2 --
original plate + FinalLayout. `object_count` should be 2 -- cylinder and
bambu_cube. `filament_count` is determined by the template and should be 4.)

---

## Step 14: error handling smoke check

```powershell
& $cli inspect Z:\no\such\file.3mf
Write-Host "exit: $LASTEXITCODE"
```

**Expected:** exit 2. Stderr contains `file_not_found`.

```powershell
& $cli --json inspect Z:\no\such\file.3mf
Write-Host "exit: $LASTEXITCODE"
```

**Expected:** exit 2. Stderr contains JSON Shape A error:
`{"status":"error","code":"file_not_found","message":"..."}`

---

## Step 15: [BS layer-2 check] Final open + slice

Open `$out` in Bambu Studio:

1. Switch to the "FinalLayout" plate.
2. Verify two objects are present: cylinder and bambu_cube.
3. Cylinder should render in AMS slot 4 (retrofitted in step 8).
4. bambu_cube should render in AMS slot 4, rotated 45 degrees, scaled 1.2x.
5. Click **Slice plate**. Slicing must succeed with no errors.
6. In the preview, verify objects render in the correct AMS slot colors.
7. Save the gcode if desired.

---

## Step 16: plate center -- center every instance on a plate

```powershell
& $cli plate center $out --plate "Plate 01 test"
Write-Host "exit: $LASTEXITCODE"
```

**Expected:** exit 0. Stdout: `plate centered: Plate 01 test`.

**[BS layer-2 check]** Open `$out` in Bambu Studio. Every object on the
plate should be at the plate centroid (stacked if multiple). Z
unchanged.

[x] open-and-verify in Bambu Studio -- signed off 2026-05-30

---

## Step 17: plate drop-to-bed -- drop every instance to bed

```powershell
& $cli plate drop-to-bed $out --plate "Plate 01 test"
Write-Host "exit: $LASTEXITCODE"
```

**Expected:** exit 0. Stdout: `plate dropped-to-bed: Plate 01 test`. XY
unchanged; every object sits with its lowest face on the bed.

[x] open-and-verify in Bambu Studio -- signed off 2026-05-30

---

## Step 18: plate arrange -- mimic the per-plate Arrange button

```powershell
& $cli plate arrange $out --plate "Plate 01 test"
Write-Host "exit: $LASTEXITCODE"
```

**Expected:** exit 0. Stdout: `plate arranged: Plate 01 test`. Objects
on the plate nest without overlap, respecting `bed_exclude_area`. Other
plates untouched. If overflow: exit 9 with
`arrange: N object(s) did not fit on plate 'Plate 01 test'`.

[x] open-and-verify in Bambu Studio -- signed off 2026-05-30

---

## Step 19: plate auto-orient -- orient and drop every object on a plate

```powershell
& $cli plate auto-orient $out --plate "Plate 01 test"
Write-Host "exit: $LASTEXITCODE"
```

**Expected:** exit 0. Stdout: `plate auto-oriented: Plate 01 test`.
Each object on the plate rotated to its best printing orientation and
dropped to bed.

[x] open-and-verify in Bambu Studio -- signed off 2026-05-30

---

## Step 20: object auto-orient -- orient a single named object

```powershell
& $cli object auto-orient $out --name Bracket
Write-Host "exit: $LASTEXITCODE"
```

**Expected:** exit 0. Stdout: `object auto-oriented: Bracket`. All
instances of "Bracket" oriented and dropped, regardless of plate
membership.

[x] open-and-verify in Bambu Studio -- signed off 2026-05-30

---

## Step 21: project apply -- 12-plate batch workflow (M12)

The motivating M12 use case: build a multi-plate project in a single
load/save cycle via a JSON manifest. This recipe adds 12 plates + 1
cube per plate + 2 config keys in one call.

```powershell
$root = "$env:TEMP\bambu-m12-signoff\01-12-plate"
New-Item -ItemType Directory -Force $root | Out-Null
Copy-Item "$pwd\tests\cli\fixtures\reference.3mf" "$root\in.3mf" -Force
$cube = ("$pwd\tests\cli\fixtures\stls\cube.stl").Replace('\','\\')
$ops = @()
1..12 | ForEach-Object { $ops += "{`"op`":`"plate.add`",`"name`":`"P$_`"}" }
1..12 | ForEach-Object { $ops += "{`"op`":`"object.add`",`"plate`":`"P$_`",`"stl`":`"$cube`",`"name`":`"cube_P$_`"}" }
$ops += '{"op":"config.set","values":{"layer_height":"0.2","line_width":"0.45"}}'
$mf = "{`"version`":1,`"operations`":[$($ops -join ',')]}"
Set-Content -Path "$root\m.json" -Value $mf
& $cli --json project apply "$root\in.3mf" --manifest "$root\m.json" --output "$root\out.3mf"
Write-Host "exit: $LASTEXITCODE"
```

**Expected:** exit 0. Stdout JSON includes `"steps_applied":25` (12
plate.add + 12 object.add + 1 config.set) and
`"output":"$root\out.3mf"`.

**[BS layer-2 check]** Open `$root\out.3mf` in Bambu Studio. The plate
selector should show **13 plates total** (the canonical "Plate 01 test"
plus P1..P12). Switching through each P1..P12 plate should show one
cube (`cube_P<N>`) centered on that plate. The Process / Print
settings panel should show `layer_height = 0.2` and the line-width
override applied.

[x] open-and-verify in Bambu Studio -- signed off 2026-06-01

---

## Step 22: project apply -- object.add with translate + drop-to-bed (M12)

Verifies the `parse_transform` integration: a manifest-specified
`translate` lands the object at the right plate-local coordinates.

**Pattern note:** `object.add` with a manual `translate` does NOT apply
the default Z-drop (the drop only fires on the no-transform code path).
`translate` positions the centre of the part's bounding box (since
2026-12-04, for any STL; before that only for origin-centred STLs like
this cube), so a bare `translate: {x: 80, y: 80}` puts the cube centre at
z=0 — half-below-bed. The realistic batch
pattern is to follow `object.add` with `plate.drop-to-bed` (this is
what the GUI's add-then-drop gizmo combination does). This step's
manifest demonstrates that pattern.

```powershell
$root = "$env:TEMP\bambu-m12-signoff\02-object-add-tx"
New-Item -ItemType Directory -Force $root | Out-Null
Copy-Item "$pwd\tests\cli\fixtures\reference.3mf" "$root\in.3mf" -Force
$cube = ("$pwd\tests\cli\fixtures\stls\cube.stl").Replace('\','\\')
$mf = @"
{"version":1,"operations":[
  {"op":"object.add","plate":"Plate 01 test","stl":"$cube","name":"cube_off_center","translate":{"x":80.0,"y":80.0}},
  {"op":"plate.drop-to-bed","plate":"Plate 01 test"}
]}
"@
Set-Content -Path "$root\m.json" -Value $mf
& $cli --json project apply "$root\in.3mf" --manifest "$root\m.json" --output "$root\out.3mf"
Write-Host "exit: $LASTEXITCODE"
```

**Expected:** exit 0. Stdout JSON includes `"steps_applied":2`.

**[BS layer-2 check]** Open `$root\out.3mf` in Bambu Studio. On "Plate
01 test" you should see a new object `cube_off_center` placed at
plate-local (80, 80) — visibly off-centered toward the upper-right
quadrant of the bed — and **sitting on the bed** (bottom face at z=0,
not intersecting the build plate). The pre-existing reference object
stays where it was.

[x] open-and-verify in Bambu Studio -- signed off 2026-06-01

---

## Step 23: project apply -- plate.arrange via batch (M12)

Adds a new plate, places 4 cubes on it (default placement), then runs
`plate.arrange` — all in one manifest. Verifies the arrange step
correctly lays out batch-added objects.

```powershell
$root = "$env:TEMP\bambu-m12-signoff\03-plate-arrange"
New-Item -ItemType Directory -Force $root | Out-Null
Copy-Item "$pwd\tests\cli\fixtures\reference.3mf" "$root\in.3mf" -Force
$cube = ("$pwd\tests\cli\fixtures\stls\cube.stl").Replace('\','\\')
$ops = @('{"op":"plate.add","name":"ArrangeTest"}')
1..4 | ForEach-Object { $ops += "{`"op`":`"object.add`",`"plate`":`"ArrangeTest`",`"stl`":`"$cube`",`"name`":`"cube_arr_$_`"}" }
$ops += '{"op":"plate.arrange","plate":"ArrangeTest"}'
$mf = "{`"version`":1,`"operations`":[$($ops -join ',')]}"
Set-Content -Path "$root\m.json" -Value $mf
& $cli --json project apply "$root\in.3mf" --manifest "$root\m.json" --output "$root\out.3mf"
Write-Host "exit: $LASTEXITCODE"
```

**Expected:** exit 0. Stdout JSON includes `"steps_applied":6` (1
plate.add + 4 object.add + 1 plate.arrange).

**[BS layer-2 check]** Open `$root\out.3mf` in Bambu Studio. The
"ArrangeTest" plate should contain **4 cubes laid out without
overlap**, nested compactly on the bed (typical 2×2 grid or
arrangement-engine layout). All 4 must be fully on-bed. The
canonical "Plate 01 test" remains unchanged.

[x] open-and-verify in Bambu Studio -- signed off 2026-06-01

---

## Step 24: project apply -- mixed-ops batch (M12)

The integration smoke: one manifest combining `plate.add` +
`object.add` (with transforms) + `config.set` (batch shorthand) +
`plate.arrange`. Verifies all four mutation classes compose correctly
in a single load/save cycle.

```powershell
$root = "$env:TEMP\bambu-m12-signoff\04-mixed"
New-Item -ItemType Directory -Force $root | Out-Null
Copy-Item "$pwd\tests\cli\fixtures\reference.3mf" "$root\in.3mf" -Force
$cube = ("$pwd\tests\cli\fixtures\stls\cube.stl").Replace('\','\\')
$mf = @"
{"version":1,"operations":[
  {"op":"plate.add","name":"MixedPlate"},
  {"op":"object.add","plate":"MixedPlate","stl":"$cube","name":"cube_mixed_1","translate":{"x":60,"y":60}},
  {"op":"object.add","plate":"MixedPlate","stl":"$cube","name":"cube_mixed_2","translate":{"x":200,"y":200}},
  {"op":"config.set","values":{"layer_height":"0.16","line_width":"0.5"}},
  {"op":"plate.arrange","plate":"MixedPlate"},
  {"op":"plate.drop-to-bed","plate":"MixedPlate"}
]}
"@
Set-Content -Path "$root\m.json" -Value $mf
& $cli --json project apply "$root\in.3mf" --manifest "$root\m.json" --output "$root\out.3mf"
Write-Host "exit: $LASTEXITCODE"
```

**Expected:** exit 0. Stdout JSON includes `"steps_applied":6`.

**Note:** `plate.arrange` operates on XY only — it does not drop to
bed. So the manifest appends `plate.drop-to-bed` to ensure the
manual-translate cubes sit on the bed in the final output (same
pattern as Step 22).

**[BS layer-2 check]** Open `$root\out.3mf` in Bambu Studio. The
"MixedPlate" plate should contain **2 cubes laid out without overlap**
(after arrange compacted them from their initial translate positions),
**both sitting on the bed**. The Process / Print settings panel should
show `layer_height = 0.16` and the line-width override. The canonical
"Plate 01 test" remains unchanged.

[x] open-and-verify in Bambu Studio -- signed off 2026-06-01

---

## Step 25: plate pauses -- add, slice, GUI round trip, plate remove (0.3.0)

Builds a three-plate project with one pause on the first and one on the
third plate, then removes the empty middle plate. Verifies that Bambu
Studio shows each pause at the intended layer, emits the pause G-code
there, writes the same `custom_gcode_per_layer.xml` as the CLI, and that
`plate remove` keeps the third plate's pause with it. `reference.3mf` has
0.2 mm layers (first layer 0.2 mm) and `machine_pause_gcode = M400 U1`.

```powershell
$root = "$env:TEMP\bambu-pause-signoff"
New-Item -ItemType Directory -Force $root | Out-Null
Copy-Item "$pwd\tests\cli\fixtures\reference.3mf" "$root\in.3mf" -Force
$cube = ("$pwd\tests\cli\fixtures\stls\cube.stl").Replace('\','\\')
$cyl  = ("$pwd\tests\cli\fixtures\stls\cylinder.stl").Replace('\','\\')
$mf = @"
{"version":1,"operations":[
  {"op":"plate.add","name":"Spacer"},
  {"op":"plate.add","name":"PauseC"},
  {"op":"object.add","plate":"Plate 01 test","stl":"$cube","name":"cube_pause"},
  {"op":"object.add","plate":"PauseC","stl":"$cyl","name":"cyl_pause"},
  {"op":"plate.center","plate":"Plate 01 test"},
  {"op":"plate.center","plate":"PauseC"},
  {"op":"plate.add-pause","plate":"Plate 01 test","layers":[13]},
  {"op":"plate.add-pause","plate":"PauseC","layers":[20]}
]}
"@
Set-Content -Path "$root\m.json" -Value $mf
& $cli --json project apply "$root\in.3mf" --manifest "$root\m.json" --output "$root\out.3mf"
Write-Host "exit: $LASTEXITCODE"
& $cli plate list-pauses "$root\out.3mf"
Write-Host "exit: $LASTEXITCODE"
```

**Expected:** `apply` exits 0 with `"steps_applied":8`. `list-pauses`
exits 0 and prints:
```
1  Plate 01 test  pauses: 1
    pause  z=2.6  layer=13  ok
2  Spacer  pauses: 0
3  PauseC  pauses: 1
    pause  z=4  layer=20  ok
```

**[BS layer-2 check] A: pause on the slider.** Open `$root\out.3mf` in
Bambu Studio.
1. On "Plate 01 test", click **Slice plate**. The vertical layer slider in
   the preview shows a pause tick at layer **13**, height **2.60**
   (hover it: "Pause"). No other tick.
2. Same on "PauseC": one pause tick at layer **20**, height **4.00**.
3. "Spacer" has no objects and no ticks.

**[BS layer-2 check] B: pause G-code.** Export the "Plate 01 test" G-code
(**Export plate sliced file** → G-code, or Export G-code) to
`$root\plate1.gcode`, then:

```powershell
Select-String -Path "$root\plate1.gcode" -Pattern "; PAUSE_PRINTING" -Context 12,2
```

**Expected:** exactly one match. The two lines after it are the pause
G-code, `M400 U1`. Above it, within the context, is the layer-change block
(`; CHANGE_LAYER`, `; Z_HEIGHT: 2.6`) of layer 13, the layer that prints
from z = 2.4 to 2.6, and none of layer 13's extrusion yet. So the printer
stops after layer 12 and before layer 13. (`M400 U1` can also occur in
the printer's own start or filament-change G-code; the `; PAUSE_PRINTING`
tag marks the per-layer pause.)

**[BS layer-2 check] C: GUI save round trip.** Still in Bambu Studio,
**Save Project As** `$root\gui.3mf` without changing anything. Then
compare the per-layer XML:

```powershell
Add-Type -AssemblyName System.IO.Compression.FileSystem
function Get-ZipEntryText($zip, $name) {
    $z = [IO.Compression.ZipFile]::OpenRead($zip)
    try { (New-Object IO.StreamReader($z.GetEntry($name).Open())).ReadToEnd() }
    finally { $z.Dispose() }
}
$a = Get-ZipEntryText "$root\out.3mf" "Metadata/custom_gcode_per_layer.xml"
$b = Get-ZipEntryText "$root\gui.3mf" "Metadata/custom_gcode_per_layer.xml"
Compare-Object ($a -split "`n") ($b -split "`n")
& $cli plate list-pauses "$root\gui.3mf"
```

**Expected:** `Compare-Object` prints nothing, or only differences that
are formatting (line endings, a `<plate>` block for "Spacer" with no
`<layer>`). The `<layer>` lines must match: `top_z="2.6..."` on
`plate_info id="1"` and `top_z="4"` on `plate_info id="3"`, both
`type="1"` (pause) and `gcode="M400 U1"`. `list-pauses` on the GUI file
prints the same as on `out.3mf`. Record any other difference in
`open-items.md`.

**Plate remove keeps pauses with their plates:**

```powershell
& $cli plate remove "$root\out.3mf" --name Spacer --output "$root\out2.3mf"
Write-Host "exit: $LASTEXITCODE"
& $cli plate center "$root\out2.3mf" --plate PauseC
Write-Host "exit: $LASTEXITCODE"
& $cli plate list-pauses "$root\out2.3mf"
Write-Host "exit: $LASTEXITCODE"
```

**Expected:** all three exit 0 (the `plate center` re-places the cylinder
on PauseC's new grid cell; `plate remove` doesn't move objects). Output:
```
1  Plate 01 test  pauses: 1
    pause  z=2.6  layer=13  ok
2  PauseC  pauses: 1
    pause  z=4  layer=20  ok
```

**[BS layer-2 check] D.** Open `$root\out2.3mf` in Bambu Studio. Two
plates. Slice each: "Plate 01 test" shows its pause at layer 13 only;
"PauseC" (now plate 2) shows its pause at layer 20 only. No pause has
moved to the other plate.

[ ] open-and-verify in Bambu Studio -- not yet signed off

---

## Step 26: plate custom G-code -- add, slice, GUI round trip (0.4.0)

Adds the guide's bed-drop recipe to a 10 mm cube at layer 50 (its top
layer) and a one-line item at layer 13, plus a pause at layer 20 for
contrast. Verifies that Bambu Studio shows both custom items on the slider
with their text, emits the text verbatim after the layer change, counts the
recipe's `M400 U1` as a pause in the sliced plate, and writes the same
`custom_gcode_per_layer.xml` as the CLI. Run 0.3.0's open checks B and C
(Step 25) in the same session.

```powershell
$root = "$env:TEMP\bambu-gcode-signoff"
New-Item -ItemType Directory -Force $root | Out-Null
Copy-Item "$pwd\tests\cli\fixtures\reference.3mf" "$root\in.3mf" -Force
$cube = ("$pwd\tests\cli\fixtures\stls\cube.stl").Replace('\','\\')
$recipe = @"
; bed-drop.gcode: lower the bed 100 mm, pause, raise it back
G91
G1 F600
G1 Z100
G90
M83
M400 U1
G91
G1 Z-100
G90
M83
"@
Set-Content -Path "$root\bed-drop.gcode" -Value $recipe -Encoding utf8
$mf = @"
{"version":1,"operations":[
  {"op":"object.add","plate":"Plate 01 test","stl":"$cube","name":"cube"},
  {"op":"plate.center","plate":"Plate 01 test"},
  {"op":"plate.add-gcode","plate":"Plate 01 test","layers":[50],"gcode_file":"bed-drop.gcode"},
  {"op":"plate.add-gcode","plate":"Plate 01 test","layers":[13],"gcode":"M117 layer 13 \u0442\u0435\u0441\u0442"},
  {"op":"plate.add-pause","plate":"Plate 01 test","layers":[20]}
]}
"@
Set-Content -Path "$root\m.json" -Value $mf
& $cli --json project apply "$root\in.3mf" --manifest "$root\m.json" --output "$root\out.3mf"
Write-Host "exit: $LASTEXITCODE"
& $cli plate list-pauses "$root\out.3mf"
Write-Host "exit: $LASTEXITCODE"
```

**Expected:** `apply` exits 0 with `"steps_applied":5` (Windows
PowerShell 5.1 writes the recipe with a BOM, which the CLI drops).
`list-pauses` exits 0 and prints:
```
1  Plate 01 test  pauses: 1
    custom  z=2.6  layer=13  ok  "M117 layer 13 тест"
    pause  z=4  layer=20  ok
    custom  z=10  layer=50  ok  "; bed-drop.gcode: lower the bed 100 mm, pause, raise it back" (+10 more lines)
```
(The first line is quoted as a JSON string. Non-ASCII text is printed as
UTF-8; run `[Console]::OutputEncoding = [Text.Encoding]::UTF8` first if the
console shows it garbled.)

**[BS layer-2 check] A: ticks on the slider.** Open `$root\out.3mf` in
Bambu Studio, **Slice plate**. The vertical layer slider shows a custom
G-code tick at layer **13** (height **2.60**), a pause tick at layer **20**
(**4.00**) and a custom G-code tick at layer **50** (**10.00**); hovering a
custom tick shows its text. Right-click the layer 50 tick, **Edit custom
G-code**: the editor shows all eleven lines of the recipe. Press **Cancel**.
The Z +100 / -100 travel adds no layers to the slider.

**[BS layer-2 check] B: the text in the G-code.** Export the plate's G-code
to `$root\plate1.gcode`, then:

```powershell
Select-String -Path "$root\plate1.gcode" -Pattern ";CUSTOM_GCODE" -Context 40,12
```

**Expected:** two matches. Each is preceded, within the context, by its
layer's change block (`; CHANGE_LAYER`, `; Z_HEIGHT: 2.6` and
`; Z_HEIGHT: 10`; if the window doesn't reach it, widen the first number)
and followed directly by the item's text: `M117 layer 13 тест` after the
first, the recipe after the second, and none of that layer's extrusion
before them. The recipe comes out verbatim, except that Bambu Studio's
post-processor may drop the `G1 F600` line when that feedrate is already
in force; `G1 Z100` and `G1 Z-100` must both be there.

**[BS layer-2 check] C: the sliced plate counts the pause.** **Export plate
sliced file** to `$root\sliced.gcode.3mf`, then:

```powershell
Add-Type -AssemblyName System.IO.Compression.FileSystem
function Get-ZipEntryText($zip, $name) {
    $z = [IO.Compression.ZipFile]::OpenRead($zip)
    try { (New-Object IO.StreamReader($z.GetEntry($name).Open())).ReadToEnd() }
    finally { $z.Dispose() }
}
(Get-ZipEntryText "$root\sliced.gcode.3mf" "Metadata/slice_info.config") -split "`n" |
    Select-String "pause"
```

**Expected:** the plate's `pause_count` (or its pause list) counts **2**:
the layer 20 pause and the recipe's `M400 U1`. Record what the file
actually says in `status.md`.

**[BS layer-2 check] D: GUI save round trip.** **Save Project As**
`$root\gui.3mf` without changing anything, then:

```powershell
$a = Get-ZipEntryText "$root\out.3mf" "Metadata/custom_gcode_per_layer.xml"
$b = Get-ZipEntryText "$root\gui.3mf" "Metadata/custom_gcode_per_layer.xml"
Compare-Object ($a -split "`n") ($b -split "`n")
& $cli plate list-pauses "$root\gui.3mf"
```

**Expected:** `Compare-Object` prints nothing, or formatting differences
only. The custom `<layer>` lines carry `type="4"` and the text in both
`extra` and `gcode`. `list-pauses` on the GUI file prints the same as on
`out.3mf`.

**Printer test (hardware, owner).** Only after A to D: print a small object
with the recipe a few layers up. The bed drops 100 mm (on the A1 / A1 mini
the gantry rises), the printer waits, **Resume** brings it back, and the
next layer shows no shift.

[ ] open-and-verify in Bambu Studio -- not yet signed off
[ ] printer test -- not yet run

---

## Step 27: plate pictures and Designer (0.5.0)

Replaces the parts of a project that Bambu Studio has drawn, sets one picture
by hand, and checks what the Bambu Studio window shows.

```powershell
$root = "$env:TEMP\bambu-pictures-signoff"
New-Item -ItemType Directory -Force $root | Out-Null
$stl = ("$pwd\tests\cli\fixtures\stls").Replace('\','/')
$bs  = "C:\Program Files\Bambu Studio\bambu-studio.exe"
Add-Type -AssemblyName System.Drawing
$bmp = New-Object Drawing.Bitmap 512, 512
$g = [Drawing.Graphics]::FromImage($bmp)
$g.Clear([Drawing.Color]::White)
$g.DrawString("TOP", (New-Object Drawing.Font "Arial", 90), [Drawing.Brushes]::Red, 20, 20)
$g.Dispose(); $bmp.Save("$root\mine.png"); $bmp.Dispose()
Set-Content "$root\m.json" @"
{"version":1,"operations":[
  {"op":"plate.rename","from":"Plate 01 test","to":"A"},
  {"op":"plate.add","name":"B"},
  {"op":"object.add","plate":"A","stl":"$stl/cube.stl","name":"cube"},
  {"op":"object.add","plate":"B","stl":"$stl/cone.stl","name":"cone"},
  {"op":"plate.set-thumbnail","plate":"B","file":"mine.png"}
]}
"@
& $cli project apply "$pwd\tests\cli\fixtures\reference.3mf" --manifest "$root\m.json" --output "$root\a.3mf"
& $cli project info set "$root\a.3mf" --title "Cube and cone" --description "Step 27" --designer "Jane & Co"
Start-Process -Wait $bs "--datadir `"$root\data`" --outputdir `"$root`" --export-3mf b.3mf `"$root\a.3mf`""
& $cli project info show "$root\b.3mf"
tar -xf "$root\b.3mf" -C $root Metadata/plate_1.png Metadata/plate_2.png
```

**Expected:** every command succeeds, and `project info show` prints
`designer: Jane & Co`. `$root\Metadata\plate_1.png` is the cube, and
`plate_2.png` is the white picture with a red "TOP" in its **upper left**, the
right way up.

The "TOP" picture can only be checked in the file. The window redraws every
plate's picture for Preview's plate list and again on every save, so it
never shows there. The Project tab needs the title and the description:
without both, it hides the designer too.

**[BS check] A (Designer).** Open `$root\b.3mf`. The Project tab shows "Jane & Co"
under the title "Cube and cone".

[x] signed off 2026-12-18, Bambu Studio on the Mac

**[BS check] B (pictures).** In Preview, the plate list shows the cube on plate
A and the cone on plate B. Close it, then run:

```powershell
& $cli object remove "$root\b.3mf" --name cube --output "$root\c.3mf"
& $cli object add "$root\c.3mf" --plate A --stl "$stl/cylinder.stl" --name cyl
```

Open `$root\c.3mf`. It opens without a warning. In Preview, plate A shows the
cylinder, never the cube. Save it: `Metadata/plate_1.png` in the file is now
the cylinder, and so is the picture in the home screen's recent files.

[x] open-and-verify in Bambu Studio -- signed off 2026-12-18, on the Mac

---

## Step 28: editable text (0.6.0)

Adds a mirrored, turned name and checks that Bambu Studio's own Text tool
leaves it in place. The Text tool is GUI code, so only this step tests it.

```powershell
$root = "$env:USERPROFILE\Documents\bambu-cli-signoff\add-text-0.6.0"
New-Item -ItemType Directory -Force $root | Out-Null
$tmpl = "$pwd\tests\cli\fixtures\local\temp_project_for_bambu_studio.3mf"
$text = '--plate','Plate 01 test','--font','Segoe Script','--thickness','0.8','--name','Name'
& $cli object add-text $tmpl @text --text 'John & Mary' --size 10.83 --rotate 45 --mirror --output "$root\name.3mf"
& $cli object add-text $tmpl @text --text 'John &\nMary' --size 11 --rotate 45 --mirror --output "$root\two-lines.3mf"
& $cli object add-text $tmpl @text --text 'John & Mary' --size 11 --bold --output "$root\bold.3mf"
& $cli object list "$root\name.3mf"
```

**Expected:** every command exits 0; the third prints a `note:` about bold.
The list shows `text="John & Mary" font="Segoe Script" size=10.83`.

**[BS check] A (retype).** Open `name.3mf` and double-click the letters. The
panel shows size 11 (it rounds) and angle 45. Type a longer name, then a
shorter one. Save, close, open again. The text stays centred on the same point,
mirrored, turned 45°, on the bed, in the same font and size.
`object list` on the saved file still says `size=10.83`.

[x] open-and-verify in Bambu Studio -- signed off 2026-12-24, on Windows; the
saved file has size 10.83 (the reopening was looked at in check C)

**[BS check] B (drag and turn).** In the same file, close the panel, drag the
letters a little, double-click them and type again. Then set Angle to 30 and
back to 45. They stay mirrored and keep their size.

[x] open-and-verify in Bambu Studio -- reported OK 2026-12-24, on Windows

**[BS check] C (two lines).** The same as A with `two-lines.3mf`, typing two
lines of different length.

[x] open-and-verify in Bambu Studio -- signed off 2026-12-24, on Windows, with
save and reopen

**[BS check] D (bold).** Open `bold.3mf` and retype it. Note whether the
letters stay bold. If they turn thin, that is the known reset (reference,
"object add-text"), not a new fault; record which font the tool had used last.

[x] open-and-verify in Bambu Studio -- reported OK 2026-12-24, on Windows

---

## Step 29: thinner layers towards the top (0.7.0)

Sets a slope on a box and on a tilted cone. That Bambu Studio slices exactly
the reported layers can be checked without its window; how its Variable Layer
Height panel shows and edits them can't.

```powershell
$root = "$env:USERPROFILE\Documents\bambu-cli-signoff\taper-0.7.0"
New-Item -ItemType Directory -Force $root | Out-Null
$tmpl  = "$pwd\tests\cli\fixtures\local\temp_project_for_bambu_studio.3mf"
$stls  = "$pwd\tests\cli\fixtures\stls"
$plate = '--plate','Plate 01 test'
& $cli object add $tmpl @plate --stl "$stls\cube.stl" --name tower --scale 2,2,3 --translate 128,128,15 --taper-from 20 --output "$root\tower.3mf"
& $cli object add $tmpl @plate --stl "$stls\cone.stl" --name cone --scale 2,2,3 --rotate 30,0,0 --translate 128,128,15 --output "$root\cone.3mf"
& $cli plate drop-to-bed "$root\cone.3mf" @plate
& $cli object set-taper "$root\cone.3mf" --name cone --taper-from 20
& $cli object list "$root\tower.3mf"

$bs = "C:\Program Files\Bambu Studio\bambu-studio.exe"
New-Item -ItemType Directory -Force "$env:TEMP\bambu-taper-signoff\data" | Out-Null   # Bambu Studio doesn't make its folders
foreach ($n in 'tower','cone') {
  New-Item -ItemType Directory -Force "$env:TEMP\bambu-taper-signoff\$n" | Out-Null
  Start-Process -Wait $bs "--datadir `"$env:TEMP\bambu-taper-signoff\data`" --slice 1 --outputdir `"$env:TEMP\bambu-taper-signoff\$n`" --export-3mf out.3mf `"$root\$n.3mf`""
  $z = Select-String -Path "$env:TEMP\bambu-taper-signoff\$n\plate_1.gcode" -Pattern '^; Z_HEIGHT: ([\d.]+)'
  "$n : $($z.Count) layers, top $($z[-1].Matches[0].Groups[1].Value)"
}
```

**Expected:** every command exits 0. The first prints `taper: 172 layers; 0.2 mm
up to z 20, then about 0.0017 mm thinner per layer up to z 30; the last layer is
0.08 mm`, `set-taper` prints 179 layers up to z 30.9808, and the list shows
`layer-heights=0.08-0.2 layers=172`. Sliced: `tower : 172 layers, top 30` and
`cone : 173 layers, top 30.4781`; the tip of the cone is too small to print.

**[BS check] A (the panel shows it).** Open `tower.3mf`, select the box and click
the Variable layer height tool. The curve is straight up to 20 mm and then leans
towards thinner layers up to the top.

[ ] open-and-verify in Bambu Studio

**[BS check] B (the panel edits it).** Drag on the curve, then click Smooth, then
Reset. The curve follows; Reset gives even 0.2 mm layers.

[ ] open-and-verify in Bambu Studio

**[BS check] C (slice, save, reopen).** Open `tower.3mf` again without changing
it and slice. In the preview, with colours by layer height, the layers get
thinner above 20 mm; there are 172. Save under another name, reopen: the curve
is still there.

[ ] open-and-verify in Bambu Studio

---

## Cleanup

```powershell
Remove-Item $out -Force -ErrorAction SilentlyContinue
Remove-Item "$env:TEMP\bambu-m12-signoff" -Recurse -Force -ErrorAction SilentlyContinue
Remove-Item "$env:TEMP\bambu-gcode-signoff" -Recurse -Force -ErrorAction SilentlyContinue
Remove-Item "$env:TEMP\bambu-pause-signoff" -Recurse -Force -ErrorAction SilentlyContinue
Remove-Item "$env:TEMP\bambu-pictures-signoff" -Recurse -Force -ErrorAction SilentlyContinue
Remove-Item "$env:TEMP\bambu-taper-signoff" -Recurse -Force -ErrorAction SilentlyContinue
```

---

## Known limitations

These are parked gaps documented for future maintainers. They are NOT bugs that
block v1 release; they are design constraints with known workarounds.

### M3: the CLI draws no plate pictures

A plate the CLI added or changed has a plain gray picture and none of the
`thumbnail_file`, `thumbnail_no_light_file`, `top_file`, `pick_file` and (on
an added plate) `filament_map_mode` entries that Bambu Studio writes. The
plate slices normally. Bambu Studio draws the pictures and writes the entries
when it saves the project, in its window or from its command line, and
`plate set-thumbnail` stores a picture of your own: see "Plate pictures" in
[3mf-from-stl-guide.md](3mf-from-stl-guide.md#plate-pictures).

### M7: config list shows changed-vs-system, not changed-vs-default

`config list --changed-only` reports keys present in the `different_settings_to_system`
array, which is the set of keys that differ from the system profile -- not keys
that differ from libslic3r factory defaults. This means some "default" values may
appear as changed if the project's system profile differs from factory defaults.
Adding a `--all` flag or a full default-comparison mode was out of scope for v1.

### M7: key nomenclature (line_width vs specific per-feature width keys)

Bambu Studio splits line width into per-feature keys (e.g.
`outer_wall_line_width`, `inner_wall_line_width`, `sparse_infill_line_width`).
Setting `line_width` as a project-level override sets the base value; BS may
override it with per-feature values during slicing. For precise control, use
the specific per-feature key names. The full list is visible in BS's process
settings panel.

### M3/M6: cross-plate stride is bed-width-aware (no manual override needed)

`--count N` placements on plate K use a bed-aware stride
`stride_xy = bed_extent * 1.2` per plate (matching BBS
`PartPlateList::LOGICAL_PART_PLATE_GAP = 1.0/5.0 = 0.2`). On a 256 mm X1C bed plate 2
sits at world X = 307.2 mm; on a 400 mm bed plate 2 sits at 480 mm.
Tested in `tests/cli/test_plate_stride.cpp`.
