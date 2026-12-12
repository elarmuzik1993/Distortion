# State

## Now
- v2.5.0 released 2026-11-25 (CI: Windows, Linux, macOS `macos-15`, JUCE 7.0.12 patched by
  `cmake/PatchJuce.cmake`; ad-hoc signed). Its macOS `.pkg` has unsealed bundles (checked 2026-12-11).
- Unreleased (CHANGELOG) = v2.6 "Gentle Drive": gentle drive (`Source/DriveTaper.h`, state v5),
  auto-gain, Decimator, Tone LFO glide (not yet heard), less CPU, Randomize NAM / history /
  Mutate, EQ shapes, knobs Drive / Blend / Harmonics, outline logo, bug-report fixes, Mac installer.
- macOS `.pkg`: shared `installer/macos/postinstall` clears quarantine and restarts the AU
  registrar (no Terminal step); conclusion page; macOS 11+; `build_pkg.sh` and CI refuse unsealed
  bundles. A local arm64 `.pkg` passed every CI payload check 2026-12-11; never installed yet.
- Website: `docs/WEBSITE_DOWNLOAD.md` (latest-release link snippet, Mac copy, a `curl` install
  with no prompt). Only Developer ID + notarization removes the prompt for the download button.
- NAM: 28 factory captures (CC BY) seeded into `<library>/Factory`; with nothing chosen, NAM plays
  the default (Von Werlhof XXX808). Linked folders. `ROADMAP.md`. Verify passes 2026-12-12 (8141).
- Defaults reviewed 2026-12-12 (owner): Tube Overdrive, window 80%, tooltips on; presets reset the EQ.
  `linearPhaseDry` is shown as "Linear Phase" (ID unchanged); Smooth Tone needs Harmonics up.
- Bench: `DistortionBench`; Linux CI gates instructions at +3% over `bench/instructions-baseline.json`.

## Next
1. Owner, Mac: check Logic lists the AU after a `.pkg` install (REAPER VST3, GarageBand AU worked).
2. Owner, in a host: PROFILE menu (search, TONE3000, Add / Remove folder), dropping a renamed copy.
3. v2.6 release (ROADMAP v2.6 checklist): hear a fast Tone LFO, decide MIX -> Dry/Wet and Bit
   Crusher's migrated steps, try Report a Bug and Randomize in a host; backend health run;
   restore `RELEASE_CHECKLIST.md` / `docs/DAW_QA_matrix.md` (untracked); bump and tag.
4. After the v2.6 tag: put the website's Mac button live; no Mac link to v2.5.0.
5. v2.7 XXX mode: brainstorm into `docs/plans/`.

## Decisions
- Audience (owner): bedroom trap / experimental producers; saturation, not an amp sim. Only
  redistributable captures ship (CC BY / CC0 / GPL-compatible, credited); TONE3000's T3K licence
  forbids it without each creator's written permission. Features live in existing controls.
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
