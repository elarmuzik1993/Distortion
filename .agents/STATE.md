# State

## Now
- v2.5.0 released 2026-11-25 (tag `v2.5.0`; notes = `CHANGELOG.md` v2.5). CI macOS: `macos-15`,
  JUCE patched (`cmake/PatchJuce.cmake`), ad-hoc signed with no Developer ID (never run on a Mac).
- Bug-report alerts work end to end (owner saw one, 2026-11-30): `report` Edge Function → Discord.
- `feat/discord-report-alerts` (PR open): backend in `supabase/` with tests, plus rate
  limits, alert caps and retry, `?health` + weekly check. NOT deployed: merging deploys it.
  `verify.sh` passes (4584 assertions + 34 backend tests).

## Next
1. Owner: merge that PR; check the Supabase deploy, `report?health` says ok, a test report
   alerts. Delete the unused `discord-notify` function and the `setup-test` rows in `reports`.
2. Next plugin release, report fixes: limit the message box to 4000 chars (over 16 KB never
   arrives) and drop 400 / 413 reports; queue the auto report at the first bad block (a crash loses
   it, unlike `docs/PRIVACY.md`); Send needs text and shows a result; prune auto before user.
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
- Discord alerts post from `report`, not via `discord-notify` (owner, 2026-11-30): no extra hop.
- Merge once all three builds pass. Manual dispatch is refused (403): merge `main` in and push.
- Releases: bump CMake + `installer/Distortion.iss`, new CHANGELOG section (never edit a shipped
  one), merge, `git push origin refs/tags/vX.Y.Z`; put the CHANGELOG section atop release notes.

## Known issues
- Backend locks untested under parallel calls; an alert is lost if the function dies mid-send.
- v2.4.0 sessions with EQ dot 0 or 30 below 0 dB hear a HP / LP now (no migration; in changelog).
- A `JUCE_PATH` / `../JUCE` checkout is unpatched: a Mac on Xcode 16 needs the fetched JUCE.
- No test proves a re-enabled profile starts from rest. Crossing drive 0.5% jumps ~1.7x peak.
- EQ refit ~97 µs per block while a dot moves; 36 dB jumps ring ~8.6 dB.
- `verify.sh` never builds the editor (use `DistortionUiSnapshot`). Legacy switch may click.
- Host bypass freezes the island, delay lines and Sub Guard splitter; IIR ring after a gap.
- Installer interactive upgrade waits 5 s for the old uninstaller; untested, else restore 30 s.
