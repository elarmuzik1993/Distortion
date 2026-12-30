# Project overview and layout

**Sledge Distortion** is a professional JUCE audio plugin by Monolit Beatz featuring multi-stage distortion processing, LA2A-style optical compression, and advanced signal processing. It ships as **VST3** on Windows and Linux, and as **VST3 + AU (Audio Unit) + Standalone** on macOS. See [build-and-release.md](build-and-release.md), "Release & Packaging" — the Standalone target builds everywhere but is only packaged by the macOS job.

## Layout

- `Source/`: PluginProcessor, PluginEditor, CustomKnob, `FactoryPresets.h`, and DSP logic (e.g. `ShapeFilter.h`, `SubGuardSplitter`, the in-place coefficient writers in `FilterCoeffs.h`).
- `Source/Nam/`: NAM profiles: `NamProfile` (model + `ResamplingIsland`), `ProfileLibrary` (the browsable, importing Profiles folder). See [nam-profiles.md](nam-profiles.md).
- `Source/Diagnostics/`: bug-reporting subsystem (`diag` namespace) — sink, store, composer, sender, transport. See [diagnostics.md](diagnostics.md).
- `Source/Tools/`: headless console tools — `RenderHarness` (audition; `--signal 808|bassnote`, `--shape <v>`, `--preset <name>`; the drive's noise is seeded, `--seed <n>` default 1, so renders repeat byte for byte), `SoakHarness` (stress), `UiSnapshot` (editor screenshots), `MeasureHarness` (`DistortionMeasure`: aliasing, drive-curve and low-end / Sub Guard measurements to CSV, analysis in `Measure.h`; build it Release; results and method in `docs/MEASUREMENTS.md`).
- `Resources/`: embedded binary data — `ui_texture.png` / `ui_texture_extreme.png` (see [ui.md](ui.md), "UI Texture"), the title logo (`Logo Title.png`: outline MONOLIT, red on transparent, made by `scripts/make_logo.py` from `docs/images/logo.png`; drawn at most 46% of the title strip high, `LogoTitle::getLogoBounds`), Orbitron fonts.
- `installer/`: Inno Setup script (Windows), `macos/` (pkg build), `linux/` (install.sh, uninstall.sh and README.txt shipped in the tarball).
- `docs/notes/`: background notes, not current specs (fractional delay compensation; an old marketing draft, out of date).
- `scripts/`: Python fix scripts and build utilities; `compare_saturn.py` (Sledge vs FabFilter Saturn 2 through pedalboard, drive matched by THD; `sledge_state.py` strips a recalled NAM profile from a host state; results in `docs/MEASUREMENTS.md`).
- `docs/`: the user guide (`USER_GUIDE.md`, plain-language reference for every control; keep it in step with UI changes), `PRIVACY.md`, design reviews.
- `RELEASE_CHECKLIST.md`: gated Definition-of-Done for cutting a release.
- `ROADMAP.md`: versioned milestones (v2.7 to v3.0, plus v2.6's waived checks), the target audience, the "do a few things well" rule and what was decided against. `.agents/STATE.md` holds the next steps toward them; check a new feature idea against the roadmap before planning it.
