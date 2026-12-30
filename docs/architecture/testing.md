# Tests, benchmark and harnesses

| Task | Command |
|---|---|
| Benchmark (Release) | `cmake --build build-release --target DistortionBench`, then `DistortionBench --quick` (or `--list`, `--scenario a,b`, `--json out.json`) |
| A/B two builds | `python3 scripts/bench.py ab OLD/DistortionBench NEW/DistortionBench --quick` (interleaved rounds, medians) |

- **Framework**: JUCE UnitTest runner.
- **Coverage**: 7000+ assertions (100% pass rate).
- **Groups**: 56 test groups; their names are the `UnitTest("...")` strings in `Source/Tests/`, and `DistortionTests <name filter>` runs the ones matching. Sample-rate groups cover 44.1k-192k; Graphic EQ sweeps 22.05k-192k to cover the Nyquist band-drop.
- **Golden Audio**: `GoldenAudioTests` renders 16 fixed cases (seeded noise, a synthetic 50 Hz sub + 1000/1037 Hz mids, 44.1 kHz, 512-sample blocks, 1 s warm-up, 0.5 s captured) and compares each with `Resources/TestAudio/golden_<case>_44100.wav` (32-bit float stereo; CMake passes the folder in as `DISTORTION_TEST_AUDIO_DIR`; not BinaryData). Limit: max abs sample error −90 dBFS (looser per case where float IIRs at 4x amplify rounding: Clean Boost −66, Shape −80, compression −85), set ~13 dB above what a GCC FMA build measured, so cross-compiler rounding passes and a one-step knob change fails. Bit Crusher's quantiser turns that rounding into rare one-step flips (a sample on a level's edge lands on the other side; Linux and macOS failed a Windows-made reference at about −60 dBFS), so its case allows 0.5% of samples over the limit, none over −45 dBFS (`flipFraction` / `flipLimitDb`): a 1e-6 input nudge flips 25 of 44,100, a one-step knob change 43,910. A missing reference fails. Regenerate: `DISTORTION_GOLDEN_GENERATE=1 build/DistortionTests_artefacts/Debug/DistortionTests Golden`. **A PR that changes the sound regenerates them and says why in its description.** Cases pin every parameter explicitly (`goldenBaseline()`; a new parameter fails until pinned there), never factory presets, so re-voicing presets never touches them.
- **Performance**: `DistortionBench` (`Source/Tools/BenchHarness.cpp`, Release only) times every block of a seeded scenario matrix (rates, buffer sizes, oversampling, mono, one feature at a time, presets, events: automation, EQ drawing, Sub Guard toggling, a denormal tail) and reports p50 / p99 / max per block against the buffer's deadline plus % of one core; `[quick]` scenarios run in every CI build and post a table to the job summary, **report only** (shared runners swing 10-30%). The **gate** is Linux CI's instruction count: `scripts/bench_instructions.py` runs each `[gate]` scenario under `valgrind --tool=callgrind --toggle-collect=sledge_bench_measured_region` (only processing is counted), twice (fails if the two differ >0.1%), and fails above **+3%** over `bench/instructions-baseline.json`. A missing baseline, or one from another compiler / build / arch (a runner image update), only reports, so a toolchain bump never fails a build. **Updating the baseline**: download the run's `bench-instructions` artifact and commit it as `bench/instructions-baseline.json`, in the PR that changes the cost and saying why (a faster change too, so the gate keeps the gain). Compare optimisations with `scripts/bench.py ab` on one machine, never against old numbers.
- **Host validation**: CI gates on `pluginval --strictness-level 10` (Windows, macOS and Linux; xvfb on Linux), plus `auval` on macOS.
- **Soak/stress**: `DistortionSoak` console tool (`Source/Tools/SoakHarness.cpp`) runs N instances faster-than-realtime, failing on non-finite output or RSS growth (DoD 24h/10+-instance gates). **Run it on Linux** — the leak half reads `/proc/self/statm`, so it is Linux-only. Elsewhere the harness reports `SOAK INCOMPLETE` and exits non-zero rather than `PASSED`: it checked finiteness but not memory growth, and only a `PASSED` earns the `RELEASE_CHECKLIST.md` §4 box. It used to print `PASSED` on Windows with the leak check silently skipped, which is how a half-run gate can look like a clean one.
- **UI/layout changes**: verify with `DistortionUiSnapshot` (`Source/Tools/UiSnapshot.cpp`), **not** by screenshotting the standalone — its menu bar and "audio input is muted" banner shift and clip the editor, pushing the knob row outside the window. The tool paints the real `PluginEditor` offscreen at exact geometry:
  ```bash
  cmake --build build --target DistortionUiSnapshot
  ./DistortionUiSnapshot --out shots              # all four window scales
  ./DistortionUiSnapshot --collapsed --out shots  # scope folded away
  ./DistortionUiSnapshot --extreme --out shots    # after the EXTREME crack fade settles
  ./DistortionUiSnapshot --signal --out shots     # scope shows a waveform (docs images)
  ./DistortionUiSnapshot --shape -60 --out shots  # Shape knob at a given value (-100..100)
  ./DistortionUiSnapshot --legacy --out shots     # Legacy Filter mode: the filter knob and mode picker
  ./DistortionUiSnapshot --settings --out shots   # the Settings panel open
  ./DistortionUiSnapshot --xy-touch --out shots   # XY Morph pad held: puck, trail, readout
  ./DistortionUiSnapshot --drop-hint --out shots  # a .nam drag over the window
  ./DistortionUiSnapshot --eq --out shots         # Graphic EQ overlay with a sample curve
  ./DistortionUiSnapshot --profile-search --out shots  # Find profiles window: intro, results, empty search
  ./DistortionUiSnapshot --profile drive.nam --out shots                 # a NAM profile loaded (pill lit)
  ./DistortionUiSnapshot --profile drive.nam --profile-card --out shots  # the browser's name card, settled (the profile is copied under its own folder's name, so its name is tidied as in a real library)
  ./DistortionUiSnapshot --profile drive.nam --engine-clip --out shots   # CLIP / NAM switch on CLIP
  ```
  **`--signal` renders are not bit-comparable across builds.** The trace alpha follows the
  scope's smoothed signal-presence value, and the number of timer ticks fitting the harness's
  settle window shifts with build timing. Use a **no-signal** render for byte comparisons.
  Note also that the version stamp is baked into every render, so a hash is only comparable
  within a single commit.

  `--signal` runs a fixed 220 Hz tone through the processor so the scope draws a
  waveform; it exists for documentation images. **Do not use a `--signal` render
  as a layout reference** — layout verification must not depend on DSP output.
  Without the flag the renders are byte-identical run to run.

  It is the only target built with `JUCE_MODAL_LOOPS_PERMITTED=1`, so it can pump the message loop and capture timer-driven animation in its settled state.

  **The harness owns the state it renders from.** It is also the only target built with `DISTORTION_UI_SNAPSHOT=1`, which exposes `PluginEditor::setDataRootOverride`; the tool points the settings/preset root at a scratch dir under TEMP and writes the fold state and window scale it wants. Your real `settings.xml` is neither read nor written. This is load-bearing, not tidiness: the editor takes its fold state from settings (`paint()` keys off `settingsState.oscilloscopeEnabled`, deliberately not the measured height), so when the tool merely resized the window, `--collapsed` on a machine saved as *expanded* laid out expanded and squeezed it into a 180px window — every panel overlapping the knob row, which reads as a severe layout regression that is not there. A verification gate must not depend on ambient machine state.
