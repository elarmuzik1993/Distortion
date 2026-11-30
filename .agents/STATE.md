# State

## Now
- v2.5.0 released 2026-11-25 (tag `v2.5.0`; notes = `CHANGELOG.md` v2.5). CI macOS: `macos-15`,
  JUCE patched (`cmake/PatchJuce.cmake`), ad-hoc signed with no Developer ID (never run on a Mac).
- Bug-report backend live from `supabase/` (deployed 2026-11-30): `report` stores each report and
  posts a Discord alert, with rate limits, alert caps and retry; `ping` stores launch pings.
  `report?health` was all ok after the deploy. Details: `AGENTS.md`, Diagnostics.
- 2026-11-30: `verify.sh` passes (4584 plugin assertions, 34 backend tests); the three CI builds
  passed on this code.

## Next
1. Next plugin release, report fixes: limit the message box to 4000 chars (a body over 16 KB
   never arrives) and drop reports refused 400 / 413 (429 stays queued); queue the auto report at
   the first bad block (a crash loses it, against `docs/PRIVACY.md`); Send needs text and shows a
   result; prune auto reports before user ones.
2. Owner: check the first scheduled `Backend` health run (2026-12-07 07:17 UTC; never run yet);
   delete the rows with `install_id` `setup-test` from `reports` (six on 2026-11-30).
3. Owner, post-release listening: CLIP / NAM flip on a bass with a large capture (no click);
   EXTREME +9 dB on clip types and NAM; EQ end dots (HP/LP sweep, all -24 dB = band-pass).
4. Owner, one Release host pass: EQ at zero drive, v2.3 sessions, `.nam` drag and drop, XY pad,
   profile browser, installers incl. interactive upgrade, unsigned macOS `.pkg` via Open Anyway
   on macOS 15 (Standalone `xattr` step too?); an ASIO standalone pass.
5. Owner: NAM calibrated files; 12 dBu as a setting?; then drop "prototype" or label it beta.
6. Owner: Sub Guard listening; re-voice Hard Clip, 808 Safe, Vocal Warmth, EXTREME, Bass Driver,
   Lo-Fi Crush, Diode Bite at 100-150 Hz; rename PRESERVE/CONTROL/AGGRO; measure Release CPU.
7. Website: Windows exe + zip, Linux tarball, macOS ZIP now; `.pkg` after Next 4. Add GPL source,
   checksums, guide. Check the ad-hoc signed macOS ZIP loads on a real Mac.

## Decisions
- v2.5.0 shipped before the owner's checks (owner, 2026-11-25). No Apple Developer ID (cost).
- JUCE stays 7.0.12 with a fetch-time patch, not JUCE 8 (different licence terms; GPL v3).
- Merge once all three builds pass. Manual dispatch is refused (403): merge `main` in and push.
- Releases: bump CMake + `installer/Distortion.iss`, new CHANGELOG section (never edit a shipped
  one), merge, `git push origin refs/tags/vX.Y.Z`; put the CHANGELOG section atop release notes.

## Known issues
- Backend: locks untested in parallel; a failed alert waits for the next report; one lost mid-send.
- v2.4.0 sessions with EQ dot 0 or 30 below 0 dB hear a HP / LP now (no migration; in changelog).
- A `JUCE_PATH` / `../JUCE` checkout is unpatched: a Mac on Xcode 16 needs the fetched JUCE.
- No test proves a re-enabled profile starts from rest. Crossing drive 0.5% jumps ~1.7x peak.
- EQ refit ~97 µs per block while a dot moves; 36 dB jumps ring ~8.6 dB.
- `verify.sh` never builds the editor (use `DistortionUiSnapshot`). Legacy switch may click.
- Host bypass freezes the island, delay lines and Sub Guard splitter; IIR ring after a gap.
- Installer interactive upgrade waits 5 s for the old uninstaller; untested, else restore 30 s.
