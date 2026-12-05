# State

## Now
- v2.5.0 released 2026-11-25 (notes = CHANGELOG v2.5). CI builds Windows, Linux and macOS
  (`macos-15`, JUCE 7.0.12 patched by `cmake/PatchJuce.cmake`; ad-hoc signed, no Developer ID).
- Unreleased (CHANGELOG): Smooth Tone label, app icon, Randomize NAM / history / Mutate, EQ shapes,
  24-32% less CPU, failed profile loads fixed, bug-report fixes, auto-gain matching the input,
  Decimator polarity fixed (Sub Guard and the mixes no longer cancel it).
- Measurements (`docs/MEASUREMENTS.md`): `DistortionMeasure` (aliasing, drive curve, low end /
  Sub Guard) and `scripts/compare_saturn.py` (vs Saturn 2: guitar DI, `--freqs` low tones).
- `verify.sh` passes 2026-12-05 (Windows). Report backend (`supabase/`) live since 2026-11-30.

## Next
1. Finish the "as polished as Saturn 2, still unique" brainstorm (direction in Decisions) into a
   design doc in `docs/plans/`, then a plan. Open: what EXTREME and EXTREME 2x each do beyond more
   push (crush, fold, tamer off?) and how 2x is switched; whether old sessions keep today's drive
   taper (`migrateState`, as `legacyFilter` did); which measured gaps go in: the 0.5% cliff,
   aliasing (ADAA / 8x: Brutal Fuzz, Diode, Tape), the tamer flattening touch, Tube's 3rd-led
   harmonics, Saturn's Warm low-end tilt. The cliff's root: the knob spans only 12 dB
   (`drive = 1 + amount/100 * 3`, `advanceSampleControls`) on fixed per-clip pre-gains.
2. Owner: listen to the auto-gain change (input over -12 dBFS) and the Decimator fix (Sub Guard
   on, a Mix below 100%, the EXTREME preset), then merge the branch.
3. Owner, in a host: Report a Bug (Send off until you type; Sending..., then Sent or "saved");
   Randomize (back / forward, Mutate, failed load; should a preset reset history?).
4. Owner: listen to the Saturn renders (`build-rel/saturn_compare/audio/`), feeding step 1.
5. Owner, Mac: land local `feat/bench-harness` (`gh auth refresh -h github.com -s workflow`, rebase
   on `main` keeping its STATE.md, verify, PR; commit CI `bench-instructions` as the baseline JSON).
6. Owner: `Backend` health run (2026-12-07 07:17 UTC), delete `setup-test` rows; Release host pass
   (upgrades, Logic AU, ASIO); website: GPL source, checksums, the guide.

## Decisions
- Sound (owner, 2026-12-05): normal mode polished, saturation building gently as Distortion
  Amount turns (like Saturn 2); EXTREME is grit / lo-fi / crushed, plus a new EXTREME 2x for
  proper damage. Every current feature stays.
- JUCE stays 7.0.12 with a fetch-time patch (JUCE 8's terms differ; GPL v3). No Developer ID (cost).
- Merge once all three builds pass. Manual dispatch is refused (403): merge `main` in and push.
- Releases: bump CMake + `installer/Distortion.iss`, add a CHANGELOG section (never edit a shipped
  one), merge, `git push origin refs/tags/vX.Y.Z`; the section heads the release notes.

## Known issues
- Mac: `../JUCE` is JUCE 9.0.6 and CMake takes it silently; configure with
  `-DJUCE_PATH=$PWD/build/_juce/JUCE`. Re-seal before installing: `codesign --force --deep --sign -`.
- Windows: pedalboard is only in `../Model-51-X/local/compare/.venv` (its `Scripts/python.exe`).
- `verify.sh` never runs the editor; the Report a Bug dialog was never rendered.
- A session saved after a failed load names the failed file (`status.path`), not the one playing.
- Backend: locks untested in parallel; a failed alert waits for the next report; one lost mid-send.
- Decimator's fold drops its fundamental up to 12 dB at hot input / high drive. No test proves a
  re-enabled profile starts from rest. NAM A2 tests use the v0.7.0 container only.
- EQ refit ~97 µs per block while a dot moves; 36 dB jumps ring ~8.6 dB. Legacy switch may click.
- Host bypass freezes the island, delay lines and Sub Guard splitter. Installer upgrade waits 5 s.
