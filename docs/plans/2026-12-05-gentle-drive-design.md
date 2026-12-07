# Gentle drive: normal mode builds up like Saturn 2

Status: done (v2.6, unreleased); approved direction (owner, 2026-12-05), from the spike below.
EXTREME and EXTREME 2x are a later design.

## Why

The owner wants Sledge as polished as FabFilter Saturn 2 while staying itself. In normal mode
that means Saturn's gentle build-up: nearly clean at the bottom of Distortion Amount, a little
warmth, then more and more as the knob turns. Today the knob does not do that
(`docs/MEASUREMENTS.md`, "Drive curve"):

- **A cliff at 0.5%.** Below it the plugin is bit-clean; at 0.5% the whole chain switches in at
  full character (Brutal Fuzz 14.7% THD at -12 dBFS; up to +16 dB with auto-gain off).
- **A narrow knob.** `drive = 1 + amount/100 * 3` spans 12 dB on top of fixed per-clip pre-gains,
  and half of it arrives in the first third of the knob.
- **Three clip types distort the same at any level**, so no taper can clean them up:
  - Tube's two halves have different slopes at zero (1.6 x 0.85 = 1.36 against 1.2 x 0.9 = 1.08),
    a fixed 4.9% of 2nd harmonic whatever the knob says;
  - Diode's dead zone (`|y| < 0.05` scaled by 0.7) is a step that distorts quiet signals most;
  - Bit Crusher's 32 steps spread fewer of them over a quieter signal, so its knob runs backwards.

## Goals, non-goals, anti-goals

- Goals: 0.5% is clean and the first 10% fades in without a jump, on every clip type, auto-gain
  on or off. THD rises steadily with the knob and with playing harder. 100% is exactly as hot as
  today. Existing sessions and factory presets keep the drive they were made with.
- Non-goals (later rounds): aliasing (ADAA / 8x for Brutal Fuzz, Diode, Tape); the transient
  tamer's flattening of touch; Tube leading with the 2nd harmonic at mid settings; a Saturn-style
  low-end tilt; EXTREME and EXTREME 2x.
- Anti-goals: a clip type losing its character at the top; any change to EXTREME's sound; any
  change in a NAM profile's drive (it has its own curve, -24..+12 dB); a level jump or click
  anywhere on the knob; automation that clicks.

## Approaches (compared in a spike)

A throwaway build switched between variants with an environment variable; each was swept on a
1 kHz sine (knob 0..100, -24/-18/-12/-6 dBFS, auto-gain on) and compared with Saturn 2's own knob
sweep of the paired style (Heavy Saturation, Warm Tube, Warm Tape, Warm Transformer, Gentle
Saturation). Guitar DI renders of each are in `build-rel/taper_spike/` (not committed).

1. **Wider per-clip dB taper + curve fixes for Tube, Diode, Bit Crusher.** One shared -24 dB
   floor left half the knob nearly silent (Brutal Fuzz 0.5% THD at 50%): the floor must be per
   clip.
2. **Taper for four types, a dry/wet fade for Tube, Diode, Bit Crusher.** Their low end becomes
   clean signal plus crunch (parallel distortion), not saturation.
3. **Dry/wet fade over the first 25% only.** Removes the cliff and nothing else: above 25% the
   knob is today's (Tube stuck at 4-7% THD).
4. **Approach 1 with per-clip floors plus a 10% fade-in (chosen).** Closest to Saturn's curve
   shape on every paired type (log-THD fit, lower is better: Tube 2.9 against 5.7 today, Tape 3.1
   against 5.8, Fuzz 3.8 against 4.6, Diode 6.1 against 11.1, Transformer 16.3 against 25.8);
   starts clean, never runs backwards; much more responsive to playing harder (Tape THD at -6
   dBFS is 22x that at -18). Cost: low and mid settings on every type are cleaner than today.

THD (%) at -18 dBFS, chosen variant against today:

| Knob | 0.5 | 10 | 30 | 50 | 100 |
|---|---|---|---|---|---|
| Brutal Fuzz, today / new | 2.1 / 0.0 | 6.9 / 0.8 | 13.8 / 1.8 | 17.5 / 8.7 | 23.5 / 23.5 |
| Tube, today / new | 4.6 / 0.0 | 4.3 / 0.4 | 4.0 / 0.6 | 4.2 / 1.3 | 7.3 / 7.8 |
| Diode, today / new | 2.5 / 0.0 | 3.5 / 0.1 | 6.7 / 1.0 | 10.7 / 1.2 | 20.5 / 19.6 |
| Decimator, today / new | 5.6 / 0.0 | 8.3 / 0.7 | 15.2 / 2.0 | 22.5 / 5.5 | 31.8 / 31.8 |

## The design (normal mode, EXTREME off)

1. **Drive taper, linear in dB, per clip.** `driveDb = F + (DRIVE_TOP_DB - F) * amount / 100`,
   `DRIVE_TOP_DB = 20 log10(4)` (today's 100%). The floor F (dB at 0%):

   | Brutal Fuzz | Tube | Bit Crusher | Tape | Transformer | Diode | Decimator |
   |---|---|---|---|---|---|---|
   | -6 | -6 | 0 | -6 | -18 | -18 | -12 |

   Bit Crusher keeps a 0 dB floor: its knob moves the bit depth instead (item 4).
2. **Makeup below unity.** While the drive is below 1, the clip's output is divided by it, so
   turning down cleans the sound without making it quieter. Brutal Fuzz's analog noise is scaled
   by the same amount, so the makeup does not lift it.
3. **Fade-in.** The clip's wet share is `smoothstep((amount - 0.5) / 9.5)`, multiplied into the
   Distortion Mix, so 0.5% is the dry signal and 10% is fully wet. The 0.5% true-bypass threshold
   stays. With auto-gain off, each clip's own gain (its pre-gain times its level normalisation,
   up to about +16 dB today at 0.5%) now arrives across the first 10% instead of at once; levelling
   that is a later step if it matters in listening.
4. **Curve fixes, which follow the knob:**
   - Tube: the negative half's slope at zero matches the positive half's
     (`tanh(y * 1.6 * posClipThreshold / 0.9) * 0.9`), so its asymmetry grows with level.
   - Diode: a continuous dead zone, `y * (1 - d)` inside `|y| < 0.05`, `y - sign(y) * 0.05 * d`
     outside, depth `d = 0.3 * amount / 100` (today's 0.3 at 100%).
   - Bit Crusher: steps `32 * 2^(7 * (1 - amount / 100))` (4096 at 0%, today's 32 at 100%).
5. **Per sample.** The drive keeps its block ramp; the fade, Diode depth and bit depth take the
   per-sample amount (`SampleControls::distortionParam`, already LFO-modulated), so automation and
   the LFO glide.
6. **EXTREME is untouched:** today's `1 + amount/100 * 3` times the push, today's curves, no fade.
   Toggling it switches curve and drive mapping; the drive ramps over a block as it does now.
7. **Existing sessions and presets keep their drive.** State version 5: a state older than 5
   with EXTREME off and amount >= 0.5 gets the knob position that gives its old drive,
   `new = 100 * (20 log10(1 + old * 3 / 100) - F) / (DRIVE_TOP_DB - F)` for its clip type, at
   least 10% so it is never inside the fade (only Bit Crusher, floor 0, gets there: old values
   below 5.8% would land at 1-10%; every other type lands at 34% or more). EXTREME states keep
   their value, and so do states naming a NAM profile (`namProfilePath` not empty): Distortion
   Amount drives the profile on its own curve, which does not change. The non-EXTREME factory presets
   get the same conversion, written into `FactoryPresets.h`. Host automation lanes in old projects
   are not converted; they play through the new taper.
8. **Single source.** The mapping, floors, fade, curve settings and migration live in a pure
   header (`Source/DriveTaper.h`, constants in `DSPConstants`), unit-tested on its own, like
   `ShapeFilter.h`.

## Decided by the builder (calls made here, open to the owner)

- The parameter default stays 20%: a fresh instance is gentle (Brutal Fuzz about 1% THD at -18
  dBFS), the direction asked for.
- Randomize keeps its 0-100 range.
- The floors are the spike's; a listening pass may move them. They are constants, and the tests
  check the properties below, not exact THD values.

## How it is checked

- Unit tests on `DriveTaper.h`: the taper hits `DRIVE_TOP_DB` at 100% on every clip, is monotonic,
  the fade is 0 at 0.5% and 1 at 10%, the migration round-trips the old drive.
- Processor tests per clip type at -18 dBFS: THD at 0.5% < 0.1%, at 10% < 1.5% (Bit Crusher,
  floor 0 dB, < 3%), never falls by
  more than measurement noise as the knob rises, and at 100% matches today within 1% THD; with auto-gain off, crossing 0.4 -> 0.5% moves the
  level < 0.1 dB and no 0.25% step of the knob moves it more than 1 dB. Tube at -30 dBFS, 10%: THD < 0.5%.
- EXTREME on: output identical to today's (a golden case already covers it).
- Migration: a version-4 state on each clip type restores to the same drive; an EXTREME one
  keeps its amount.
- Golden references regenerated for the cases with EXTREME off; the PR says why.
- `DistortionMeasure --test drive` and a Saturn knob sweep in `compare_saturn.py` re-run, results
  in `docs/MEASUREMENTS.md`.
