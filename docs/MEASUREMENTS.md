# Measurements: aliasing, drive curve and low end

Objective measurements of Sledge's distortion, made with `DistortionMeasure`
(`Source/Tools/MeasureHarness.cpp`; the analysis is `Source/Tools/Measure.h`, unit-tested
as "Measure Analysis"). First run 2026-12-04 on `main` at `64c973e`, 44.1 kHz. Raw data:
`docs/measurements/*.csv`. The same tests run on Saturn 2 through a host-side script; see
"Against Saturn 2" below and under "Low end".

```bash
cmake --build build-rel --target DistortionMeasure        # a Release build: ~30 s for a full run
DistortionMeasure --test aliasing --out measure           # clip x Off/2x/4x x 1-15 kHz tones
DistortionMeasure --test drive --out measure              # clip x -24/-12/-6 dBFS x drive 0..100
DistortionMeasure --test drive --autogain off --out measure
DistortionMeasure --test lowend --levels -12,-6 --out measure   # clip x Sub Guard x 40-250 Hz tones
DistortionMeasure --help                                   # tones, levels, drives, Shape, Sub Guard, mixes...
python scripts/compare_saturn.py --out build-rel/saturn_sweep --sweep   # THD by knob, Sledge vs Saturn 2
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

### The 0.5% true-bypass threshold is a cliff (fixed)

Fixed by the gentle taper ("Gentle drive" below); this is the "before". Below 0.5% Distortion Amount the plugin is bit-clean; at 0.5% the whole chain switches in at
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

- **Tube at quiet input does not respond to the knob** (fixed): about 4-5% THD from 0.5 to
  100%. Its two halves had different slopes at zero (1.6 x 0.85 against 1.2 x 0.9), a fixed
  4.9% of 2nd harmonic at any level.
- **Bit Crusher at quiet input runs backwards** (fixed): 16.5% at 0.5%, 3.9% at 50%.
- **Tape is nearly clean below -12 dBFS** whatever the knob says.
- The first 10% of the knob changes THD little on most types; most of the change is in
  10-50%.

### Gentle drive (fixed)

Distortion Amount now builds up like Saturn 2's drive (design and spike:
`docs/plans/2026-12-05-gentle-drive-design.md`). In normal mode the drive runs linear in dB
from a per-clip floor at 0% to today's 4x at 100% (`Source/DriveTaper.h`); below unity the
output is lifted back; the clip, and the transient tamer with it, fades in from the dry signal
between 0.5% and 10%; Tube's halves match at zero, Diode's dead zone is continuous and deepens
with the knob, and the knob sets Bit Crusher's steps. EXTREME keeps the old mapping and curves.

THD (%) at 1 kHz, -18 dBFS, auto-gain on, each Sledge type under its Saturn pair
(`compare_saturn.py --sweep`; `knob_sweep.csv`, `saturn2_knob.csv`):

| Knob % | 0.5 | 5 | 10 | 20 | 30 | 50 | 70 | 100 |
|---|---|---|---|---|---|---|---|---|
| Saturn Heavy Saturation | 1.8 | 2.5 | 3.7 | 7.3 | 13.2 | 28.6 | 40.1 | 45.3 |
| **Brutal Fuzz** (was 2.1 / 3.9 / 6.9 / 11.0 / 13.8 / 17.5 / 20.2 / 23.5) | 0.0 | 0.5 | 0.8 | 1.2 | 1.8 | 8.7 | 15.5 | 23.5 |
| Saturn Warm Tube | 1.1 | 1.3 | 1.5 | 2.0 | 2.7 | 5.0 | 8.1 | 14.6 |
| **Tube Overdrive** (was 4.6 / 4.5 / 4.3 / 4.1 / 4.0 / 4.2 / 5.1 / 7.3) | 0.0 | 0.2 | 0.4 | 0.5 | 0.6 | 1.3 | 2.8 | 7.8 |
| **Bit Crusher** (was 4.7 / 3.7 / 3.0 / 3.0 / 4.2 / 7.8 / 11.4 / 16.5) | 0.0 | 1.7 | 2.5 | 3.3 | 4.2 | 6.6 | 10.0 | 16.5 |
| Saturn Warm Tape | 0.1 | 0.1 | 0.2 | 0.2 | 0.4 | 1.4 | 6.0 | 30.4 |
| **Tape Saturation** | 0.0 | 0.0 | 0.0 | 0.0 | 0.1 | 0.4 | 1.3 | 10.1 |
| Saturn Warm Transformer | 0.0 | 0.0 | 0.0 | 0.0 | 0.0 | 0.7 | 18.1 | 41.6 |
| **Transformer Saturation** | 0.0 | 0.1 | 0.1 | 0.1 | 0.1 | 0.3 | 2.4 | 15.0 |
| Saturn Gentle Saturation | 0.1 | 0.1 | 0.1 | 0.2 | 0.3 | 1.2 | 4.8 | 28.8 |
| **Diode Clipper** | 0.0 | 0.0 | 0.1 | 0.3 | 1.0 | 1.2 | 2.7 | 19.6 |
| **Decimator** | 0.0 | 0.5 | 0.7 | 1.2 | 2.0 | 5.5 | 12.9 | 31.8 |

- **No cliff.** `DistortionMeasure --test drive` (`drive_curve_gentle.csv`, and
  `drive_curve_gentle_autogain_off.csv`): THD at 0.5% is 0.00% and the 0.4 -> 0.5% level step
  0.00 dB on every type, at -24 / -12 / -6 dBFS, auto-gain on or off. A first build left a
  3.2 dB drop at -6 dBFS with auto-gain off (the tamer compressed the clip's dry share); the
  tamer now fades in with the clip.
- **More touch.** At knob 50, Tape's THD is 22x higher at -6 dBFS than at -18, against 5x
  before: the knob sets less of the sound and playing harder more.
- **The top is unchanged**: 100% gives today's drive, within 0.5% THD (Tube and Diode differ
  slightly, from their curve fixes).
- **Still open:**
  - Tube still leads with the 3rd harmonic at mid settings (Saturn's Warm Tube leads with the
    2nd).
  - Sledge's 100% is milder than Saturn's (Tape 10% against 30% at -18 dBFS).
  - With auto-gain off, each clip's own gain (up to about +12 dB on Diode) now arrives across
    the first 10%. On a hot input it reaches the output limiter there (Diode at -12 dBFS: 8%
    THD at 10%, mostly the limiter).
  - Decimator at 100% still folds its fundamental away on hot input (189% THD at -12 dBFS, as
    before).

## Low end (40-250 Hz, Sub Guard)

Run 2026-12-05 on `feat/measure-harness`, 44.1 kHz, 4x, auto-gain on. Raw data:
`lowend.csv` (seven clip types x Sub Guard off / 60 / 100 / 150 Hz x tones 40, 50, 60, 80,
100, 125, 160, 200, 250 Hz x drive 20 / 50 / 80 x input -12 / -6 dBFS).

```bash
DistortionMeasure --test lowend --levels -12,-6 --out measure
```

### Decimator cancelled its own bass (fixed)

The first run showed the Decimator's fundamental collapsing wherever its wet signal is summed
with a clean one. Its fold (`fmod(y + 2, 8) - 4`, offset by 2 rather than by the foldback)
turns a small `y` into `-y`: **the Decimator's output was polarity-inverted**. Alone that is
inaudible; summed with a dry path it cancels. 100 Hz tone, drive 20, -12 dBFS:

| Setting | Tube fundamental | Decimator fundamental, before the fix |
|---|---|---|
| Sub Guard at the tone's frequency | -0.3 dB | -69 dB (RMS -17 dB) |
| Global Mix 50% | -0.1 dB | -16 dB (1 kHz: -32 dB) |
| Distortion Mix 50% | THD 5.2 -> 3.8% | THD 28 -> 36% (auto-gain hid the level loss) |

Sub Guard is on at 60 Hz by default, so a default Decimator lost its fundamental at 60 Hz
and lost level from about 40 to 100 Hz; the EXTREME preset (Decimator, Sub Guard 120 Hz)
lost it around 120 Hz. **Fixed** by negating the Decimator's output, which leaves its curve
and spectrum alone. `ClipPolarityTests` holds every clip type to within 3 dB of its fundamental
at Mix 50% and at the crossover; `golden_clip_decimator` was regenerated. The tables below are
the run after the fix.

### Full range: the drive does not care about frequency

With Sub Guard off, THD is flat from 40 to 250 Hz on every clip type: within 0.7% (absolute)
across the nine tones at any drive and level. An 808 at 40 Hz distorts exactly as hard as a
250 Hz note; nothing in the drive path tilts the low end.

### Sub Guard: where the distortion fades out

THD with Sub Guard on, as a share of the full-range THD at the same tone, drive and level
(median over seven clip types x three drives x two levels):

| Sub Guard | 40 Hz | 50 Hz | 60 Hz | 80 Hz | 100 Hz | 125 Hz | 160 Hz | 200 Hz | 250 Hz |
|---|---|---|---|---|---|---|---|---|---|
| 60 Hz | 3% | 23% | 57% | 93% | 99% | 100% | 100% | 100% | 100% |
| 100 Hz | 0% | 0% | 1% | 16% | 58% | 88% | 98% | 100% | 100% |
| 150 Hz | 0% | 0% | 0% | 0% | 4% | 21% | 69% | 93% | 99% |

- **The crossover is sharp**: distortion goes from near nothing to full over about one
  octave centred on the knob's frequency. At the frequency itself a tone keeps about 60% of
  its full-range THD (the drive sees it 6 dB down, and the clean half dilutes the result).
- **The fundamental keeps its level**: within -0.8 / +0.2 dB of the input on six clip types at
  every tone and crossover, RMS within 0.33 dB, so the bands sum in phase. The Decimator's
  own fold costs it up to 12 dB of fundamental at -6 dBFS / drive 80 (harmonics 3x the
  fundamental), the same with Sub Guard off; Sub Guard adds nothing to that.
- **Below the crossover, a little grit leaks through on the hard clip types.** The drive's
  input is only half the crossover (one 4th-order Butterworth high-pass, -24 dB an octave
  down), so a sub still feeds the drive a small signal. Clip types that change small signals
  most turn it into audible harmonics: an octave below the crossover, Bit Crusher stays at
  2.6-3.1% THD (its 6-bit steps), Diode at 0.8-1.2% (its dead zone), Brutal Fuzz up to 3.2%
  at 40 Hz under a 60 Hz crossover; Tape and Transformer are clean (under 0.1%).

### Against Saturn 2

```bash
python scripts/compare_saturn.py --out build-rel/saturn_lowend --freqs 40,50,60,80,100,125,160,200,250
```

The same five pairings and THD-matched drives as the guitar-DI comparison below (matched on
1 kHz at -12 dBFS), then each of the nine tones at -12 and -6 dBFS through Saturn's single
band, Sledge with Sub Guard off, and Sledge at its 60 Hz default. The VST3 measures what
`DistortionMeasure` measures in-process. Raw data: `saturn2_lowend.csv`.

THD (%) at 40 / 80 / 250 Hz, -6 dBFS, drive 50 (Sledge Sub Guard off / Saturn), and the
fundamental's level at 40 Hz relative to 250 Hz:

| Sledge (Saturn) | Sledge THD | Saturn THD | Sledge 40 vs 250 Hz | Saturn 40 vs 250 Hz |
|---|---|---|---|---|
| Brutal Fuzz (Heavy Saturation) | 30.4 / 30.2 / 30.1 | 32.2 / 32.2 / 32.2 | -0.3 dB | 0.0 dB |
| Tube Overdrive (Warm Tube) | 15.5 / 15.2 / 15.1 | 15.3 / 16.2 / 17.9 | -0.3 dB | +1.8 dB |
| Tape Saturation (Warm Tape) | 15.1 / 14.8 / 14.7 | 22.8 / 23.8 / 26.4 | -0.3 dB | +1.9 dB |
| Transformer Saturation (Warm Transformer) | 25.2 / 25.0 / 24.9 | 30.9 / 26.3 / 30.0 | -0.3 dB | +0.3 dB |
| Diode Clipper (Gentle Saturation) | 30.6 / 30.4 / 30.4 | 36.2 / 36.2 / 36.2 | -0.3 dB | 0.0 dB |

(All 15 pairings x 2 levels in `saturn2_lowend.csv`; the pattern holds at every drive.)

- **Sledge has no low-end voicing of its own.** Every clip type distorts 40 Hz exactly as it
  distorts 250 Hz, and passes it at the same level (0.3 dB lower at 40 Hz on every clip type
  and setting; not traced). Its only low-end control is Sub Guard, which is an on/off split.
- **Saturn's "Warm" styles are frequency-dependent.** Warm Tube and Warm Tape lift the bass
  (the 40 Hz fundamental comes out 1.3-1.9 dB louder than 250 Hz) and distort it 10-25% less
  (Tape 22.8% at 40 Hz against 26.4% at 250 Hz): a gentle tilt, so lows stay fuller and
  cleaner without a crossover. Warm Transformer does the opposite at the bottom: THD is
  lowest around 80 Hz and 9-18% higher at 40 Hz (30.9 against 26.3% at drive 50, -6 dBFS),
  like a real transformer's core saturating on lows. Heavy and Gentle Saturation are flat,
  as Sledge is.
- **By default (Sub Guard 60 Hz) Sledge keeps a 40 Hz sub almost clean** (0-3% THD, against
  Saturn's 4-39% on one band). Saturn reaches that only with a second band; Sledge reaches
  Saturn's gentler tilt not at all.
- Levers, if the "Warm"-style behaviour is wanted: a gentle low-shelf before the drive with
  its inverse after (the Clean Boost emphasis pattern, pointing down), per clip type, would give
  Tube and Tape Saturn's tilt; a level-dependent low-frequency push into Transformer would give
  its core saturation.

## Against Saturn 2 (guitar DI)

First run 2026-12-05 on `feat/measure-harness` (with the auto-gain fix), Windows, 44.1 kHz,
FabFilter Saturn 2 as installed. Raw data: `saturn2_tones.csv`, `saturn2_di.csv`.

```bash
pip install pedalboard numpy scipy soundfile pyloudnorm
cmake --build build-rel --target Distortion_VST3
python scripts/compare_saturn.py --out build-rel/saturn_compare --di riff.wav --di take.wav:30:30
```

`scripts/compare_saturn.py` hosts both plugins through pedalboard and runs the same tone
analysis as `Measure.h`. Sledge's VST3 measures here exactly as `DistortionMeasure` measures
it in-process: 15 of 15 THD points (five clip types x drive 10/50/80) agree to 0.1%.

**Method.** Five pairings by name (table below). Each plugin is a single full-range stage:
Sledge with Sub Guard off (it defaults to 60 Hz), Shape flat, compression, Extreme and Clean
Boost off, auto-gain on, 4x; Saturn with one band, tone flat, dynamics 0, output 0 dB, High
Quality "Good". For each Sledge drive (20 / 50 / 80) Saturn's drive is bisected until its
THD on a 1 kHz sine at -12 dBFS matches. Two guitar DIs (a 25 s riff and 30 s of a second
take, both from Model 51 X's comparison material) then go through both. Renders are
loudness-matched at -18 LUFS for listening and spectra; there is no cab, so the top octave
weighs more than it would through a speaker.

Two traps the script handles: pedalboard refuses Sledge's `.vst3` bundle as "unsupported
plugin format or scan failure" but loads the binary inside it (`--sledge`, the default),
and with Settings > Recall Profile on, a new instance loads the last NAM profile at its
first prepare (pedalboard prepares on load), so every clip type measures as that profile.
The script restores a state without a profile (`scripts/sledge_state.py`) and asserts the
clip type changes the sound.

### THD (%) at 1 kHz by input level, drive matched at -12 dBFS

| Sledge | Saturn 2 | Sledge -24 / -12 / -6 dBFS | Saturn -24 / -12 / -6 dBFS |
|---|---|---|---|
| Brutal Fuzz 20 | Heavy Saturation 31.7% | 1.3 / 20.6 / 24.7 | 9.1 / 20.6 / 27.1 |
| Brutal Fuzz 80 | Heavy Saturation 43.7% | 12.1 / 30.0 / 33.4 | 17.3 / 30.0 / 35.3 |
| Tube Overdrive 20 | Warm Tube 29.3% | 4.8 / 5.2 / 8.3 | 1.4 / 5.2 / 7.9 |
| Tube Overdrive 80 | Warm Tube 77.5% | 4.1 / 14.9 / 20.6 | 5.7 / 14.9 / 27.8 |
| Tape Saturation 20 | Warm Tape 52.1% | 0.1 / 7.3 / 11.1 | 0.4 / 7.3 / 25.2 |
| Tape Saturation 80 | Warm Tape 60.4% | 0.7 / 14.5 / 18.8 | 0.7 / 14.5 / 30.6 |
| Transformer Saturation 20 | Warm Transformer 51.0% | 0.4 / 11.2 / 16.8 | 0.0 / 11.2 / 27.2 |
| Transformer Saturation 80 | Warm Transformer 62.1% | 3.5 / 24.7 / 30.0 | 0.4 / 24.7 / 36.1 |
| Diode Clipper 20 | Gentle Saturation 64.3% | 2.5 / 15.7 / 22.5 | 0.7 / 15.7 / 31.4 |
| Diode Clipper 80 | Gentle Saturation 82.2% | 5.6 / 30.2 / 34.6 | 2.7 / 30.2 / 39.0 |

(Drive 50 sits between; all 15 rows in `saturn2_tones.csv`.)

- **Sledge responds less to playing harder.** From -12 to -6 dBFS on Tape, Transformer and
  Diode, Saturn's THD rises 1.3-3.5x (Tape 7 -> 25%, Transformer 11 -> 27%) and Sledge's
  1.15-1.5x (7 -> 11%, 11 -> 17%); Fuzz and Tube are closer (Tube 50: 2.2x against 1.5x). The
  match level is exactly the transient tamer's threshold (-12 dB, 2.5:1, before the drive),
  so the tamer is the likely cause: it compresses the input that sets the distortion, which
  steadies 808s but flattens a guitar's touch. Worth measuring with the tamer bypassed.
- **Sledge's Tube does not clean up when quiet** (4.8% at -24 dBFS against Saturn's 1.4%),
  the fixed floor seen above. Brutal Fuzz is the reverse: cleaner than Heavy Saturation
  when quiet (1.3 against 9.1%).

### Harmonics and aliasing

dBc at -12 dBFS, drive 50 (Sledge / Saturn); alias = worst product folded below 15 kHz
from a 5 kHz tone at -6 dBFS (Sledge 4x, Saturn "Good"):

| Sledge (vs Saturn) | H2 | H3 | H4 | H5 | Alias |
|---|---|---|---|---|---|
| Brutal Fuzz (Heavy Saturation) | none / none | -12 / -13 | none / none | -20 / -20 | -54 / -64 |
| Tube Overdrive (Warm Tube) | -35 / -25 | -20 / -22 | -45 / -31 | -38 / -64 | -89 / -95 |
| Tape Saturation (Warm Tape) | none / none | -19 / -18 | none / none | -29 / -60 | -64 / -86 |
| Transformer Saturation (Warm Transformer) | none / -45 | -15 / -15 | none / -35 | -26 / -31 | -84 / -74 |
| Diode Clipper (Gentle Saturation) | -40 / none | -13 / -12 | -48 / none | -22 / -24 | -66 / -79 |

("none" = below -110 dBc: a symmetric curve.)

- **Sledge's Tube is odd-led**: at drive 20 its 3rd harmonic (-26 dBc) is 13 dB over its 2nd
  (-39); Saturn's Warm Tube is the textbook opposite (2nd -26, 3rd -48). They converge at drive
  80. If Tube should sound like a tube, more asymmetry at low drive is the lever.
- **Sledge's Transformer is perfectly symmetric** (no even harmonics); Saturn's has a 2nd at
  -32 to -45 dBc. **Sledge's Diode is asymmetric** (2nd at -40), Saturn's Gentle Saturation
  is not. **Sledge's Tape has a far stronger 5th** (-29 against -60 dBc): a harder knee.
- **Aliasing**: Saturn is 10-30 dB cleaner on Brutal Fuzz, Tape and Diode, the three this
  page already flags; Sledge is cleaner on Transformer. Supports ADAA or 8x for those three.

### Guitar DI

Mean of both takes. Level change = output minus input loudness. Tone = Sledge minus
Saturn per band, both loudness-matched (dB).

| Sledge | Level change (LU), Sledge / Saturn | 3-6 kHz | 6-12 kHz | 12-20 kHz |
|---|---|---|---|---|
| Brutal Fuzz 20 / 80 | -0.2 / -0.2, -0.4 / -1.9 | -2.8, -2.1 | -3.1, -4.9 | -0.7, -5.0 |
| Tube Overdrive 20 / 80 | -0.1 / +0.9, -0.2 / +3.2 | +2.1, +1.3 | +0.1, +0.1 | -0.4, -1.2 |
| Tape Saturation 20 / 80 | -0.1 / +1.2, -0.2 / +1.2 | -0.6, +1.4 | +0.1, +2.3 | +0.8, +4.1 |
| Transformer Saturation 20 / 80 | -0.1 / -0.3, -0.3 / -0.5 | -0.6, +1.0 | -1.1, -0.5 | -1.3, -1.5 |
| Diode Clipper 20 / 80 | -0.2 / +0.7, +0.8 / +2.1 | +1.7, +1.2 | +8.6, +3.6 | +17.1, +11.0 |

- **Auto-gain holds the DI's loudness** within 0.4 LU on every pairing but Diode 80 (+0.8);
  Saturn, which has none, moves -1.9 to +3.2 LU at the same distortion.
- **Below 3 kHz the two agree** within about 1 dB on every pairing (Sledge Tape and Tube
  carry 1-1.6 dB less under 100 Hz); the differences are all in the top octaves.
- **Diode is much fizzier** than Gentle Saturation: +4 to +17 dB above 6 kHz, the hard knee's
  upper harmonics plus its aliasing. Gentle Saturation may be too soft a partner; listen
  before calling it a fault. **Brutal Fuzz is darker** than Heavy Saturation (-2 to -5 dB
  above 3 kHz); **Tape gets brighter with drive** (+4 dB above 12 kHz at 80).
- Short-term dynamics (spread of 50 ms RMS) agree within 1.2 dB, and crest factor within
  ~2 dB, except Tube: Sledge's peaks sit 1.8-3.5 dB lower than Warm Tube's at equal
  loudness (`saturn2_di.csv`).

Listening: the renders (`build-rel/saturn_compare/audio/`, not committed) are named
`<take>__<clip><drive>__<plugin>.wav`, all at -18 LUFS.

## Next

- Listen to the Saturn renders; decide whether Tube should lead with the 2nd harmonic,
  whether the tamer should sit out of the drive's level path (touch sensitivity), and
  whether Diode's top end is character or a fault.
- Listen to the gentle drive in a host (Tube and Diode at 1-30% differ most from before) and
  settle the per-clip floors (`DRIVE_FLOOR_DB`).
- Decide ADAA or 8x for Brutal Fuzz / Diode / Tape (Saturn's numbers say it is reachable).
- Low end: decide whether Tube and Tape should get a "Warm"-style bass tilt (Saturn's lift
  and lighter bass distortion) and Transformer its low-frequency push, or stay flat with
  Sub Guard as the only low-end control. Listen to the Decimator fix (Sub Guard on, Mix
  below 100%, the EXTREME preset).
- Not yet run against Saturn: bass DI (Sledge's main material, with Sub Guard on), other
  pairings (Saturn's amp styles), and Saturn's own High Quality settings.
- Not yet measured: intermodulation and Sub Guard on bass, transients and crest factor,
  aliasing at 48 / 96 kHz, EXTREME and Clean Boost.
