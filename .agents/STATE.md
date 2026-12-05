# State

## Now
- v2.5.0 released 2026-11-25 (tag `v2.5.0`, notes = CHANGELOG v2.5). CI builds Windows, Linux and
  macOS (`macos-15`, JUCE 7.0.12 patched by `cmake/PatchJuce.cmake`; ad-hoc signed, no Developer ID).
- Unreleased on `main` (CHANGELOG): Smooth Tone label, app icon, Randomize picks NAM profiles, history
  and Mutate, EQ shapes, 24-32% less CPU (bit-identical), failed profile loads fixed, and the
  bug-report fixes (message fits the server's 16 KB, 400 / 413 dropped, auto report queued at the
  first bad block, auto pruned before user, Report a Bug shows Sending / Sent / Saved).
- 2026-12-05 (Windows): `verify.sh` passes on `main`, 4698 assertions; the three CI builds pass.
- Bug-report backend live from `supabase/` since 2026-11-30: reports + Discord alerts, launch pings.

## Next
1. Owner, in a host: open Report a Bug; Send stays off until you type; Send shows Sending..., then
   Sent (online) or "saved for the next launch" (offline); closing the plugin window closes it.
2. Owner: listen to the auto-gain change on `feat/measure-harness` (drums / bass peaking over
   -12 dBFS), then merge it. It also edits CHANGELOG, AGENTS.md and STATE.md: rebase on `main`,
   keep `main`'s STATE.md and redo its own changes.
3. Owner: click the Randomize strip in a host (back / forward, Mutate, profile reload on back, a
   profile that fails to load). Decide if loading a preset should start a fresh history.
4. Owner, on the Mac: land local branch `feat/bench-harness` (`gh auth refresh -h github.com -s
   workflow`, rebase onto `main` keeping its STATE.md, verify, push, PR; then commit CI's
   `bench-instructions` artifact as `bench/instructions-baseline.json`).
5. Owner: check the first `Backend` health run (2026-12-07 07:17 UTC); delete `setup-test` rows.
6. Owner: listening (CLIP / NAM flip on a big capture, EXTREME +9 dB, EQ end dots, Sub Guard presets
   at 100-150 Hz); a Release host pass (installer + `.pkg` upgrades, Logic AU, ASIO); NAM as beta.
7. Website: add GPL source, checksums and the guide; check the next release's ad-hoc signed Mac build.

## Decisions
- v2.5.0 shipped before the owner's checks (owner, 2026-11-25). No Apple Developer ID (cost).
- JUCE stays 7.0.12 with a fetch-time patch, not JUCE 8 (different licence terms; GPL v3).
- Merge once all three builds pass. Manual dispatch is refused (403): merge `main` in and push.
- Releases: bump CMake + `installer/Distortion.iss`, add a CHANGELOG section (never edit a shipped
  one), merge, `git push origin refs/tags/vX.Y.Z`; the section heads the release notes.

## Known issues
- Local Mac builds: `../JUCE` is JUCE 9.0.6 and CMake takes it silently; configure with
  `-DJUCE_PATH=$PWD/build/_juce/JUCE`. Re-seal before installing: `codesign --force --deep --sign -`.
- `verify.sh` compiles the editor but never runs it. The Report a Bug dialog was never rendered:
  `DistortionUiSnapshot` builds the live report pipeline. Backend DB tests skip without `npm ci`.
- A session saved after a failed load names the failed file (`status.path`), not the profile playing.
- Backend: locks untested in parallel; a failed alert waits for the next report; one lost mid-send.
- No test proves a re-enabled profile starts from rest. Crossing drive 0.5% jumps ~1.7x peak. NAM
  A2: tests load the v0.7.0 container (`slimmable_container.nam`), never the core's `A2.nam`.
- EQ refit ~97 µs per block while a dot moves; 36 dB jumps ring ~8.6 dB. Legacy switch may click.
- Host bypass freezes the island, delay lines and Sub Guard splitter. Installer upgrade waits 5 s.
