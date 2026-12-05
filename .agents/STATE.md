# State

## Now
- v2.5.0 released 2026-11-25 (tag `v2.5.0`, notes = CHANGELOG v2.5). CI builds Windows, Linux and
  macOS (`macos-15`, JUCE 7.0.12 patched by `cmake/PatchJuce.cmake`; ad-hoc signed, no Developer ID).
- Unreleased (CHANGELOG): Smooth Tone label, app icon, Randomize NAM / history / Mutate, EQ shapes,
  24-32% less CPU, failed profile loads fixed, bug-report fixes, and auto-gain matching the input
  (reference before the tamer: hot input no longer drops 3-5 dB at drive 0.5%; goldens regenerated).
- Measurements (`docs/MEASUREMENTS.md`): `DistortionMeasure` (aliasing, drive curve) and
  `scripts/compare_saturn.py` (vs Saturn 2 on guitar DI, drive matched by THD; Windows PC).
- `verify.sh` passes 2026-12-05 (Windows). Report backend (`supabase/`) live since 2026-11-30.

## Next
1. Measure the low end: tones at 40, 50, 60, 80, 100, 125, 160, 200, 250 Hz, `DistortionMeasure
   --test drive --freq <Hz>` (Release), Sub Guard off and `--subguard 60/100/150`; then vs Saturn
   (give `compare_saturn.py` a `--freqs` option). Write it up in `docs/MEASUREMENTS.md`.
2. Owner: listen to the auto-gain change (drums / bass over -12 dBFS), then merge the branch.
3. Owner, in a host: Report a Bug: Send off until you type; Sending..., then Sent or "saved".
4. Owner: listen to the Saturn renders (`build-rel/saturn_compare/audio/`); decide from
   `docs/MEASUREMENTS.md`: Tube's 2nd harmonic, the tamer vs touch, a gentler drive taper, ADAA or
   8x for Brutal Fuzz / Diode / Tape (Saturn aliases 10-30 dB less). Bass DI vs Saturn not run.
5. Owner: try Randomize in a host (back / forward, Mutate, failed load); should a preset reset history?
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
