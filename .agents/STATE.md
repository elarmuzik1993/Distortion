# State

## Now
- v2.5.0 released 2026-11-25 (tag `v2.5.0`, notes = CHANGELOG v2.5). CI builds Windows, Linux and
  macOS (`macos-15`, JUCE 7.0.12 patched by `cmake/PatchJuce.cmake`; ad-hoc signed, no Developer ID).
- Unreleased (CHANGELOG): Smooth Tone label, app icon, Randomize picks NAM profiles, history and
  Mutate, EQ shapes, 24-32% less CPU (bit-identical), failed profile loads fixed, the bug-report
  fixes (16 KB fit, 400 / 413 dropped, auto report at the first bad block, Sending / Sent / Saved),
  and auto-gain matching the input level (its reference precedes the transient tamer, so hot input
  no longer drops 3-5 dB when drive passes 0.5%; goldens regenerated for it).
- `DistortionMeasure` measures Sledge directly (aliasing, drive curve; `docs/MEASUREMENTS.md`,
  CSVs in `docs/measurements/`). The analysis (`Source/Tools/Measure.h`) is plugin-independent.
- `verify.sh` passes 2026-12-05 (Windows). Report backend (`supabase/`) live since 2026-11-30.

## Next
1. Owner: listen to the auto-gain change (drums / bass peaking over -12 dBFS), then merge
   `feat/measure-harness` (rebased on `main` 2026-12-05).
2. Owner, in a host: open Report a Bug; Send stays off until you type, then shows Sending..., then
   Sent or "saved for the next launch"; closing the plugin window closes it.
3. Owner, local (Saturn 2 runs on the Mac only): a host tool on `Measure.h` that loads any
   VST3/AU by path and sets params by name; match drive by THD at 1 kHz, not knob position; add
   per-harmonic levels to `ToneAnalysis`. Check it on Sledge's own VST3 against `DistortionMeasure`.
4. Decide from `docs/MEASUREMENTS.md`: a gentler drive taper (0.5% already distorts, +6..16 dB with
   auto-gain off); ADAA or 8x for Brutal Fuzz / Diode / Tape (audible aliasing at 4x).
5. Owner: click the Randomize strip in a host (back / forward, Mutate, profile reload on back, a
   failed load). Decide if loading a preset should start a fresh history.
6. Owner, Mac: land local `feat/bench-harness` (`gh auth refresh -h github.com -s workflow`, rebase
   on `main` keeping its STATE.md, verify, PR; commit CI `bench-instructions` as the baseline JSON).
7. Owner: `Backend` health run (2026-12-07 07:17 UTC), delete `setup-test` rows; listening (CLIP /
   NAM flip, EXTREME +9 dB, EQ end dots, Sub Guard 100-150 Hz); Release host pass (upgrades, Logic
   AU, ASIO); website: GPL source, checksums, the guide.

## Decisions
- v2.5.0 shipped before the owner's checks (owner, 2026-11-25). No Apple Developer ID (cost).
- JUCE stays 7.0.12 with a fetch-time patch, not JUCE 8 (different licence terms; GPL v3).
- Merge once all three builds pass. Manual dispatch is refused (403): merge `main` in and push.
- Releases: bump CMake + `installer/Distortion.iss`, add a CHANGELOG section (never edit a shipped
  one), merge, `git push origin refs/tags/vX.Y.Z`; the section heads the release notes.

## Known issues
- Local Mac builds: `../JUCE` is JUCE 9.0.6 and CMake takes it silently; configure with
  `-DJUCE_PATH=$PWD/build/_juce/JUCE`. Re-seal before installing: `codesign --force --deep --sign -`.
- `verify.sh` compiles the editor but never runs it; the Report a Bug dialog was never rendered.
- A session saved after a failed load names the failed file (`status.path`), not the profile playing.
- Backend: locks untested in parallel; a failed alert waits for the next report; one lost mid-send.
- Decimator loses up to 2.8 dB at high drive on hot input (unexplained). No test proves a
  re-enabled profile starts from rest. NAM A2 tests use the v0.7.0 container only.
- EQ refit ~97 µs per block while a dot moves; 36 dB jumps ring ~8.6 dB. Legacy switch may click.
- Host bypass freezes the island, delay lines and Sub Guard splitter. Installer upgrade waits 5 s.
