# Gentle Drive Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** In normal mode (EXTREME off), Distortion Amount builds up from clean to today's maximum
like Saturn 2: a per-clip dB taper, a 10% dry-to-wet fade-in, and curve fixes for Tube, Diode and
Bit Crusher, with old sessions and presets keeping their drive.

**Architecture:** All mapping lives in a pure header, `Source/DriveTaper.h` (constants in
`DSPConstants`, functions in `namespace DriveTaper`), tested on its own. The processor asks it for
the drive, the makeup, the wet share and a `DriveTaper::Voicing` (curve settings) and passes the
voicing into `applyStudioDistortion`, whose default voicing is today's exact curves. EXTREME
always gets today's mapping and the default voicing. `migrateState` (state version 5) converts old
knob positions; the factory presets are rewritten with the same conversion.

**Tech Stack:** C++17, JUCE 7.0.12, JUCE UnitTest (`DistortionTests`), CMake + Ninja (MSVC on
Windows), Python + pedalboard for the Saturn comparison.

**Spec:** `docs/plans/2026-12-05-gentle-drive-design.md`

## Global Constraints

- Branch `feat/gentle-drive` (off `feat/measure-harness`). Commits: no AI attribution; show
  `git diff` before each commit.
- No allocation, locks or `std::pow`-per-sample regressions in `processBlock`; the new functions are
  `noexcept` and allocation-free.
- `DRIVE_TOP_DB = 20 log10(4) = 12.0411998 dB` (today's 100%); floors (dB at 0%), by clip type
  0..6 (Brutal Fuzz, Tube, Bit Crusher, Tape, Transformer, Diode, Decimator):
  `-6, -6, 0, -6, -18, -18, -12`.
- Fade: `smoothstep((amount - 0.5) / 9.5)`, 0 at 0.5%, 1 at 10%. True bypass stays below 0.5%.
- Bit Crusher steps `32 * 2^(7 * (1 - amount/100))`; Diode dead zone 0.05, depth `0.3 * amount/100`.
- EXTREME: `1 + amount/100 * 3` times the push, default (legacy) voicing, wet share 1. The NAM
  profile drive curve is not touched.
- State version 4 -> 5. Migration skips EXTREME states, states naming a NAM profile, and
  amounts below 0.5; the result is at least 10.
- Definition of done: `bash scripts/verify.sh` passes, on its own line.
- Build and run tests (Windows: run inside a `vcvars64.bat` environment, e.g. a batch file that
  calls `"C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat"`
  first): `cmake --build build --target DistortionTests` then
  `build/DistortionTests_artefacts/Debug/DistortionTests "<test name>"`.

## Review Focus

- The LFO on Distortion Amount sweeping through 0.5-10%: the fade and voicing follow per sample,
  so no click (test in Task 3).
- EXTREME toggled at a mid knob position: drive mapping and curves switch together, output stays
  finite with no click beyond today's (test in Task 3).
- An old session with a NAM profile: Distortion Amount unchanged (test in Task 4).
- An old Bit Crusher session at 0.5-5.8%: lands at exactly 10%, never inside the fade (test in
  Task 4).
- A fresh instance (default 20%, Brutal Fuzz): gentle but audible, THD at -18 dBFS between 0.5%
  and 3% (test in Task 3).

---

### Task 1: `DriveTaper.h`, the mapping as a pure header

**Files:**
- Create: `Source/DriveTaper.h`
- Modify: `CMakeLists.txt` (add `Source/DriveTaper.h` after `Source/ShapeFilter.h`, line ~160)
- Test: `Source/Tests/DistortionTests.h` (class `DriveTaperTests`, registered last in
  `registerAllTests()`), `Source/Tests/DistortionTests.cpp` (its `runTest`, before `#endif`)

**Interfaces:**
- Produces (all `inline ... noexcept`, `amount` in % 0..100, `clipType` 0..6, out-of-range
  clip types use floor 0):
  - `DSPConstants::DRIVE_TOP_DB`, `DSPConstants::DRIVE_FLOOR_DB[7]`,
    `DSPConstants::DRIVE_BYPASS_BELOW` (0.5f), `DSPConstants::DRIVE_FADE_END` (10.0f),
    `DSPConstants::BIT_CRUSH_STEPS` (32.0f), `DSPConstants::BIT_CRUSH_EXTRA_OCTAVES` (7.0f),
    `DSPConstants::DIODE_DEAD_ZONE` (0.05f), `DSPConstants::DIODE_DEAD_ZONE_DEPTH` (0.3f)
  - `float DriveTaper::legacyDrive(float amount)` — `1 + amount/100 * 3`
  - `float DriveTaper::drive(float amount, int clipType)` — normal-mode drive (linear gain)
  - `float DriveTaper::makeup(float drive)` — `1 / min(drive, 1)`
  - `float DriveTaper::wet(float amount)` — the fade, clamped 0..1
  - `float DriveTaper::bitCrushSteps(float amount)`, `float DriveTaper::diodeDepth(float amount)`
  - `struct DriveTaper::Voicing { bool gentle = false; float bitSteps = 32.0f; float diodeDepth = 0.3f; };`
    (default = today's curves)
  - `Voicing DriveTaper::voicing(float amount, bool extreme)` — `{}` when `extreme`, else
    `{ true, bitCrushSteps(amount), diodeDepth(amount) }`
  - `float DriveTaper::migrateAmount(float oldAmount, int clipType)` — the design's formula,
    `max(result, DRIVE_FADE_END)`; returns `oldAmount` unchanged below `DRIVE_BYPASS_BELOW`

- [ ] **Step 1: Write the failing tests** (`DriveTaperTests`, name "Drive Taper",
  `TestCategories::DSP`), one `beginTest` each:
  - "Top is today's 100%": for c in 0..6, `drive(100, c)` within 1e-4 of 4.0;
    `legacyDrive(0) == 1`, `legacyDrive(100)` within 1e-6 of 4.
  - "Floor per clip": `20 log10(drive(0, c))` within 1e-3 of `DRIVE_FLOOR_DB[c]`.
  - "Monotonic": for each c, `drive(a + 0.5, c) > drive(a, c)` for a = 0, 0.5, ..., 99.5.
  - "Makeup": `makeup(0.25f) == 4`, `makeup(1) == 1`, `makeup(2) == 1`.
  - "Fade": `wet(0) == 0`, `wet(0.5) == 0`, `wet(5.25)` within 1e-6 of 0.5, `wet(10) == 1`,
    `wet(50) == 1`.
  - "Curve settings follow the knob": `bitCrushSteps(0)` within 1e-2 of 4096,
    `bitCrushSteps(100) == 32`; `diodeDepth(0) == 0`, `diodeDepth(100)` within 1e-6 of 0.3.
  - "EXTREME gets today's voicing": `voicing(50, true)` equals `Voicing{}` field by field;
    `voicing(50, false)` is `{ true, bitCrushSteps(50), diodeDepth(50) }`.
  - "Migration keeps the drive": for c in 0..6 and old in {0.5, 2, 6, 20, 50, 85, 100}: let
    `n = migrateAmount(old, c)`; `n >= 10`; if `n > 10.0001`, `20 log10(drive(n, c))` within
    0.01 dB of `20 log10(legacyDrive(old))`; else `c == 2` and `old < 5.9` and
    `drive(n, c) >= legacyDrive(old)`. `migrateAmount(0.3f, c) == 0.3f`;
    `migrateAmount(100, c)` within 1e-3 of 100.

- [ ] **Step 2: Run to verify it fails**

  Run: `cmake --build build --target DistortionTests`
  Expected: compile error, `DriveTaper.h` not found.

- [ ] **Step 3: Implement `Source/DriveTaper.h`** following `ShapeFilter.h`'s layout
  (`#pragma once`, `<JuceHeader.h>`, `<cmath>`, a `namespace DSPConstants { ... }` block, then the
  functions). `drive` uses `juce::Decibels::decibelsToGain(F + (DRIVE_TOP_DB - F) * amount / 100)`.

- [ ] **Step 4: Run to verify it passes**

  Run: `build/DistortionTests_artefacts/Debug/DistortionTests "Drive Taper"`
  Expected: all Drive Taper tests pass, 0 failures.

- [ ] **Step 5: Commit** — `feat: drive taper mapping as a pure header`

### Task 2: Curve fixes behind `Voicing`

**Files:**
- Modify: `Source/PluginProcessor.h:823` (declaration), `Source/PluginProcessor.cpp:326-538`
  (`applyStudioDistortion`: Brutal Fuzz noise, Tube negative half, Bit Crusher steps, Diode dead
  zone)
- Test: `Source/Tests/DistortionTests.h/.cpp`, new class `GentleCurveTests` ("Gentle Curves",
  `TestCategories::DSP`), registered after `DriveTaperTests`

**Interfaces:**
- Consumes: `DriveTaper::Voicing` (Task 1).
- Produces: `float applyStudioDistortion(float x, float gain, float drive, int clipType,
  float harmonicScale, int channel = 0, const DriveTaper::Voicing& voicing = {});`
  With the default voicing every clip type returns exactly what it returns today.

- [ ] **Step 1: Write the failing tests** (call `applyStudioDistortion` on a fresh
  `PluginProcessor`, gain 1, harmonicScale 1, channel 0):
  - "Tube is symmetric at zero when gentle": `a = 1e-3`, drive 1. With
    `Voicing{ true, 32, 0.3f }`, `out(a) / -out(-a)` within 0.02 of 1.0. With `Voicing{}`, the
    ratio is > 1.2 (today's 1.36 / 1.08), proving the test can tell them apart.
  - "Diode dead zone is continuous when gentle": drive 1, `Voicing{ true, 32, 0.3f }`, x from 0
    to 0.1 in steps of 1e-5: every `|out(x + 1e-5) - out(x)| < 1e-3`. The same sweep with
    `Voicing{}` has a step > 5e-3 (today's jump at |y| = 0.05).
  - "Diode depth 0 is linear near zero": `Voicing{ true, 32, 0.0f }`, drive 1:
    `out(1e-3) / 1e-3` within 1% of `out(1e-2) / 1e-2`.
  - "Bit Crusher depth follows the voicing": drive 1, input ramp -0.1..0.1 in 2001 steps, count
    distinct outputs: > 500 with `Voicing{ true, 4096, 0.3f }`, <= 12 with `Voicing{}`.

- [ ] **Step 2: Run to verify it fails**

  Run: `cmake --build build --target DistortionTests`
  Expected: compile error, no `applyStudioDistortion` overload taking a `Voicing`.

- [ ] **Step 3: Implement.** Add the parameter; inside the clip types, when `voicing.gentle`:
  - Tube negative half: `tanh(y * 1.6f * posClipThreshold / 0.9f) * 0.9f`.
  - Bit Crusher: `maxValue = voicing.bitSteps` (else 32).
  - Diode: `d = voicing.diodeDepth`, `dz = DIODE_DEAD_ZONE`;
    `y = |y| < dz ? y * (1 - d) : y - copysign(dz, y) * d` (else today's step).
  - Brutal Fuzz noise (always, gentle or not): multiply `noiseAmount` by `std::min(drive, 1.0f)`.
    Today's drive is never below 1, so this changes nothing until Task 3 lowers it.

- [ ] **Step 4: Run to verify it passes, and that nothing else moved**

  Run: `build/DistortionTests_artefacts/Debug/DistortionTests "Gentle Curves"` then
  `build/DistortionTests_artefacts/Debug/DistortionTests Golden`
  Expected: Gentle Curves passes; Golden passes unchanged (nothing calls the new voicing yet).

- [ ] **Step 5: Commit** — `feat: gentle Tube, Diode and Bit Crusher curves behind a voicing`

### Task 3: Wire the taper into the processor

**Files:**
- Modify: `Source/PluginProcessor.cpp`
  - `prepareToPlay` ~line 775: `driveRamp.reset(...)`
  - `processBlock` ~line 1689: block drive from the modulated amount
  - `applyDistortionStage` ~line 3069: bypass threshold, voicing, makeup, wet share
  - `advanceSampleControls` ~line 3124: LFO per-sample drive
- Test: new class `GentleDriveTests` ("Gentle Drive", `TestCategories::DSP`) after `GentleCurveTests`
- Regenerate: `Resources/TestAudio/golden_*_44100.wav` for the cases that change (see Step 6)

**Interfaces:**
- Consumes: everything in Task 1; `applyStudioDistortion(..., voicing)` from Task 2.
- Produces: nothing new for later tasks.

The drive is `extreme ? DriveTaper::legacyDrive(amount) : DriveTaper::drive(amount, clipType)`,
then the existing `EXTREME_DRIVE_MULT` multiply. It is used at all three sites (prepare, block,
LFO per sample; prepare reads the clip type and EXTREME params). Replace the `< 1.0f -> 1.0f`
validation at ~1692 with `<= 0 or non-finite -> 1.0f`. In `applyDistortionStage`: bypass below
`DRIVE_BYPASS_BELOW`; `voicing = DriveTaper::voicing(sampleDistortionParam, pb_extremeEnabled)`;
`distorted *= DriveTaper::makeup(sampleDrive)`; wet share
`sampleMixAmount * (pb_extremeEnabled ? 1 : DriveTaper::wet(sampleDistortionParam))`.

- [ ] **Step 1: Write the failing tests.** Add a helper, modelled on `ClipPolarityTests`'
  `fundamentalGain` (`DistortionTests.cpp` ~10793), that returns the `measure::ToneAnalysis` of a
  ~1 kHz coherent sine (`measure::coherentBin(1000.0, 44100, 16384)`, 512-sample blocks, 0.5 s
  warm-up) for (clip, amount, levelDbfs, autoGain, extreme). Pin `subGuardFreq` 0, `distMix` 100,
  `globalMix` 100, `shape` 0, `compEnabled` 0. Tests:
  - "Clean at the bottom, gentle at 10%": per clip, -18 dBFS: `thdPercent(0.5) < 0.1`,
    `thdPercent(10) < 1.5`, except Bit Crusher `< 3.0` (floor 0 dB; the spike measured 2.5).
  - "Never runs backwards": per clip, -18 dBFS, knobs {0.5, 2, 5, 10, 20, 30, 50, 70, 100}:
    each THD >= 0.8 x the previous - 0.05.
  - "100% is today's": per clip, -18 dBFS, `thdPercent(100)` within 1.0 of today's
    {23.5, 7.3, 16.5, 10.1, 15.0, 20.5, 31.8} (`docs/MEASUREMENTS.md`, measured the same way).
  - "Tube cleans up when quiet": Tube, -30 dBFS, 10%: `thdPercent < 0.5`.
  - "No cliff with auto-gain off": per clip, -18 dBFS, `rmsDbfs(0.5) - rmsDbfs(0.4)` within ±0.1;
    knob steps of 0.25 from 0.5 to 12, then 2 to 100: no step moves `rmsDbfs` by more than 1.0 dB.
  - "A fresh instance is gentle": Brutal Fuzz, 20%, -18 dBFS: `0.5 < thdPercent < 3`.
  - "LFO through the fade does not click": Brutal Fuzz, amount 6, `lfoEnabled` 1,
    `lfoDestination` 0, `lfoDepth` 10 (±5 knob units: 1..11%, across the whole fade but never
    into true bypass), `lfoRate` 2 Hz, 100 Hz sine at -18 dBFS, 2 s: every
    sample-to-sample output step < 0.05 (the clean sine's own step is ~0.002).
  - "EXTREME toggled at 30% stays finite": Tube, 30%, 100 Hz sine at -18 dBFS, toggle
    `extremeEnabled` every 0.25 s for 2 s: all output finite, every step < 0.25.

- [ ] **Step 2: Run to verify it fails**

  Run: `build/DistortionTests_artefacts/Debug/DistortionTests "Gentle Drive"`
  Expected: FAIL (THD at 0.5% is several % today; Tube at -30 dBFS ~4.9%).

- [ ] **Step 3: Implement the wiring described above.**

- [ ] **Step 4: Run to verify it passes**

  Run: `build/DistortionTests_artefacts/Debug/DistortionTests "Gentle Drive"`
  Expected: all pass.

- [ ] **Step 5: Run the whole suite**

  Run: `build/DistortionTests_artefacts/Debug/DistortionTests`
  Expected: failures only in Golden (normal-mode cases) and in tests that pinned today's
  normal-mode drive (amount-to-THD or amount-to-level expectations). For each of those, update the
  expectation to the new taper only if the design says the new behaviour is intended; otherwise
  it is a bug. Name every changed test in the commit message.

- [ ] **Step 6: Regenerate the changed goldens**

  Run: `DISTORTION_GOLDEN_GENERATE=1 build/DistortionTests_artefacts/Debug/DistortionTests Golden`,
  then `git checkout -- Resources/TestAudio/golden_extreme_44100.wav Resources/TestAudio/golden_bypass_44100.wav`
  and any other file whose diff is rounding only, then run `DistortionTests Golden` again.
  Expected: PASS; `golden_extreme` and `golden_bypass` pass without being regenerated (EXTREME
  and bypass are unchanged).

- [ ] **Step 7: Commit** — `feat: Distortion Amount builds up gently in normal mode`, listing
  the regenerated goldens and why.

### Task 4: Old sessions and factory presets keep their drive

**Files:**
- Modify: `Source/PluginProcessor.h:281` (`currentStateVersion = 5`),
  `Source/PluginProcessor.cpp:2307` (`migrateState`, the `loadedVersion < 5` step),
  `Source/FactoryPresets.h:79-159` (amounts)
- Test: `GentleDriveTests` (new `beginTest`s), using a state-building lambda like `olderState`
  (`DistortionTests.cpp` ~10262): save from a source processor, set `stateVersion` to 4, restore
  into a fresh one.

**Interfaces:**
- Consumes: `DriveTaper::migrateAmount` (Task 1); `PluginProcessor::profilePathAttribute`.

- [ ] **Step 1: Write the failing tests:**
  - "A version-4 session keeps its drive": for c in 0..6, amount 50, EXTREME off: after restore,
    `distortionAmount` within 0.05 of `DriveTaper::migrateAmount(50, c)`.
  - "A version-4 EXTREME session keeps its amount": Decimator, 90, EXTREME on -> 90.
  - "A version-4 session with a NAM profile keeps its amount": Tube, 40, and the saved XML's
    `profilePathAttribute` set to `"C:/x.nam"` -> 40. (The restore may try to load the missing
    file; that is fine.)
  - "A version-4 Bit Crusher session at 2% lands at 10%": -> 10.
  - "A version-5 session is not migrated twice": save a migrated one again, restore -> same value.
  - "Factory presets keep their drive": for each preset in `FactoryPresets::all()` with
    `extremeEnabled` 0 other than "Default", `DriveTaper::drive(amount, clip)` within 0.01 dB of
    `legacyDrive(old)`, where the old amounts are the table in Step 3 (copied into the test).

- [ ] **Step 2: Run to verify it fails**

  Run: `build/DistortionTests_artefacts/Debug/DistortionTests "Gentle Drive"`
  Expected: the migration and preset tests FAIL.

- [ ] **Step 3: Implement.** The `loadedVersion < 5` step: if `xmlState` has a non-empty
  `profilePathAttribute`, or `extremeEnabled` > 0.5, do nothing; else set `distortionAmount`
  (`setValueNotifyingHost(convertTo0to1(...))`) to `migrateAmount(current, clipType)`. Bump
  `currentStateVersion` to 5 and update its comment. Presets: keep "Default" (shares the baseline,
  20%, the parameter default) and "EXTREME"; set the others (one decimal):

  | Preset | Clip | Old | New |
  |---|---|---|---|
  | Warm Tube | 1 | 30 | 64.2 |
  | Hard Clip | 0 | 70 | 87.7 |
  | Soft Saturation | 3 | 20 | 55.9 |
  | 808 Safe | 3 | 60 | 82.8 |
  | Parallel Grit | 5 | 85 | 96.5 |
  | Vocal Warmth | 1 | 25 | 60.2 |
  | Bass Driver | 4 | 45 | 84.6 |
  | Lo-Fi Crush | 2 | 55 | 70.3 |
  | Transformer Glue | 4 | 35 | 80.7 |
  | Drum Smash | 0 | 75 | 90.0 |
  | Vintage Tape | 3 | 30 | 64.2 |
  | Diode Bite | 5 | 55 | 88.1 |
  | Tremolo Drive | 1 | 40 | 71.2 |
  | Screamer | 1 | 25 | 60.2 |

- [ ] **Step 4: Run to verify it passes, plus the state and preset suites**

  Run: `build/DistortionTests_artefacts/Debug/DistortionTests` (whole suite)
  Expected: 0 failures. Existing state-version tests that expect `currentStateVersion` read it from
  the constant; any that hard-code 4 are updated to 5.

- [ ] **Step 5: Commit** — `feat: old sessions and factory presets keep their drive`

### Task 5: Measure, compare with Saturn, document

**Files:**
- Modify: `scripts/compare_saturn.py` (a `--sweep` mode), `docs/MEASUREMENTS.md`,
  `docs/USER_GUIDE.md:34`, `AGENTS.md` (signal chain step 5), `CHANGELOG.md` (Unreleased),
  `.agents/STATE.md` is left to the hand-off
- Create: `docs/measurements/knob_sweep.csv`, `docs/measurements/saturn2_knob.csv`

- [ ] **Step 1: Add `--sweep` to `compare_saturn.py`.** Knob positions
  `0, 0.5, 1, 2, 3, 5, 7.5, 10, 15, 20, 25, 30, 40, 50, 60, 70, 80, 90, 100`, levels -24/-18/-12/-6
  dBFS, 1 kHz: every Sledge clip type (Sub Guard off, auto-gain on, as `set_sledge`) and every
  Saturn style in `PAIRS` (as `set_saturn`). Writes `knob_sweep.csv` and `saturn2_knob.csv`
  (`type,knob,level_dbfs,thd_pct,gain_db,h2_dbc,h3_dbc`) and a `sweep.md` table: THD at -18 dBFS by
  knob, each Sledge type under its Saturn pair. With knob 50 on two clip types giving near-equal
  THD now, `load_sledge`'s check uses knob 100.

- [ ] **Step 2: Build Release and run it**

  Run: `cmake --build build-rel --target Distortion_VST3` then
  `python scripts/compare_saturn.py --out build-rel/saturn_sweep --sweep` (Windows: pedalboard is in
  `../Model-51-X/local/compare/.venv/Scripts/python.exe`).
  Expected: Sledge's THD at -18 dBFS within ±0.3% of the spike's for Brutal Fuzz 0.0 / 0.8 / 1.8 /
  8.7 / 23.5 and Tube 0.0 / 0.4 / 0.6 / 1.3 / 7.8 at 0.5 / 10 / 30 / 50 / 100. Copy both CSVs to
  `docs/measurements/`.

- [ ] **Step 3: Re-run the drive measurement**

  Run: `cmake --build build-rel --target DistortionMeasure` then
  `build-rel/DistortionMeasure_artefacts/Release/DistortionMeasure --test drive --autogain off --out build-rel/measure_gentle`
  Expected: THD at 0.5% is under 0.1% for every type, and the 0.4 -> 0.5% level jump is under 0.1 dB.

- [ ] **Step 4: Document.**
  - `docs/MEASUREMENTS.md`: a "Gentle drive (fixed)" subsection under "Drive curve" with the new
    THD-by-knob table against Saturn's, the method (the `--sweep` command), and the remaining
    gaps (Tube still 3rd-led at mid knob, auto-gain-off level rising across the fade). Mark the
    cliff, "Tube does not respond" and "Bit Crusher runs backwards" bullets as fixed. Update
    `## Next`.
  - `docs/USER_GUIDE.md:34`: Distortion Amount starts clean, the first 10% fades the distortion in
    and it builds up from there; EXTREME pushes today's full range.
  - `AGENTS.md`, signal chain step 5: one sentence on the taper (`DriveTaper.h`: per-clip dB taper
    to today's 100%, 10% fade-in, gentle voicing; EXTREME keeps `1 + amount/100 * 3`), and add
    "Drive Taper" and "Gentle Drive" to the test categories line.
  - `CHANGELOG.md` Unreleased, Audio: "Distortion Amount now builds up gently", in the file's
    plain-language style: what a user hears, that old sessions and presets keep their drive,
    that EXTREME is unchanged, and that host automation in old projects plays through the new
    range.

- [ ] **Step 5: Verify**

  Run: `bash scripts/verify.sh`
  Expected: exit 0, all tests pass.

- [ ] **Step 6: Commit** — `docs: measure the gentle drive against Saturn 2`
