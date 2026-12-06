# Roadmap — Sledge Distortion

Where the plugin is going, version by version. `.agents/STATE.md` holds the next few steps;
this file holds the milestones they serve. A milestone is **done** when its exit criteria are
met on `main` and its tag is pushed, not when the code is written.

Status: **Released** · **In progress** · **Next** · **Planned** · **Idea** (not committed to)

Last reviewed: 2026-12-06 (after v2.5.0 and PR #113).

## At a glance

| Version | Theme | Status | Gate to ship |
|---|---|---|---|
| v2.4 | NAM profiles, Shape, Sub Guard, 31-band EQ | Released 2026-11-03 | |
| v2.5 | CLIP / NAM switch, EQ end filters, installers | Released 2026-11-25 | |
| **v2.6** | **Gentle Drive** | **In progress**: code merged, owner checks left | Owner listening and host checks, release host pass |
| v2.7 | EXTREME 2x | Next: design not started | Design in `docs/plans/`, owner listening |
| v2.8 | Cleaner tone (aliasing, harmonics, low end) | Planned | Measured gains in `docs/MEASUREMENTS.md`, goldens regenerated |
| v2.9 | NAM leaves prototype | Planned | Known NAM issues closed, A2 captures tested |
| v3.0 | Public launch | Planned | Release checklist passes, DAW matrix filled, launch assets |

Versions are minor bumps while sessions stay compatible. Each release bumps `CMakeLists.txt`
and `installer/Distortion.iss`, turns *Unreleased* in `CHANGELOG.md` into its section, merges,
then `git push origin refs/tags/vX.Y.Z` (see `.agents/STATE.md`, Decisions).

---

## v2.6 — Gentle Drive (In progress)

Ship what is on `main` under *Unreleased* in `CHANGELOG.md`.

**Already merged**
- Gentle drive: per-clip dB taper, 0.5-10% fade-in, knob-following Tube / Diode / Bit Crusher
  curves; state version 5 migrates old sessions and presets (#111).
- Auto-gain matches the input level; Decimator polarity fixed; Tone LFO glides without clicks.
- 24-32% less CPU (Sub Guard crossover in one sample loop).
- Randomize on NAM profiles, back / forward history, Mutate, EQ shapes (#108).
- Knobs renamed Drive / Blend / Harmonics; Smooth Tone label; Standalone icon; outline logo (#113).
- Bug reports fit the server, survive a crash and show their result (#110).

**Left before the tag**
- [ ] Owner: hear a fast LFO on Tone (Tone near the top, Sub Guard on).
- [ ] Owner: decide on the knob names (rename MIX to Dry/Wet, since Blend and Mix read alike?).
- [ ] Owner: keep 32 steps for migrated Bit Crusher sessions?
- [ ] Owner, in a host: Report a Bug (Send off until text) and Randomize (back / forward,
      Mutate; should loading a preset reset the history?).
- [ ] Backend health run (due 2026-12-07); delete the `setup-test` rows.
- [ ] Release host pass on all three platforms.
- [ ] Version bump, CHANGELOG section, tag `v2.6.0`.

**Exit**: all three CI builds green on the tagged commit; release assets attached.

## v2.7 — EXTREME 2x (Next)

Normal mode is now gentle (Saturn 2-like); EXTREME should become lo-fi grit, with a new, harder
EXTREME 2x (owner decision).

- [ ] Brainstorm into `docs/plans/`: what EXTREME and EXTREME 2x do beyond more push (crush,
      fold, tamer off?), and how 2x is switched (a third state on the pill, a long press, a
      separate switch).
- [ ] Decide which tone gaps (see v2.8) belong here instead.
- [ ] Move EXTREME off `legacyDrive` and `Voicing{}` onto the `DriveTaper` model, keeping old
      EXTREME sessions sounding the same (state migration if needed).
- [ ] NAM profiles under EXTREME / 2x: same push rule as the clip types.
- [ ] Goldens regenerated with reasons in the PR; user guide and snapshots updated.

**Exit**: owner approves EXTREME and 2x by ear in a DAW; migration tests pass.

## v2.8 — Cleaner tone (Planned)

Close the measured gaps against Saturn 2 (`docs/MEASUREMENTS.md`).

- [ ] Aliasing: ADAA in Brutal Fuzz, Diode and Tape, or an 8x oversampling option (Saturn is
      10-30 dB cleaner on those three at 4x).
- [ ] Tube: lead with the 2nd harmonic at low drive (today 3rd-led, 13 dB over the 2nd at drive 20).
- [ ] Low end: decide on a "Warm"-style bass tilt for Tube / Tape and a low push for
      Transformer, or keep Sub Guard as the only low-end control.
- [ ] Diode's top end (+4 to +17 dB above 6 kHz against Gentle Saturation): character or fault.
- [ ] Settle the per-clip drive floors (`DRIVE_FLOOR_DB`) by ear.
- [ ] Measure what is not measured yet: bass DI against Saturn with Sub Guard on,
      intermodulation, transients and crest factor, aliasing at 48 / 96 kHz, EXTREME, Clean Boost.
- [ ] Deferred minors: the tamer ignores a per-sample LFO; Clean Boost steps 6 dB at 0.5% with
      auto-gain off; drive 0.4 to 0.5% may click; `DriveTaper::voicing()` unused.

**Exit**: each change shows its gain in `docs/MEASUREMENTS.md`; CPU cost stays within the
bench baseline (see Ongoing).

## v2.9 — NAM leaves prototype (Planned)

The NAM engine, browser and CLIP / NAM switch are still labelled *prototype*.

- [ ] Test A2 captures: the tests load the v0.7.0 container, never the core's `A2.nam`.
- [ ] Host bypass no longer freezes the resampling island.
- [ ] A session saved after a failed load no longer names the failed file.
- [ ] Debug `PluginProcessor` stack headroom in NAM tests (+3 KB overflowed).
- [ ] The destructor's `stopTimer()` waits for a timer callback already running (Linux VST3).
- [ ] Drop the *prototype* label from UI, `USER_GUIDE.md` and `CHANGELOG.md`.

**Exit**: NAM tests cover both container formats; pluginval strictness 10 and a 24 h soak
(Linux, 10+ instances) pass with a profile loaded.

## v3.0 — Public launch (Planned)

A release ready to announce widely.

- [ ] Release gate in the repo: `RELEASE_CHECKLIST.md` and `docs/DAW_QA_matrix.md` are
      referenced by `AGENTS.md` but not tracked in git; restore or rewrite them.
- [ ] DAW compatibility matrix filled (issue #39: help wanted).
- [ ] Vector MONOLIT logo (SVG / PDF) replacing the traced stopgap.
- [ ] Website and launch post (branch `chore/launch-social-post`, 51 commits behind `main`).
- [ ] Code signing: Windows (Azure Trusted Signing, wired but inert) and Apple Developer ID
      (declined for cost) only if the owner reverses that decision; otherwise ship unsigned
      with `INSTALL.md`'s steps.
- [ ] Consider `JUCE_DISPLAY_SPLASH_SCREEN=0` (allowed under GPL v3).

**Exit**: `RELEASE_CHECKLIST.md` passes in full; release notes and launch assets published.

---

## Ongoing (not tied to a version)

- **Bench harness**: land `feat/bench-harness` from the owner's Mac (`DistortionBench`, A/B
  script, Linux instruction-count CI gate), then commit its first `bench-instructions`
  artifact as `bench/instructions-baseline.json`. Needed before the v2.8 CPU check.
- **Bug-report backend**: weekly health workflow; watch Discord alerts.
- **JUCE** stays 7.0.12 with `cmake/PatchJuce.cmake` (GPL v3; JUCE 8's terms differ).

## Ideas (not committed to)

- Bass DI presets voiced against Saturn's amp styles.
- Touch sensitivity: take the transient tamer out of the drive's level path.
