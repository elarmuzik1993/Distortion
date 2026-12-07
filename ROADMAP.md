# Roadmap — Sledge Distortion

Where the plugin is going, version by version. `.agents/STATE.md` holds the next few steps;
this file holds the milestones they serve. A milestone is **done** when its exit criteria are
met on `main` and its tag is pushed, not when the code is written.

Status: **Released** · **In progress** · **Next** · **Planned** · **Idea** (not committed to)

Last reviewed: 2026-12-07 (after v2.5.0 and PR #113).

## Who it is for

Modern bedroom trap and experimental producers: 808s, beats, sound design, mostly working in
the box. Most have never heard of NAM and do not want to learn amp-sim vocabulary. Every
feature is judged by that: it should sound good fast, look like an instrument, and reward
playing with it (Randomize, XY, drawing). Sledge is a saturation / distortion plugin, **not
an amp sim**: features that pull it toward a guitar rig (cabinet IRs, noise gates, amp chains)
are out of scope even when competitors have them.

**Do a few things well** (owner, 2026-12-06). Sledge competes with paid saturation plugins by
being focused and polished, not by having the longest feature list. A new feature must earn its
place: it serves the audience above, it does not add a new vocabulary to learn, and it fits the
existing UI without a new panel. When in doubt, improve what exists instead of adding.

## At a glance

| Version | Theme | Status | Gate to ship |
|---|---|---|---|
| v2.4 | NAM profiles, Shape, Sub Guard, 31-band EQ | Released 2026-11-03 | |
| v2.5 | CLIP / NAM switch, EQ end filters, installers | Released 2026-11-25 | |
| **v2.6** | **Gentle Drive** | **In progress**: code merged, owner checks left | Owner listening and host checks, release host pass |
| v2.7 | EXTREME 2x (XXX mode): folding voicing, drawable transfer curve | Next: design not started | Design in `docs/plans/`, owner listening |
| v2.8 | Cleaner tone (aliasing, harmonics, low end) | Planned | Measured gains in `docs/MEASUREMENTS.md`, goldens regenerated |
| v2.9 | Compare & Mix: A/B, Keep Stereo Width switch, Delta listen | Planned | Owner checks in a host, sessions and presets unaffected when off |
| v2.10 | Morph & Motion: clip blending in XY Morph, LFO "Follow" wave, second LFO | Planned: design not started | Design in `docs/plans/`, owner listening, CPU within budget |
| v2.11 | Curated NAM profiles, out of prototype | Planned | Known NAM issues closed, A2 captures tested |
| v3.0 | Public launch: a professional first impression | Planned | Signed installers, preset pack, newcomer test, business model decided |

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

## v2.7 — EXTREME 2x: XXX mode (Next)

Normal mode is now gentle (Saturn 2-like); EXTREME should become lo-fi grit, with a new, harder
EXTREME 2x, called **XXX mode** (owner decision).

- [ ] Brainstorm into `docs/plans/`: what EXTREME and XXX do beyond more push (crush, fold,
      tamer off?), and how XXX is switched (a third state on the EXTREME pill, a long press,
      a separate switch).
- [ ] Decide which tone gaps (see v2.8) belong here instead.

**Wavefolder** (XXX's signature sound; seen in Trash 2, Kilohearts Distort, Output Thermal)
- [ ] Part of XXX's voicing, **with no control of its own**: past the threshold the wave folds
      back instead of flattening, so harder playing adds new, metallic overtones rather than
      just more square. Fold amount follows Drive; symmetry is fixed per clip type.
- [ ] Folding aliases far more than clipping: ADAA for the folder from the start, measured with
      `DistortionMeasure --test aliasing` at 4x.
- [ ] Level: auto-gain holds loudness as folds stack up; the soft clipper and limiter still bound it.

**Drawable transfer curve**
- [ ] A curve editor on the scope (a scope overlay mode next to XY Morph and Graphic EQ, reusing
      the EQ's free-draw handling: points, drag, double-click to reset) that draws the
      input -> output shape XXX applies, with the clip type's own curve as the starting point.
- [ ] Stored as a fixed set of points (automatable like the EQ dots, one host gesture per drag),
      evaluated as a smooth spline into a lookup table rebuilt off the audio thread and swapped
      without a click; curves beyond +-1 fold, so the wavefolder is one drawing among many.
- [ ] Factory curve shapes (soft, hard, asymmetric, fold, stairs) and Randomize / Mutate / lock
      support, like the EQ shapes.
- [ ] Tests: identity curve is transparent; a drawn curve matches the shaper's output; no click
      while drawing or automating; `DistortionUiSnapshot` mode for the editor.
- [ ] Kept against the "do a few things well" rule (owner): it reuses the EQ's drawing
      gesture, so it adds an overlay but no new way of working.

**Both modes**
- [ ] Move EXTREME off `legacyDrive` and `Voicing{}` onto the `DriveTaper` model, keeping old
      EXTREME sessions sounding the same (state migration if needed).
- [ ] NAM profiles under EXTREME / XXX: same push rule as the clip types.
- [ ] Goldens regenerated with reasons in the PR; user guide and snapshots updated.

**Exit**: owner approves EXTREME and XXX (fold and drawn curves included) by ear in a DAW;
migration tests pass; the folder's aliasing is measured and recorded.

## v2.8 — Cleaner tone (Planned)

Close the measured gaps against Saturn 2 (`docs/MEASUREMENTS.md`). Ahead of Compare & Mix
because reviewers compare plugins side by side, and aliasing is what they hear first.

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

## v2.9 — Compare & Mix (Planned)

Three small tools that make judging and placing the distortion easier.

**A/B compare**
- [ ] Two complete settings slots, A and B, with a toggle and a copy button (A -> B, B -> A),
      on the toolbar. Switching uses the same ramps as a preset load, so it never clicks.
- [ ] Covers every parameter plus the NAM profile and the CLIP / NAM engine; saved with the
      session, never with presets. Decide how it relates to the Randomize history (history per
      slot, or one shared).
- [ ] Undo / redo for every edit, not only rolls (extending `RandomizeHistory`), if it fits.

**Keep stereo width** (Mid/Side, trimmed to one switch)
- [ ] One Settings switch, off by default: on, only the centre (mid) is distorted and the sides
      pass clean, so wide pads and stereo 808s keep their width. No Stereo / Mid / Side picker
      and no "M/S" wording. Encode before the input stage, decode before the global Mix, so the
      dry path is untouched.
- [ ] Mono and mono-in / stereo-out layouts: the switch is greyed out and does nothing.
- [ ] Tests: off is bit-identical to today; on, a side-only input passes unchanged; latency
      and the dry alignment do not move.

**Delta listen**
- [ ] A momentary or latched "Δ" button that plays only what Sledge adds (wet minus the
      latency-aligned dry), level-matched, so the gentle drive's first few percent can be heard.
- [ ] Never saved on in a session; a clear "DELTA" indicator while it plays so it is not left on.
- [ ] Tests: Delta of a transparent setting is silence; Delta + dry reconstructs the output.

**Exit**: owner checks all three in a host; with A/B unused, Keep Stereo Width off and Delta off,
sessions, presets and goldens are unchanged.

## v2.10 — Morph & Motion (Planned)

Three ways to make the distortion move, all inside controls that already exist: the XY Morph
pad also blends clip types, the LFO gains a wave that follows your playing, and the LFO panel
gets a second LFO. No new pad, panel or overlay. Comes after v2.8 so the clippers being blended already alias less.

**XY clip blending** (inside XY Morph)
- [ ] Design in `docs/plans/`: the existing XY Morph pad also crossfades clip types (bilinear
      weights over four corners), so moving the puck changes the character as well as the
      six distortion parameters it morphs today, e.g. Tube, Tape, Diode and Fuzz. Open
      questions: fixed or user-picked corners; whether blending is always on in XY Morph or a
      right-click option on the pad; how the existing Y axis (Shape) and the blend share it.
- [ ] The pad position becomes two automatable parameters (it is not one today), plus the four
      corner choices; the clip-type pill shows the blend while it is on. State version bump; old
      sessions open with it off.
- [ ] DSP: run only the corners with weight above zero (up to four clippers in the oversampled
      domain), level-match the corners so the blend does not dip or swell between them, and
      keep every clipper's polarity the same (the Decimator lesson), so blends never cancel.
- [ ] Ramp the weights per sample, so moving the puck or automating it never clicks.
- [ ] Randomize, Mutate, lock menu and history cover the blend; factory presets that use it.
- [ ] Tests: blend at a corner equals that clip type bit for bit; no click across the pad;
      goldens for a centre blend; `DistortionUiSnapshot` mode for the pad.

**Envelope follower** (an LFO wave called **Follow**)
- [ ] A new entry in the LFO's Wave menu: instead of a shape, the LFO follows the input level,
      so playing harder opens Drive, Tone, Shape or Blend. It reuses the LFO's Target, Depth and
      INV; Rate becomes the response speed (fast to slow release). No new panel, no sidechain.
- [ ] DSP: detector before the drive (on the input, not the tamed signal), smoothed so it never
      steps a filter; per-sample on Drive and Blend like the LFO, glided on Tone and Shape.
      SYNC is greyed out on Follow.
- [ ] Tests: response times, no zipper on every target, offline render repeats byte for byte;
      the LFO section of `USER_GUIDE.md` explains Follow.

**LFO upgrade** (probably a second LFO source)
- [ ] A second LFO in the **same panel** (an "LFO 1 / LFO 2" switch at the top, not a new
      panel), each with its own Wave, Rate, SYNC, Depth, INV and Target. Today there is one LFO
      with one target, so Follow would replace the wobble; with two, one LFO can follow the
      playing while the other wobbles, or two targets move at once.
- [ ] Targets gain the XY Morph pad's X and Y (so clip blending can move on its own) and
      Harmonics; two LFOs on the same target add within its range.
- [ ] Smoother movement: Shape still steps once per block under the LFO; glide it as Tone
      now does (`runToneFilter`), so a fast LFO on Shape never zippers. The tamer still ignores
      a per-sample LFO on Drive (a v2.8 deferred minor): fix it here if not done there.
- [ ] Musical options that fit the existing controls: retrigger from the host transport (the
      LFO starts on the bar when playback starts) and a stereo phase offset (left / right move
      apart for width); each only if it fits the panel without a new row.
- [ ] State: LFO 2's params default off, so old sessions and presets sound the same; the lock
      menu, Randomize and Mutate cover it; `DistortionUiSnapshot` mode for the LFO 2 view.
- [ ] Tests: LFO 2 off is bit-identical to today; both LFOs on one target stay in range; no
      zipper on Shape; transport retrigger lands on the bar.

**Exit**: owner approves all three by ear; CPU at the pad's centre (four clippers) stays within the
bench baseline plus an agreed margin; the interface gains no new panel.

## v2.11 — Curated NAM profiles, out of prototype (Planned)

The NAM engine, browser and CLIP / NAM switch are still labelled *prototype*. Sledge will ship
a curated set of profiles (owner decision), so most users meet NAM as a few extra sounds, not
as a format to learn.

**Curated profiles**
- [ ] Choose the set: full-rig (amp + cab) and pedal captures only, so none needs a cabinet;
      each picked for 808s, beats and textures, not guitar tone.
- [ ] Redistribution rights for every file, in writing; check the terms are GPL v3-compatible
      and add each source to `THIRD-PARTY-NOTICES.md` if its licence asks for a notice.
- [ ] Ship them in all three installers and archives into the Profiles library (a factory
      subfolder that updates replace and the uninstaller's keep-my-files rule respects).
- [ ] Plain names users understand ("Blown Speaker", "Fuzz Pedal"), not gear model numbers.
- [ ] A **Speaker** EQ shape in `Source/EqShapes.h`, for the rare fizzy profile a user imports
      themselves (instead of an IR loader).

**Out of prototype**

- [ ] Test A2 captures: the tests load the v0.7.0 container, never the core's `A2.nam`.
- [ ] Host bypass no longer freezes the resampling island.
- [ ] A session saved after a failed load no longer names the failed file.
- [ ] Debug `PluginProcessor` stack headroom in NAM tests (+3 KB overflowed).
- [ ] The destructor's `stopTimer()` waits for a timer callback already running (Linux VST3).
- [ ] Drop the *prototype* label from UI, `USER_GUIDE.md` and `CHANGELOG.md`.

**Exit**: NAM tests cover both container formats; pluginval strictness 10 and a 24 h soak
(Linux, 10+ instances) pass with a profile loaded.

## v3.0 — Public launch (Planned)

A release ready to announce widely and to stand next to paid plugins. The engineering is
already at that level (tests, host validation, click-free controls, measured against Saturn 2);
what is left is what a new user notices in the first two minutes.

**First impression**
- [ ] **Signed installers.** Unsigned builds warn "unknown developer" on Windows and macOS, and
      that warning is where many bedroom producers give up. Apple Developer ID (about $99 a year)
      and Windows signing (Azure Trusted Signing, a monthly fee) are both already wired and inert
      until their secrets are set. Owner to reconsider the "no Developer ID (cost)" decision.
- [ ] **No JUCE badge**: set `JUCE_DISPLAY_SPLASH_SCREEN=0` (allowed under GPL v3); the badge
      reads as a hobby plugin. Check the bottom-right corner of the neon frame with
      `DistortionUiSnapshot` afterwards.
- [ ] **A professional preset pack** voiced for the audience: 808s, drums, vocals, beats and
      textures, plain names, grouped by use; it uses the gentle drive, XXX, Shape, the EQ shapes
      and the curated profiles. Factory presets stay in `Source/FactoryPresets.h`.
- [ ] Vector MONOLIT logo (SVG / PDF) replacing the traced stopgap.
- [ ] **Newcomer test**: two or three producers who have never seen Sledge install it and use
      it for two minutes while being watched; fix what confuses them before launch.

**Business model**
- [ ] Decide before launch. Sledge is GPL v3, so anyone may rebuild and share it for free:
      selling the plugin itself does not stop that. Options: free (donations), paid
      convenience (signed installers, preset packs, support), or free plugin with paid preset
      and profile packs. The choice decides what the website and launch post say.

**Release gate**
- [ ] `RELEASE_CHECKLIST.md` and `docs/DAW_QA_matrix.md` are referenced by `AGENTS.md` but not
      tracked in git; restore or rewrite them (needed for v2.6 already).
- [ ] DAW compatibility matrix filled (issue #39: help wanted).
- [ ] Website and launch post (branch `chore/launch-social-post`, 51 commits behind `main`).

**Exit**: signed installers on both platforms (or an owner decision to ship unsigned, with
`INSTALL.md`'s steps), the preset pack and the newcomer test done, the business model decided,
and `RELEASE_CHECKLIST.md` passing in full.

---

## Ongoing (not tied to a version)

- **Bench harness**: land `feat/bench-harness` from the owner's Mac (`DistortionBench`, A/B
  script, Linux instruction-count CI gate), then commit its first `bench-instructions`
  artifact as `bench/instructions-baseline.json`. Needed before the v2.8 and v2.10 CPU checks.
- **Bug-report backend**: weekly health workflow; watch Discord alerts.
- **JUCE** stays 7.0.12 with `cmake/PatchJuce.cmake` (GPL v3; JUCE 8's terms differ).

## Ideas (not committed to)

- Touch sensitivity: take the transient tamer out of the drive's level path (pairs with the
  v2.10 Follow wave).
- Clip blending between a clip type and a NAM profile.
- **Audible sub (owner still thinking)**: harmonics of the sub added above Sub Guard's
  crossover, so 808s carry on phones and laptops (as in MaxxBass / RBass). Fits the audience;
  open question is whether it belongs in Sledge or crowds the 808 workflow.

## Decided against

- **Cabinet / IR loader** and **noise gate** (2026-12-06, owner): they turn Sledge into an amp
  sim, which is not its audience (see "Who it is for"). Fizz from amp-only captures is not a
  reason: the shipped profiles are full-rig or pedal captures, and Tone, the EQ's end filters
  and the Speaker shape tame anything a user imports.
- **"Body" texture convolution** (phone, radio, tin can IRs): fits sound design, but it is a
  second product's feature and adds a mode to explain. Revisit only if a cheap listening test
  says it sounds like Sledge.
- **Bass DI presets voiced against amp styles**: same reason; presets are voiced for 808s and beats.
