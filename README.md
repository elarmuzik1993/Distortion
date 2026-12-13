<div align="center">

<img src="docs/images/logo.png" alt="Monolit Beatz" width="380">

# Sledge Distortion

**A distortion you shape by hand.** Draw the EQ curve straight onto the
oscilloscope instead of hunting through menus and numeric fields.

by **[Monolit Beatz](https://monolitbeatz.com)**

[![Build](https://github.com/elarmuzik1993/Distortion/actions/workflows/build.yml/badge.svg)](https://github.com/elarmuzik1993/Distortion/actions/workflows/build.yml)
[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-c9184a.svg)](LICENSE)
![Platforms](https://img.shields.io/badge/platforms-Windows%20%7C%20macOS%20%7C%20Linux-343a40)
![Formats](https://img.shields.io/badge/formats-VST3%20%7C%20AU%20%7C%20Standalone-343a40)

<img src="docs/images/interface-eq-lfo-compression.png" alt="Sledge Distortion plugin interface with the graphic EQ drawn over the oscilloscope, plus the LFO and compression panels open" width="880">

<sub>The graphic EQ curve drawn over the oscilloscope, with the LFO and compression panels open</sub>

<br><br>

<img src="docs/images/interface-compact.png" alt="Sledge Distortion in its compact view: oscilloscope and the main control row" width="880">

<sub>Compact view: just the oscilloscope and the main controls</sub>

<br><br>

<img src="docs/images/in-fl-studio.png" alt="Sledge Distortion running as an insert effect in FL Studio" width="880">

<sub>Running as an insert in FL Studio</sub>

</div>

---

Sledge is a free, GPL-licensed distortion plugin built on [JUCE](https://juce.com).
Seven clip characters from tube warmth to outright destruction, or your own
[Neural Amp Modeler](https://www.neuralampmodeler.com) captures, an
LA2A-style optical compressor, tempo-syncable LFO routing, and a 31-band graphic
EQ you *draw* with the mouse — all in front of an oscilloscope that shows you
what you just did to the waveform.

It runs as **VST3** on Windows, macOS and Linux, plus **AU** and a **standalone
app** on macOS.

## Install

Grab the build for your platform from the
[latest release](https://github.com/elarmuzik1993/Distortion/releases/latest).
**[`INSTALL.md`](INSTALL.md) is the step-by-step guide** — per-platform
instructions, how to get past the unsigned-build prompts, and how to verify your
download against `SHA256SUMS`.

| Platform | What to run | Where it lands |
|---|---|---|
| **Windows** | `SledgeDistortion-<version>-Windows.exe` | `%CommonProgramFiles%\VST3\` |
| **macOS** | `SledgeDistortion-<version>-macOS.pkg` | VST3, AU → `/Library/Audio/Plug-Ins/`, app → `/Applications` |
| **Linux** | unpack the `.tar.gz` | `~/.vst3/` |

The Windows installer replaces any previous version cleanly and installs the
Microsoft VC++ runtime if the machine is missing it — required on clean
Windows 10 installs. The plain ZIP avoids the SmartScreen prompt and carries the
same runtime installer (`vc_redist.x64.exe`); run it if the plugin does not load.

> **Builds are currently unsigned.** On Windows, SmartScreen shows an
> "unrecognised app" warning — **More info → Run anyway**, or use the ZIP, which
> avoids the prompt entirely. On macOS, open the `.pkg` once through **System
> Settings → Privacy & Security → Open Anyway** (right-click → **Open** before
> macOS 15); the installer does the rest. [`INSTALL.md`](INSTALL.md) has the
> exact steps.
> Code-signing is wired into CI and switches on when the certificates exist.

Requires 64-bit Windows 10+, macOS 11+, or a Linux distro with ALSA. ARM64
Windows works through x64 emulation; macOS builds are universal (arm64 +
x86_64).

## Features

**Distortion engine** — 7 clip types (Brutal Fuzz, Tube Overdrive, Bit Crusher,
Tape Saturation, Transformer Saturation, Diode Clipper, Decimator), polyphase IIR
oversampling at Off/2×/4×, a steep 8th-order Sub Guard crossover split around
the drive (up to 200 Hz) that keeps your low end out of the distortion, parallel
Blend (parallel distortion), and true bypass below 0.5% drive. The clip-type column also carries
**EXTREME**, which pushes the drive a further 9 dB (and cracks the glass
artwork), and **BOOST**, a clean lift and pre-emphasis in front of the drive.
A new instance starts on Tube Overdrive at 20% Drive, so it does something
audible, and gentle, straight away.

**NAM profiles** — load your own `.nam` amp and pedal captures in
place of the clip types. The **PROFILE** button's arrows step through your
profile library, wrapping at the ends, and a card over the scope names each one
as it loads. A **CLIP / NAM** switch flips between the clip types and the loaded
profile in one click, with no reload and no click in the audio. You can drag
`.nam` files, or whole folders of them, straight onto the window; they are
copied into a Profiles folder next to your presets, so a project keeps working
if you move or delete the original download. Models run at the rate they were
trained at inside a resampler, so they sound the same at 44.1, 96 or 192 kHz,
captures that record their interface level are trimmed to match, and new
instances reopen your last profile (switch that off in Settings > Recall Profile).

**Free-draw graphic EQ** — draw a magnitude response directly on the scope and it
becomes a 31-band, 1/3-octave EQ (20 Hz–20 kHz, cuts to −24 dB, boosts to +12 dB)
at the output stage. The bands are fitted so what you hear follows what you drew, down
to a single-band notch or a steep low or high cut. The first and last dots are a
high-pass and a low-pass: drag one down to move its cutoff in. Fully
automatable, saved with presets, bit-transparent while flat, and one power button
mutes it click-free so you can A/B the curve you drew.

**Mono Input** — a bass or guitar on a single interface input lands on one side of a
stereo bus and plays out of one speaker. Sledge supports mono-in/stereo-out directly, and
where a host hands over a stereo bus anyway, the Mono Input switch in Settings centres the
source. It never engages on its own; when it spots a one-sided signal it just lights the
indicator in the title bar.

**Shape** — one bipolar knob that voices the sound toward Bark (a broad boost
around 600 Hz, with the top end eased back) or Scoop (a mid cut with a brighter
top). It acts both before the drive and, at up to three-quarter strength, on the harmonics the
drive creates, which is what makes it audible on near-sine 808s. The pre-drive
stage also runs in the true-bypass path, so Shape works as a tone control with
distortion and compression switched off. The v2.3 input filter is one switch
away: **Settings > Legacy Filter** turns the knob back into its cutoff, with the
High/Low/Band Pass picker below it, and Shape is off while it is on. Sessions
that used the old filter open with it on, so they sound as they did.

**Oscilloscope** — zero-crossing triggered so the waveform doesn't drift,
anti-alias decimated, and fed by a lock-free SPSC queue that never touches the
audio thread. One selector decides which overlay owns the surface: Off, XY Morph,
or the graphic EQ. The **XY Morph** pad shows what it is doing: a puck with
crosshairs, a short trail and a live readout of drive and Shape while you drag.
Switch the scope off and the window folds down to a compact strip with just the
controls.

**LFO modulation** — 5 waveforms (sine, triangle, square, saw, random S&H) into 5
destinations (Drive, Tone, Shape, Blend, output gain),
free-running 0.1–50 Hz or BPM-synced to the host from 1/1 to 1/32 including
triplets, with polarity invert. Modulated knobs pulse so you can see the routing.

**LA2A-style compression** — optical cell envelope simulation with
program-dependent RMS tracking, 3:1 and 12:1 ratios, and 15% tube harmonics.

**Signal integrity** — auto-gain compensation, harmonic density scaling to keep
2–5 kHz from turning harsh, DC blocking, ISP soft clipping at −0.3 dBFS, a −0.5
dBFS output ceiling as the last gain stage, a phase-aligned dry path with no comb
filtering at partial mix (optional linear-phase oversampling), and latency reported to the host for
PDC — re-imposed on the bypass path so toggling causes no timing jump.

16 factory presets. 7000+ test assertions, and every build is validated with
`pluginval` at strictness 10 on Windows, macOS and Linux, plus `auval` on macOS.

New to Sledge? The [User Guide](docs/USER_GUIDE.md) explains every control in plain
terms, with a quick start. See [`CHANGELOG.md`](CHANGELOG.md) for what changed in each
release.

## Build from source

You need CMake 3.22+ and a C++17 compiler. **JUCE 7.0.12 is fetched
automatically** at a pinned tag — you don't install it yourself.

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target Distortion_VST3
```

On Linux, install the JUCE build dependencies first (Debian/Ubuntu names):
`libasound2-dev libcurl4-openssl-dev libfreetype6-dev libx11-dev libxrandr-dev
libxinerama-dev libxcursor-dev libxext-dev`. On macOS
this produces a universal binary; add `-DCMAKE_OSX_ARCHITECTURES=arm64` for a
faster single-arch dev build. Run the tests with:

```bash
cmake --build build --target DistortionTests
./build/DistortionTests_artefacts/Release/DistortionTests
```

```
Source/
├── PluginProcessor.cpp/h    # Audio processing
├── PluginEditor.cpp/h       # GUI
├── FactoryPresets.h         # Factory bank (single source of truth)
├── Diagnostics/             # Anonymous bug reporting + usage ping (opt-out)
├── Tools/                   # Headless harnesses: render, soak, UI snapshot
├── Nam/                     # NAM profile playback + profile library
└── Tests/                   # 7000+ assertions
```

## Contributing

Contributions are welcome — bug reports, DAW compatibility results, fixes,
features. **[`CONTRIBUTING.md`](CONTRIBUTING.md)** covers setup, the test and
validation steps a PR needs to pass, and the handful of rules that are
load-bearing rather than stylistic (no allocation in `processBlock`, no locks in
the scope path, and a new dependency brings its licence notice with it).

If you're unsure whether an idea fits, open an issue and ask first — it's
cheaper than finding out in review. Starter-sized work gets labelled
`good first issue`.

There's a one-page [CLA](CLA.md) — you keep your copyright; it grants permission
to relicense the project if that's ever forced. Opening a PR means you agree to
it, and it isn't needed for typo or docs fixes.

## Privacy & bug reporting

Sledge Distortion can send **anonymous** bug reports (version, OS, host, sample
rate/block size, anomaly counts, a random install ID — no audio, no presets, no
file paths, no personal data) and an **anonymous daily usage ping** (a subset of
the same fields, at most once per install per day, no anomaly data). Both are
**on by default and opt-out**: a one-time notice explains it on first launch, and
you can switch both off any time in **Settings → "Send anonymous bug reports"**.

Full details — exactly what is collected, when it's sent, and how to turn it off
— are in **[docs/PRIVACY.md](docs/PRIVACY.md)**.

## License

Sledge Distortion is free software, licensed under the
[GNU General Public License v3.0](LICENSE). You may use, study, modify and
redistribute it — provided that derivative works are
also released under the GPL v3 and their source is made available.

The plugin is built on [JUCE](https://juce.com), whose GPL v3 option this
project takes, and it embeds the Orbitron typeface under the SIL Open Font
License 1.1. Full terms for every third-party component are in
**[THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md)**, which ships with every
binary release.

**Source code** for every released binary is this repository, at the tag
matching the version shown in the plugin's title bar.

### Pay what you want

Sledge Distortion is offered on a pay-what-you-want basis. The GPL guarantees
your freedom to use and share it whether you pay or not — what you are paying
for is prebuilt, ready-to-install binaries, continued development and support.
If it earns a place in your projects, paying keeps it being built.

To pay, use **[Ko-fi](https://ko-fi.com/monolitbeatz)** (any amount, one-off or
monthly), or the **Sponsor** button at the top of this repository. For anything
else — commercial questions, bug reports you would rather not file in the issue
tracker, or licensing under other terms — get in touch at
**aidevblock@gmail.com**.

### Trademarks

**Sledge Distortion**, **Monolit Beatz** and the Monolit Beatz logo are
trademarks of Boris Miscenco.

The GPL v3 covers the *code*. It does not grant rights to the names or the logo —
GPL v3 §7(e) expressly permits withholding trademark permission, and that
permission is withheld here.


---

Copyright © 2026 Boris Miscenco · [Monolit Beatz](https://monolitbeatz.com)
