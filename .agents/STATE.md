# State

## Now
- v2.5.0 released 2026-11-25 (CI: Windows, Linux, macOS `macos-15`, JUCE 7.0.12 patched by
  `cmake/PatchJuce.cmake`; ad-hoc signed). Its macOS `.pkg` has unsealed bundles (checked 2026-12-11).
- v2.6.0 "Gentle Drive" is versioned and written up in CHANGELOG, not tagged: gentle drive
  (`Source/DriveTaper.h`, state v5), auto-gain, Decimator, Tone LFO glide (not yet heard), less CPU,
  Randomize NAM / history / Mutate, EQ shapes, Drive / Blend / Harmonics, factory NAM profiles,
  linked folders, release defaults (Tube, 80%, tooltips, presets reset the EQ), Mac installer.
- Release gate tracked again: `RELEASE_CHECKLIST.md`, `docs/DAW_QA_matrix.md` (v2.6.0 table empty).
- macOS `.pkg` needs no Terminal step and refuses unsealed bundles; installed once 2026-12-11
  (REAPER VST3, GarageBand AU worked; Logic not tried). Website: `docs/WEBSITE_DOWNLOAD.md`.
- Bench: Linux CI gates instructions at +3% over `bench/instructions-baseline.json` (Tube default).

## Next
1. Owner, before the tag (ROADMAP v2.6 "Left before the tag"): hear a fast Tone LFO; decide MIX ->
   Dry/Wet and Bit Crusher's migrated steps; try Report a Bug, Randomize and the PROFILE menu
   (search, TONE3000, Add / Remove folder) in a host; Logic lists the AU after a `.pkg` install.
2. Backend health run (`GET .../report?health`), delete the `setup-test` rows.
3. Host pass in `docs/DAW_QA_matrix.md` (FL Studio, Ableton Live, Logic first); Linux soak
   `PASSED`; then tick `RELEASE_CHECKLIST.md`.
4. Tag: `git push origin refs/tags/v2.6.0` on the merged `main` commit, once CI is green there.
5. After the tag: put the website's Mac button live; no Mac link to v2.5.0.
6. v2.7 XXX mode: brainstorm into `docs/plans/`.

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

## Known issues
- Mac: `../JUCE` is JUCE 9.0.6, taken silently; configure with `-DJUCE_PATH=$PWD/build/_juce/JUCE`
  and re-seal (`codesign --force --deep --sign -`). `docs/Architecture Contract.md` is git-ignored.
- Cloud containers lack JUCE's Linux headers: `apt-get install libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxext-dev libasound2-dev libfreetype6-dev libcurl4-openssl-dev`.
- Debug `PluginProcessor` is near the 1 MB stack in NAM tests (+3 KB overflowed). Drive 0.4 -> 0.5% may click.
- `verify.sh` never runs the editor. A session saved after a failed load names the failed file.
  Decimator's fold drops its fundamental up to 12 dB at hot input. Host bypass freezes the island.
- `origin/chore/housekeeping` has a docs review (README, CONTRIBUTING, AGENTS.md) not on `main`;
  only its checklist and DAW matrix were taken.
