# Measurements: aliasing and drive curve

Objective measurements of Sledge's distortion, made with `DistortionMeasure`
(`Source/Tools/MeasureHarness.cpp`; the analysis is `Source/Tools/Measure.h`, unit-tested
as "Measure Analysis"). First run 2026-12-04 on `main` at `64c973e`, 44.1 kHz. Raw data:
`docs/measurements/*.csv`. The same tests are meant to be repeated on other distortions
(Saturn 2 first) through a host that loads them.

```bash
cmake --build build-rel --target DistortionMeasure        # a Release build: ~30 s for a full run
DistortionMeasure --test aliasing --out measure           # clip x Off/2x/4x x 1-15 kHz tones
DistortionMeasure --test drive --out measure              # clip x -24/-12/-6 dBFS x drive 0..100
DistortionMeasure --test drive --autogain off --out measure
DistortionMeasure --help                                   # tones, levels, drives, Shape, Sub Guard...
```

## Method

Each point renders a sine on a fresh processor (seeded noise, so runs repeat), warms up
1 s and analyses 65536 samples of the left channel. The tone sits exactly on an odd FFT
bin, so with a rectangular window every product lands on one exact bin and can be named:
fundamental, harmonic (k·f below Nyquist), **alias** (k·f above Nyquist folded back, orders
up to 16x the sample rate), or noise (everything else). Both mixes are 100%; everything
else is at its default (auto-gain on, oversampling 4x unless the test sweeps it).

"Audible" aliases are folds landing below 15 kHz. The total is dominated by harmonics just
above Nyquist leaking through the downsampler's transition band (a 7.5 kHz tone's 3rd
harmonic, 22.5 kHz, comes out at 21.6 kHz), which is barely audible; folds into the band
below are inharmonic grit you hear.

## Aliasing (drive 80, input -6 dBFS)

Worst single alias below 15 kHz, dBc (relative to the fundamental; lower is cleaner):

| Clip | 1 kHz Off | 1 kHz 4x | 5 kHz 4x | 7.5 kHz 4x | 10 kHz 4x | 15 kHz 4x |
|---|---|---|---|---|---|---|
| Brutal Fuzz | -55.5 | -81.0 | -56.0 | -47.1 | -37.8 | -29.0 |
| Tube | -83.4 | -108.1 | -86.2 | -75.9 | -70.3 | -56.0 |
| Bit Crusher | -56.6 | -61.4 | -59.3 | -54.2 | -61.0 | -38.3 |
| Tape | -61.8 | -86.2 | -61.8 | -51.0 | -59.0 | -38.0 |
| Transformer | -76.6 | -105.5 | -78.3 | -73.0 | -61.7 | -38.3 |
| Diode | -68.6 | -75.2 | -68.5 | -68.5 | -53.5 | -32.3 |
| Decimator | -47.3 | -69.2 | -47.4 | -33.2 | -26.1 | -11.5 |

- **4x matters.** With oversampling Off, every clip type aliases at -10 to -25 dBc from a
  5 kHz tone up; 4x buys 20-50 dB.
- **Tube and Transformer are clean** at 4x (below -60 dBc up to 10 kHz).
- **Brutal Fuzz, Diode and Tape alias audibly at 4x** on bright, hot material (-38 to
  -56 dBc from 5-10 kHz tones). Their hard knees make harmonics that 4x cannot hold.
  Candidates: antiderivative anti-aliasing (ADAA) in these clippers, or an 8x option.
- **Bit Crusher and Decimator alias by design** (sample-rate reduction is aliasing); their
  numbers are character, not defects. Decimator's harmonics exceed its fundamental.
- **Transition-band leak**: at 4x, the loudest fold overall is -17 to -21 dBc for most clip
  types, just under Nyquist (21.6 kHz from a 7.5 kHz tone). Inaudible, but it is energy a
  steeper downsampling filter would remove.

## Drive curve (1 kHz, 4x)

### The 0.5% true-bypass threshold is a cliff

Below 0.5% Distortion Amount the plugin is bit-clean; at 0.5% the whole chain switches in at
full character. With auto-gain off, the first 0.1% of knob travel jumps the level by up to
16 dB and THD from 0 to several percent:

| Clip | Jump at 0.4 -> 0.5% (-24 / -12 / -6 dBFS in) | THD at 0.5% (-24 / -12 / -6) |
|---|---|---|
| Brutal Fuzz | +10.4 / +7.3 / +2.3 dB | 0.6 / 14.7 / 18.9 % |
| Tube | +6.5 / +5.3 / +1.5 dB | 4.9 / 3.9 / 4.5 % |
| Diode | +13.8 / +11.9 / +6.4 dB | 4.8 / 7.8 / 15.2 % |
| Decimator | +16.2 / +12.1 / +6.6 dB | 1.6 / 17.1 / 24.8 % |

(Full table for all seven clip types: `drive_curve_autogain_off.csv`.) There is no gentle
start: the knob's lowest active position already distorts at several percent THD. A taper
that starts near unity gain, or a dry crossfade over the first few percent, would make
the bottom of the knob usable and remove the jump.

### Auto-gain on: hot signals dropped 3-5 dB at the threshold (fixed)

With auto-gain on (the default) the level is flat across the knob for inputs up to -12 dBFS
peak, but louder inputs come out quieter as soon as the drive engages, on every clip type:

| Input peak | -18 | -12 | -9 | -6 | -3 dBFS |
|---|---|---|---|---|---|
| Drop at 0.4 -> 0.5% (Tube, RMS) | 0.0 | 0.0 | 0.8 | 3.2 | 5.0 dB |

This is the pre-distortion transient tamer (-12 dB threshold, 2.5:1, hardcoded): it
compresses the drive input, and auto-gain matches the output to that *tamed* level, not to
the plugin's input. The predicted reduction (3.6 dB at -6, 5.4 dB at -3) matches. It is very
likely the "crossing drive 0.5% jumps ~1.7x peak" known issue (4.3 dB peak = 1.64x).

**Fixed** on `feat/measure-harness`: auto-gain now takes its reference before the tamer.
Re-measured with `--levels -18,-12,-6,-3`, the output RMS stays within 0.3 dB of the input
RMS at every drive on six clip types; Decimator still loses up to 2.8 dB at high drive on
hot input (not yet looked into). Peak
steps of up to 1.2 dB remain at 0.5%: clipping lowers the crest factor, so at equal RMS the
peak falls. `AutoGainLevelTests` holds the level. `drive_curve.csv` is the "before" run;
`drive_curve_fixed.csv` the run after the fix.

### Knob range per clip type

THD (%) at drive 0.5 / 10 / 50 / 100, auto-gain on:

| Clip | -24 dBFS in | -12 dBFS in | -6 dBFS in |
|---|---|---|---|
| Brutal Fuzz | 0.6 / 0.9 / 6.0 / 14.6 | 14.7 / 18.0 / 26.3 / 31.8 | 18.9 / 22.1 / 30.1 / 35.0 |
| Tube | 4.9 / 4.8 / 4.4 / 4.0 | 3.9 / 4.2 / 10.0 / 17.8 | 4.5 / 6.1 / 15.1 / 23.6 |
| Bit Crusher | 16.5 / 11.4 / 3.9 / 5.3 | 5.2 / 8.4 / 22.1 / 31.4 | 9.7 / 14.0 / 28.9 / 35.9 |
| Tape | 0.0 / 0.0 / 0.3 / 1.1 | 1.1 / 3.7 / 12.2 / 16.5 | 5.1 / 8.9 / 14.7 / 21.6 |
| Transformer | 0.1 / 0.2 / 1.7 / 4.9 | 5.2 / 8.1 / 19.1 / 27.5 | 9.2 / 13.1 / 24.9 / 32.4 |
| Diode | 4.8 / 3.2 / 3.3 / 7.3 | 7.4 / 11.4 / 24.9 / 32.5 | 12.9 / 18.1 / 30.4 / 36.4 |

- **Tube at quiet input does not respond to the knob**: about 4-5% THD from 0.5 to 100%;
  the knob only changes level there. Its asymmetric bias seems to set a fixed floor of
  2nd harmonic.
- **Bit Crusher at quiet input runs backwards** (16.5% at 0.5%, 3.9% at 50%).
- **Tape is nearly clean below -12 dBFS** whatever the knob says.
- The first 10% of the knob changes THD little on most types; most of the change is in
  10-50%.

## Next

- Compare with Saturn 2 through a host-side measurement tool (Saturn runs only on the
  owner's Mac / PC).
- Decide the fixes: auto-gain reference vs the tamer (smallest, removes a known issue),
  the drive taper at the bottom of the knob, ADAA for Brutal Fuzz / Diode / Tape.
- Not yet measured: intermodulation and Sub Guard on bass, transients and crest factor,
  aliasing at 48 / 96 kHz, EXTREME and Clean Boost.
