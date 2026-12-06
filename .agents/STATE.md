# State

## Now
- v2.5.0 released 2026-11-25 (notes = CHANGELOG v2.5). CI builds Windows, Linux and macOS
  (`macos-15`, JUCE 7.0.12 patched by `cmake/PatchJuce.cmake`; ad-hoc signed, no Developer ID).
- Unreleased (CHANGELOG), shipping as v2.6 "Gentle Drive": the gentle drive (`Source/DriveTaper.h`,
  state version 5 migrates sessions and presets; owner approved it in a DAW), auto-gain matching
  the input, Decimator polarity, Tone LFO glide (`runToneFilter`; not yet heard), 24-32% less
  CPU, Randomize NAM / history / Mutate, EQ shapes, knobs renamed Drive / Blend / Harmonics (IDs
  kept), Smooth Tone label, app icon, outline MONOLIT logo (traced stopgap), bug-report fixes.
- `ROADMAP.md` plans v2.6 to v3.0: v2.7 EXTREME 2x "XXX mode" (folding voicing, drawable transfer
  curve), v2.8 A/B + Keep Stereo Width switch + Delta, v2.9 cleaner tone (aliasing, Tube, low
  end), v2.10 clip blending inside XY Morph + LFO "Follow" wave, v2.11 curated NAM profiles out
  of prototype, v3.0 public launch. Measurements: `docs/MEASUREMENTS.md`.
- `verify.sh` passes 2026-12-06 (Linux cloud session, 7380 assertions).

## Next
1. v2.6 release (ROADMAP v2.6 checklist). Owner: hear a fast LFO on Tone (Tone near the top, Sub
   Guard on); rename MIX to Dry/Wet (Blend and Mix read alike?); keep 32 steps for migrated Bit
   Crusher sessions? In a host: Report a Bug and Randomize (should a preset reset history?).
   Backend health run (2026-12-07), delete `setup-test` rows; release host pass; bump and tag.
2. v2.7 XXX mode: brainstorm into `docs/plans/` what EXTREME and XXX do beyond push (crush, the
   folding voicing, tamer off?), how XXX switches, the drawable curve overlay; which v2.9 gaps
   move in. EXTREME still uses `legacyDrive`, `Voicing{}`.
3. Restore or rewrite `RELEASE_CHECKLIST.md` and `docs/DAW_QA_matrix.md` (AGENTS.md names them as
   the release gate; neither is tracked in git) before tagging v2.6.
4. Owner, Mac: land local `feat/bench-harness` (`gh auth refresh -h github.com -s workflow`, rebase
   on `main` keeping its STATE.md, verify, PR; commit CI `bench-instructions` as the baseline JSON).
5. Owner: find a vector MONOLIT logo (SVG/PDF); choose the curated NAM profiles and get written
   redistribution rights; decide on the "audible sub" idea; website.

## Decisions
- Audience (owner): bedroom trap / experimental producers, not guitarists; Sledge is saturation,
  not an amp sim. No IR loader, noise gate or amp chains. Ship curated full-rig / pedal profiles.
- Do a few things well (owner): new features live inside existing controls (XY Morph, LFO,
  Settings), no new panels; the drawable curve is the one kept exception (reuses the EQ gesture).
- Sound (owner): normal mode gentle like Saturn 2; EXTREME lo-fi grit; XXX mode harder still.
- Ramps keep the sound bit-exact at rest; Bit Crusher's golden allows 0.5% cross-compiler flips (owner).
- JUCE stays 7.0.12 with a fetch-time patch (JUCE 8's terms differ; GPL v3). No Developer ID (cost).
- Merge once all three builds pass (manual dispatch is refused, 403: merge `main` in and push).
  Releases: bump CMake + `installer/Distortion.iss`, add a CHANGELOG section, merge, push the tag.

## Known issues
- Mac: `../JUCE` is JUCE 9.0.6, taken silently; configure with `-DJUCE_PATH=$PWD/build/_juce/JUCE`
  and re-seal (`codesign --force --deep --sign -`). `docs/Architecture Contract.md` is git-ignored.
- Cloud containers lack JUCE's Linux headers (Xrandr): `apt-get install libx11-dev libxrandr-dev
  libxinerama-dev libxcursor-dev libxext-dev libasound2-dev libfreetype6-dev libcurl4-openssl-dev`.
- Debug `PluginProcessor` is near the 1 MB stack in NAM tests (+3 KB overflowed). Drive 0.4 -> 0.5% may click.
- `verify.sh` never runs the editor. A session saved after a failed load names the failed file.
  Decimator's fold drops its fundamental up to 12 dB at hot input. Host bypass freezes the island.
