# State

## Now
- v2.5.0 released 2026-11-25 (notes = CHANGELOG v2.5). CI builds Windows, Linux and macOS
  (`macos-15`, JUCE 7.0.12 patched by `cmake/PatchJuce.cmake`; ad-hoc signed, no Developer ID).
- Unreleased (CHANGELOG) = v2.6 "Gentle Drive": gentle drive (`Source/DriveTaper.h`, state v5;
  owner approved), auto-gain, Decimator, Tone LFO glide (not yet heard), less CPU, Randomize
  NAM / history / Mutate, EQ shapes, knobs Drive / Blend / Harmonics, outline logo (stopgap).
- NAM profiles: linked folders read in place (PROFILE > Add profile folder / Find profiles on
  this computer, offered once), a cache so sessions survive a moved file, copies listed once and
  never imported twice, a TONE3000 link for newcomers
  (`docs/plans/2026-12-11-profile-folders-design.md`, AGENTS.md "Linked profile folders").
- `ROADMAP.md`: milestones v2.6 to v3.0, experiments, decisions. Measurements: `docs/MEASUREMENTS.md`.
- `verify.sh` passes 2026-12-11 (Windows, 7480 assertions).

## Next
1. Factory profiles (`feat/factory-profiles`: 28 viciousaudio CC BY captures seeded into
   `<library>/Factory`): rebase on `main` (overlaps `ProfileLibrary` and AGENTS.md), verify, merge.
2. Owner, in a host: the PROFILE menu (TONE3000 link, Add profile folder, Find profiles, Remove
   from Sledge), the search window, dropping a renamed copy ("already in your library").
3. v2.6 release (ROADMAP v2.6 checklist). Owner: hear a fast LFO on Tone (Tone near the top, Sub
   Guard on); rename MIX to Dry/Wet? keep 32 steps for migrated Bit Crusher sessions? In a host:
   Report a Bug and Randomize (should a preset reset history?). Backend health run, delete
   `setup-test` rows; release host pass; bump and tag.
4. v2.7 XXX mode: brainstorm into `docs/plans/` what EXTREME and XXX do beyond push (crush, the
   folding voicing, tamer off?), how XXX switches, the drawable curve overlay. EXTREME still uses
   `legacyDrive`, `Voicing{}`.
5. Restore or rewrite `RELEASE_CHECKLIST.md` and `docs/DAW_QA_matrix.md` (named as the release
   gate; neither is tracked) before tagging v2.6.
6. Owner, Mac: land local `feat/bench-harness` (`gh auth refresh -h github.com -s workflow`, rebase
   on `main` keeping its STATE.md, verify, PR). Owner: vector MONOLIT logo; signing (by v2.7).

## Decisions
- Audience (owner): bedroom trap / experimental producers, not guitarists; Sledge is saturation,
  not an amp sim. No IR loader, noise gate or amp chains. Ship curated full-rig / pedal profiles.
- Only redistributable captures ship (CC BY / CC0 / GPL-compatible, credited in
  THIRD-PARTY-NOTICES). TONE3000's default T3K licence forbids it: the owner's "For Sledge" set
  needs each creator's written permission; never strip names or metadata to hide a source.
- Do a few things well (owner): features live inside existing controls, no new panels.
- Sound (owner): normal mode gentle like Saturn 2; EXTREME lo-fi grit; XXX mode harder still.
- Ramps keep the sound bit-exact at rest; Bit Crusher's golden allows 0.5% cross-compiler flips (owner).
- JUCE stays 7.0.12, patched (JUCE 8's terms differ). No Developer ID (cost), reconsider by v2.7.
- Merge once all three builds pass (manual dispatch is refused, 403); release steps: ROADMAP.md.

## Known issues
- Mac: `../JUCE` is JUCE 9.0.6, taken silently; configure with `-DJUCE_PATH=$PWD/build/_juce/JUCE`
  and re-seal (`codesign --force --deep --sign -`). `docs/Architecture Contract.md` is git-ignored.
- Cloud containers lack JUCE's Linux headers: `apt-get install libx11-dev libxrandr-dev
  libxinerama-dev libxcursor-dev libxext-dev libasound2-dev libfreetype6-dev libcurl4-openssl-dev`.
- Debug `PluginProcessor` is near the 1 MB stack in NAM tests (+3 KB overflowed). Drive 0.4 -> 0.5% may click.
- `verify.sh` never runs the editor. A session saved after a failed load names the failed file.
  Decimator's fold drops its fundamental up to 12 dB at hot input. Host bypass freezes the island.
