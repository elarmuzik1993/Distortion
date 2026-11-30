# State

## Now
- v2.5.0 released 2026-11-25 (tag `v2.5.0`; notes = `CHANGELOG.md` v2.5): CLIP / NAM switch, 61-peak
  EQ with HP / LP end dots, EXTREME +9 dB, Linux install scripts. Docs match `main`.
- CI macOS runs on `macos-15`, JUCE patched (`cmake/PatchJuce.cmake`). 2026-11-25: all three builds
  pass; `verify.sh` 4584 assertions. Without a Developer ID CI ad-hoc signs macOS bundles (never run on a Mac).
- Bug-report alerts (2026-11-30): Supabase project `Distortion` (`nqddxcvorztfgubnwsbg`), Edge
  Function `report` v5 posts a Discord embed per insert (secret `DISCORD_WEBHOOK_URL`; auto reports
  capped 5/h, user reports always; free text never sent). Untested end to end; source only in Supabase.

## Next
1. Owner: test the alert from a machine (cloud sessions cannot reach the host): POST
   `{"schema":1,"trigger":"user",...}` to `https://nqddxcvorztfgubnwsbg.supabase.co/functions/v1/report`,
   expect `{"ok":true}` + one embed, delete the test row in `reports`; commit the function as
   `supabase/functions/report/index.ts`; delete `discord-notify`.
2. Owner, post-release listening: CLIP / NAM flip on a bass with a large capture (no click);
   EXTREME +9 dB on clip types and NAM; EQ end dots (HP/LP sweep, all -24 dB = band-pass).
3. Owner, one Release host pass: EQ at zero drive, v2.3 sessions, `.nam` drag and drop, XY pad,
   profile browser, installers incl. interactive upgrade, unsigned macOS `.pkg` via Open Anyway
   on macOS 15 (Standalone `xattr` step too?); an ASIO standalone pass.
4. Owner: NAM calibrated files; 12 dBu as a setting?; then drop "prototype" or label it beta.
5. Owner: Sub Guard listening; re-voice Hard Clip, 808 Safe, Vocal Warmth, EXTREME, Bass Driver,
   Lo-Fi Crush, Diode Bite at 100-150 Hz; rename PRESERVE/CONTROL/AGGRO; measure Release CPU.
6. Website: Windows exe + zip, Linux tarball, macOS ZIP now; `.pkg` after Next 3. Add GPL source,
   checksums, guide. Check the ad-hoc signed macOS ZIP loads on a real Mac.

## Decisions
- v2.5.0 shipped before the owner's listening and host checks (owner, 2026-11-25). No Apple
  Developer ID (cost): macOS stays unsigned.
- JUCE stays 7.0.12 with a fetch-time patch, not JUCE 8 (different licence terms; GPL v3).
- Discord alerts post from `report`, not via `discord-notify` (owner, 2026-11-30): no extra hop.
- Merge once all three builds pass. Manual dispatch is refused (403): merge `main` in and push.
- Releases: bump CMake + `installer/Distortion.iss`, new CHANGELOG section (never edit a shipped
  one), merge, `git push origin refs/tags/vX.Y.Z`; put the CHANGELOG section atop release notes.

## Known issues
- Supabase `discord-notify` (unused): the public anon key passes `verify_jwt`; delete it.
- v2.4.0 sessions with EQ dot 0 or 30 below 0 dB hear a HP / LP now (no migration; in changelog).
- A `JUCE_PATH` / `../JUCE` checkout is unpatched: a Mac on Xcode 16 needs the fetched JUCE.
- No test proves a re-enabled profile starts from rest. Crossing drive 0.5% jumps ~1.7x peak.
- EQ refit ~97 µs per block while a dot moves; 36 dB jumps ring ~8.6 dB.
- `verify.sh` never builds the editor (use `DistortionUiSnapshot`). Legacy switch may click.
- Host bypass freezes the island, delay lines and Sub Guard splitter; IIR ring after a gap.
- Installer interactive upgrade waits 5 s for the old uninstaller; untested, else restore 30 s.
