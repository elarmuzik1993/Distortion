# State

## Now
- v2.5.0 released 2026-11-25 (notes = CHANGELOG v2.5). CI builds Windows, Linux and macOS
  (`macos-15`, JUCE 7.0.12 patched by `cmake/PatchJuce.cmake`; ad-hoc signed, no Developer ID).
- Unreleased (CHANGELOG): Smooth Tone label, app icon, Randomize NAM / history / Mutate, EQ shapes,
  24-32% less CPU, failed profile loads fixed, bug-report fixes, auto-gain matching the input,
  Decimator polarity fixed, and the gentle drive: normal-mode Distortion Amount is a per-clip dB
  taper with a 0.5-10% fade-in and knob-following Tube / Diode / Bit Crusher curves
  (`Source/DriveTaper.h`, design `docs/plans/2026-12-05-gentle-drive-design.md`). State version 5
  migrates old sessions and presets to the same drive. Owner listened in a DAW and approved it.
- Measurements: `docs/MEASUREMENTS.md` (`DistortionMeasure`, `scripts/compare_saturn.py --sweep`).
- `verify.sh` passes 2026-12-05 (Windows, 7105 assertions). Report backend live since 2026-11-30.

## Next
1. EXTREME next (owner's order: normal mode first, done). Brainstorm into `docs/plans/`: what
   EXTREME and a new EXTREME 2x each do beyond more push (crush, fold, tamer off?), how 2x is
   switched, and which measured gaps go in: aliasing (ADAA / 8x: Brutal Fuzz, Diode, Tape), Tube's
   3rd-led harmonics, Saturn's Warm low-end tilt. EXTREME still uses `legacyDrive` and `Voicing{}`.
2. Owner: should migrated Bit Crusher sessions keep 32 steps (an old 50% now gets ~2 more bits)?
   Deferred minors: tamer ignores a per-sample LFO; Clean Boost steps 6 dB at 0.5% (auto-gain
   off); migrated LFO swing / post Shape move; `DriveTaper::voicing()` unused by the processor.
3. Owner: in a host, Report a Bug (Send off until you type) and Randomize (back / forward,
   Mutate; should a preset reset history?).
4. Owner, Mac: land local `feat/bench-harness` (`gh auth refresh -h github.com -s workflow`, rebase
   on `main` keeping its STATE.md, verify, PR; commit CI `bench-instructions` as the baseline JSON).
5. Owner: `Backend` health run (2026-12-07), delete `setup-test` rows; Release host pass; website.

## Decisions
- Sound (owner): normal mode gentle like Saturn 2; EXTREME lo-fi grit; new EXTREME 2x; keep all features.
- Gentle drive keeps the sound bit-exact at rest: goldens unchanged by ramps; Bit Crusher's steps
  are cached exactly (a table moved quantiser edges). NAM profiles keep the full tamer.
- JUCE stays 7.0.12 with a fetch-time patch (JUCE 8's terms differ; GPL v3). No Developer ID (cost).
- Merge once all three builds pass (manual dispatch is refused, 403: merge `main` in and push).
  Releases: bump CMake + `installer/Distortion.iss`, add a CHANGELOG section (never edit a
  shipped one), merge, `git push origin refs/tags/vX.Y.Z`.

## Known issues
- Mac: `../JUCE` is JUCE 9.0.6, taken silently; configure with `-DJUCE_PATH=$PWD/build/_juce/JUCE`
  and re-seal (`codesign --force --deep --sign -`). Windows: pedalboard only in
  `../Model-51-X/local/compare/.venv`. `docs/Architecture Contract.md` is git-ignored (local only).
- Debug `PluginProcessor` is near the 1 MB stack in NAM tests (3 KB more overflowed, 0xC00000FD).
- Crossing 0.4 -> 0.5% swaps bypass for cleared filters (possible click, older than the taper).
- `verify.sh` never runs the editor. A session saved after a failed load names the failed file.
  Decimator's fold drops its fundamental up to 12 dB at hot input. Host bypass freezes the island.
