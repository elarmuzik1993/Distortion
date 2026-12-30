# Release checklist (Definition of Done)

The gate for cutting a release. Copy the unticked list into the release PR (or tick it here on the
release branch) and do not tag until every box is ticked or carries a written, owner-approved
waiver. Steps for the tag itself: `ROADMAP.md`, "Cutting a release".

**A** = automated (CI or a tool gives a pass/fail), **M** = manual (a person checks).

## 1. Technical baseline (stability and integrity)

- [ ] **A** `bash scripts/verify.sh` passes on the release commit (backend tests and every
      `DistortionTests` group, golden audio included).
- [ ] **A** All three CI builds are green on the tagged commit: Windows, Linux, macOS
      (`pluginval --strictness-level 10` on each, `auval` on macOS).
- [ ] **A** Sample-rate agnostic: the SampleRate and GraphicEq groups cover 44.1-192 kHz.
- [ ] **A** Real-time safety: no allocation, file I/O or locking on the audio thread
      (`RTAllocationGuard` in the tests; rules in `docs/architecture/signal-chain.md`).
- [ ] **A** Denormal and NaN protection: `ScopedNoDenormals` in `processBlock`, the non-finite
      probe feeds diagnostics, the output limiter bounds the output.
- [ ] **A** Latency: one reported figure R on every path, bypass included (the latency tests).
- [ ] **A** State recall: every parameter saves and restores; older state versions migrate
      (State I/O and migration tests). A new parameter is pinned in `goldenBaseline()`.
- [ ] **M** Automation: sweep each automatable knob in a host; no zipper noise or clicks.

## 2. UX and integration

- [ ] **A** Global Mix is phase-coherent (dry path through the matched `dryOversampling`).
- [ ] **M** Gain staging: the default sound is at a sane level; switching clip types or
      loading presets causes no large, unexpected jumps.
- [ ] **A** Bypass: true bypass below 0.5% Drive with compression off, matched latency, filters
      it skips are cleared (`docs/architecture/signal-chain.md`, Bypass). Host bypass (the
      DAW's own) is checked by hand in `docs/DAW_QA_matrix.md`.
- [ ] **M** Meters (gain reduction, phase correlation, oscilloscope) read correctly.
- [ ] **A** Factory presets load and sound as intended (FactoryPresets tests); the user guide
      lists any new or renamed control (`docs/USER_GUIDE.md`).
- [ ] **M** UI: `DistortionUiSnapshot` renders at all four scales, collapsed and expanded, look
      right; check all four edges of the neon frame.

## 3. Sound freeze

- [ ] **M** No new DSP or features after the release branch is cut; only fixes.
- [ ] **M** Every owner listening item in the milestone's ROADMAP section is ticked.
- [ ] **A** Any PR that changed the sound regenerated the goldens and said why.

## 4. Final validation (the shipping test)

- [ ] **A** Soak: `DistortionSoak --instances 10 --seconds <n>` on Linux prints `PASSED`
      (24 h equivalent of audio; `SOAK INCOMPLETE` from another OS does not count).
- [ ] **A** Multi-instance: the soak's 10+ instances run without sharing state or randomness.
- [ ] **M** Host pass: `docs/DAW_QA_matrix.md` filled in for this version, FL Studio, Ableton
      Live and Logic Pro at least, on each platform they run on.

## 5. Ship

- [ ] **M** Version bumped in `CMakeLists.txt` and `installer/Distortion.iss`.
- [ ] **M** `CHANGELOG.md`: *Unreleased* becomes the version's section; shipped sections untouched.
- [ ] **M** Diagnostics: the backend health check (`GET .../report?health`) is clean and test
      rows are gone; `DISTORTION_REPORT_ENDPOINT` points at production.
- [ ] **A** Packaging: each archive and installer carries `LICENSE` and
      `THIRD-PARTY-NOTICES.md` (CI fails otherwise); a new dependency has its notice.
- [ ] **M** Signing state is what the release notes say (unsigned until the `AZURE_*` /
      `APPLE_*` secrets exist; `INSTALL.md` keeps the unsigned-build steps).
- [ ] **A** After the tag: the GitHub Release has the Windows installer and ZIP, the macOS
      `.pkg` and ZIP, the Linux tarball and `SHA256SUMS`.
