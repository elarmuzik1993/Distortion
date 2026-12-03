# State

## Now
- v2.5.0 released 2026-11-25 (tag `v2.5.0`, notes = CHANGELOG v2.5). CI builds Windows, Linux and
  macOS (`macos-15`, JUCE 7.0.12 patched by `cmake/PatchJuce.cmake`; ad-hoc signed, no Developer ID).
- Unreleased on `main` (CHANGELOG): Smooth Tone label, app icon, Randomize picks NAM profiles, history
  and Mutate, EQ shapes, 24-32% less CPU (bit-identical), failed profile loads fixed. 2026-12-03: the
  three CI builds and `verify.sh` pass on it (4651 assertions; backend tests need Node 24+).
- Bug-report backend live from `supabase/` since 2026-11-30: reports + Discord alerts, launch pings.

## Next
1. Owner: click the Randomize strip in a host (back / forward, Mutate, profile reload on back, a
   profile that fails to load). Decide if loading a preset should start a fresh history: today,
   Back after one replaces the roll you left with the preset.
2. Owner, on the Mac: land local branch `feat/bench-harness` (`DistortionBench`, A/B script, CI gate):
   `gh auth refresh -h github.com -s workflow`, rebase onto `main` (keep main's STATE.md), verify,
   push, open its PR, then commit its CI `bench-instructions` artifact as `bench/instructions-baseline.json`.
3. Next release, bug-report fixes: cap the message at 4000 chars (over 16 KB never arrives); drop
   reports refused 400 / 413 (429 stays queued); queue the auto report at the first bad block;
   Send needs text and shows a result; prune auto reports before user ones.
4. Owner: check the first `Backend` health run (2026-12-07 07:17 UTC); delete `setup-test` rows.
5. Owner: listening (CLIP / NAM flip on a big capture, EXTREME +9 dB, EQ end dots, Sub Guard presets
   at 100-150 Hz); a Release host pass (installer + `.pkg` upgrades, Logic AU, ASIO); NAM as beta.
6. Website: add GPL source, checksums and the guide; check the next release's ad-hoc signed Mac build.

## Decisions
- v2.5.0 shipped before the owner's checks (owner, 2026-11-25). No Apple Developer ID (cost).
- JUCE stays 7.0.12 with a fetch-time patch, not JUCE 8 (different licence terms; GPL v3).
- Merge once all three builds pass. Manual dispatch is refused (403): merge `main` in and push.
- Releases: bump CMake + `installer/Distortion.iss`, add a CHANGELOG section (never edit a shipped
  one), merge, `git push origin refs/tags/vX.Y.Z`; the section heads the release notes.

## Known issues
- Local Mac builds: `../JUCE` is JUCE 9.0.6 and CMake takes it silently, so configure with
  `-DJUCE_PATH=$PWD/build/_juce/JUCE` (7.0.12, hand-patched). The post-build licence copy breaks
  the seal: `codesign --force --deep --sign -` before installing.
- A session saved after a failed load names the failed file (`status.path`), not the profile playing.
- `verify.sh` compiles the editor but never runs it: check UI with `DistortionUiSnapshot`.
- Backend: locks untested in parallel; a failed alert waits for the next report; one lost mid-send.
- v2.4.0 sessions with EQ dot 0 or 30 below 0 dB hear a HP / LP now (no migration; in changelog).
- No test proves a re-enabled profile starts from rest. Crossing drive 0.5% jumps ~1.7x peak.
- NAM A2: tests load the v0.7.0 container (`slimmable_container.nam`), never the core's `A2.nam`.
- EQ refit ~97 µs per block while a dot moves; 36 dB jumps ring ~8.6 dB. Legacy switch may click.
- Host bypass freezes the island, delay lines and Sub Guard splitter; IIR ring after a gap.
- Installer interactive upgrade waits 5 s for the old uninstaller; untested, else restore 30 s.
