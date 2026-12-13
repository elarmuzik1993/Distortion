# State

## Now
- v2.6.0 "Gentle Drive" released 2026-12-12 (tag on `cb8290c`; Windows, Linux, macOS `macos-15`
  CI and the release job passed). Assets: Windows `.exe` + ZIP, macOS `.pkg` + ZIP, Linux
  tarball, `SHA256SUMS`; release notes = the CHANGELOG v2.6 section. Unsigned, ad-hoc sealed.
- The owner waived the release checklist at the tag; the open checks are in ROADMAP, v2.6
  "Waived at the tag". `RELEASE_CHECKLIST.md` and `docs/DAW_QA_matrix.md` are tracked (no results).
- In v2.6.0: gentle drive (state v5), auto-gain, Randomize NAM / history / Mutate, EQ shapes,
  28 factory NAM profiles (CC BY), linked folders, nested PROFILE menu, Tube / 80% / tooltips
  defaults, presets reset the EQ, a Mac `.pkg` with no Terminal step.
- Website: `docs/WEBSITE_DOWNLOAD.md` resolves the latest release, so its Mac button now gets the
  v2.6.0 `.pkg`. Only Developer ID + notarization removes the Open Anyway prompt.
- Backend: `report?health` returned ok on 2026-12-12; weekly check in `.github/workflows/backend.yml`.
- Bench: Linux CI gates instructions at +3% over `bench/instructions-baseline.json` (Tube default).

## Next
1. Owner: put the website's Mac download button live (snippet in `docs/WEBSITE_DOWNLOAD.md`).
2. Owner: the waived v2.6 checks (ROADMAP v2.6): fast Tone LFO, MIX -> Dry/Wet, Bit Crusher's
   migrated steps, Report a Bug / Randomize / PROFILE menu and Logic's AU in a host, DAW pass,
   Linux soak. A fix ships as v2.6.x.
3. Delete the six `setup-test` rows in `public.reports` (ids 4-9; the owner declined it on
   2026-12-12, so ask first). Ids 2-3 are the owner's own June tests, kept.
4. v2.7 XXX mode: brainstorm into `docs/plans/`.
5. Docs: add a check to `verify.sh --quick` failing on broken relative links and backticked repo
   paths that are not tracked; then split `AGENTS.md` into `docs/architecture/`.
6. Owner: keep the non-GPL licensing contact link (`.github/ISSUE_TEMPLATE/config.yml`; it needs
   a paid JUCE licence)?

## Decisions
- Audience (owner): bedroom trap / experimental producers; saturation, not an amp sim. Only
  redistributable captures ship (CC BY / CC0 / GPL-compatible, credited). Features live in
  existing controls.
- Sound (owner): normal mode gentle like Saturn 2; EXTREME lo-fi grit; XXX mode harder still.
  Ramps stay bit-exact at rest; Bit Crusher's golden allows 0.5% cross-compiler flips.
- JUCE stays 7.0.12, patched (JUCE 8's terms differ). No Developer ID (cost), reconsider by v2.7.
- Unsigned Mac: Open Anyway or the `curl` install, no quarantine tricks (they read as malware).
  Release assets stay version-stamped; the website resolves the latest through the API.
- Merge once all three builds pass (manual dispatch is refused, 403); release steps: ROADMAP.md.
- Docs: state a fact once and link to it; no hard-coded counts or versions (copies drifted).

## Known issues
- Mac: `../JUCE` is JUCE 9.0.6, taken silently; configure with `-DJUCE_PATH=$PWD/build/_juce/JUCE`
  and re-seal (`codesign --force --deep --sign -`). `docs/Architecture Contract.md` is git-ignored.
- Cloud containers lack JUCE's Linux headers: `apt-get install libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxext-dev libasound2-dev libfreetype6-dev libcurl4-openssl-dev`.
- Debug `PluginProcessor` is near the 1 MB stack in NAM tests (+3 KB overflowed). Drive 0.4 -> 0.5% may click.
- `verify.sh` never runs the editor. A session saved after a failed load names the failed file.
  Decimator's fold drops its fundamental up to 12 dB at hot input. Host bypass freezes the island.
- Branch pushes need `<type>/<work>` with no dots (`chore/release-v2-6-0`, not `v2.6.0`).
- Linux VST3: the destructor's `stopTimer()` may not wait for a timer callback already running on
  JUCE's message thread (unverified risk, not fixed; AGENTS.md "Timers vs. the host thread").
