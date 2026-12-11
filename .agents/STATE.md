# State

## Now
- v2.5.0 released 2026-11-25 (notes = CHANGELOG v2.5). CI builds Windows, Linux and macOS on
  every non-docs push and PR (`macos-15`, JUCE 7.0.12 patched; ad-hoc signed, no Developer ID).
- Unreleased (CHANGELOG) = v2.6 "Gentle Drive": gentle drive (`Source/DriveTaper.h`, state v5;
  owner approved), auto-gain, Decimator, Tone LFO glide (not yet heard), less CPU, Randomize
  NAM / history / Mutate, EQ shapes, knobs Drive / Blend / Harmonics, outline logo (stopgap).
- Release gate: `RELEASE_CHECKLIST.md` + `docs/DAW_QA_matrix.md`; `docs/notes/` holds background.
- `ROADMAP.md`: milestones v2.6 to v3.0. `verify.sh` passes 2026-12-07 (Linux, 7380 assertions).

## Next
1. v2.6 release (ROADMAP v2.6 checklist). Owner: hear a fast LFO on Tone (Tone near the top, Sub
   Guard on); rename MIX to Dry/Wet (Blend and Mix read alike?); keep 32 steps for migrated Bit
   Crusher sessions? In a host: Report a Bug and Randomize (should a preset reset history?).
   Backend health run (2026-12-07), delete `setup-test` rows; review then pass
   `RELEASE_CHECKLIST.md` (host pass in `docs/DAW_QA_matrix.md`); bump and tag.
2. v2.7 XXX mode: brainstorm into `docs/plans/` what EXTREME and XXX do beyond push (crush, the
   folding voicing, tamer off?), how XXX switches, the curve overlay, which v2.8 gaps move in.
3. Docs: add a check to `verify.sh --quick` failing on broken relative links and backticked repo
   paths that are not tracked. After v2.6, split `AGENTS.md` (63 KB) into `docs/architecture/`.
4. Owner, Mac: land local `feat/bench-harness` (`gh auth refresh -h github.com -s workflow`, rebase
   on `main` keeping its STATE.md, verify, PR; commit CI `bench-instructions` as the baseline JSON).
5. Owner: keep the non-GPL licensing contact link (`.github/ISSUE_TEMPLATE/config.yml`; needs a
   paid JUCE licence)? Vector logo, curated NAM profiles, signing, v3.0 quarter, model (ROADMAP).

## Decisions
- Audience (owner): bedroom trap / experimental producers, not guitarists; Sledge is saturation,
  not an amp sim. No IR loader, noise gate or amp chains. Ship curated full-rig / pedal profiles.
- Do a few things well (owner): features live inside existing controls (XY Morph, the LFO panel,
  Settings), no new panels; one exception, the drawable curve (reuses the EQ gesture).
- Sound (owner): normal mode gentle like Saturn 2; EXTREME lo-fi grit; XXX mode harder still.
- Ramps keep the sound bit-exact at rest; Bit Crusher's golden allows 0.5% cross-compiler flips (owner).
- JUCE stays 7.0.12, patched (JUCE 8's terms differ). No Developer ID (cost), reconsider by v2.7.
- Merge once all three builds pass (manual dispatch is refused, 403); release steps: ROADMAP.md.
- Docs: state a fact once and link to it; no hard-coded counts or versions (copies drifted).

## Known issues
- Mac: `../JUCE` is JUCE 9.0.6, taken silently; configure with `-DJUCE_PATH=$PWD/build/_juce/JUCE`
  and re-seal (`codesign --force --deep --sign -`). Cloud: `apt-get update`, then README's packages.
- Linux VST3: the destructor's `stopTimer()` may not wait for a timer callback already running on
  JUCE's message thread (unverified risk, not fixed; AGENTS.md "Timers vs. the host thread").
- Debug NAM tests run near the 1 MB stack (`PluginProcessor`, +3 KB overflowed). Drive 0.4-0.5% may click.
- `verify.sh` never runs the editor. A session saved after a failed load names the failed file.
  Decimator's fold drops its fundamental up to 12 dB at hot input. Host bypass freezes the island.
