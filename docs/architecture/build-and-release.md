# Build, CI, licensing and release

## Build System
### CMake (Linux/Mac/Windows)
```bash
mkdir -p build && cd build
cmake .. -DCMAKE_BUILD_TYPE=Debug
# Build plugin (VST3 + Standalone)
cmake --build . --target Distortion_Standalone --target Distortion_VST3 -j$(nproc)
# Build and run tests
cmake --build . --target DistortionTests -j$(nproc)
./DistortionTests_artefacts/Debug/DistortionTests
```
**IMPORTANT**: Do NOT use `--target Distortion`. Always use `--target Distortion_Standalone` to ensure fresh linking.

### macOS (CMake)
On Apple, CMake adds an **AU** format target (`Distortion_AU`) alongside VST3 + Standalone, and builds a **universal binary** (`arm64;x86_64`, min deployment target 11.0) — the arch/target are set at the top of `CMakeLists.txt` under `if(APPLE)` and can be overridden on the command line for a faster single-arch dev build:
```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES=arm64
cmake --build build --target Distortion_VST3 Distortion_AU Distortion_Standalone -j
```
Artefacts land in `build/Distortion_artefacts/<Config>/{VST3,AU,Standalone}/`. Local install dirs: VST3 → `~/Library/Audio/Plug-Ins/VST3`, AU → `~/Library/Audio/Plug-Ins/Components`. The `.pkg` installer is built by `installer/macos/build_pkg.sh` (see Release & Packaging).

### VST3 moduleinfo.json Fix
JUCE generates invalid JSON manifests. A post-build script fixes them:
```bash
python scripts/fix_moduleinfo_json.py build --all
```

## CI

- **CI/CD**: GitHub Actions for automated Windows/Linux/macOS release artifacts. **Windows, Linux and macOS (`macos-15`) all run on every push/PR that changes more than docs**; only the `release` job is gated, to `v*` tags. A `changes` job skips the three builds when a push or PR touches only Markdown, `docs/` or `.agents/` (`THIRD-PARTY-NOTICES.md` excepted, since it is packaged); it is a job-level `if:`, not workflow `paths-ignore`, so skipped builds still report success to required checks, and anything uncertain (tags, manual runs, new branches, a missing base commit) builds. Artifacts: dev runs upload only the Windows ZIP, macOS ZIP and Linux tarball, kept 7 days; the installers upload on tags only (the `release` job is their sole consumer, and they are still built every run so packaging stays tested); tag artifacts keep 30 days. A `concurrency` group cancels superseded PR runs. Pushes to `main` and `develop` each get their own group, keyed by commit, so none is cancelled or replaced. A branch push builds only when its own diff holds code, so with a shared group a docs-only push right after a merge (a STATE.md hand-off) cancelled the merge's build and then skipped its own, leaving the merged code unbuilt on `main`. macOS was once tag-and-dispatch-only because those runners bill at 10× minutes (Linux 1×, Windows 2×), but that multiplier only applies to *metered* minutes and standard runners are free on public repos — the gate cost coverage and saved nothing. It matters because macOS is the only job building the universal binary (arm64 + x86_64) and running `auval`, and the platform most exposed to SDK drift, so a release tag used to be the first thing to exercise that path. It is now covered before merge. **macOS 15 SDK**: GitHub retired `macos-14` (the job was cancelled before starting, "configuration not supported"), and Xcode 16 makes JUCE 7.0.12's `CGWindowListCreateImage` a hard error. `cmake/PatchJuce.cmake`, the JUCE `FetchContent` `PATCH_COMMAND`, makes that one native-window snapshot return an empty image against a macOS 15+ SDK (Sledge never calls it); it fails the configure if its anchors move, so a JUCE bump has to revisit it. A `JUCE_PATH` or `../JUCE` checkout is not patched.

## Licensing
- **Sledge Distortion is GPL v3.** This is not a free choice: JUCE 7 is offered
  under either paid tier-leveled terms or the GPL v3, and this project takes the
  GPL route. A permissive licence (MIT/BSD/Apache) is **not** available while the
  build links the non-ISC JUCE modules — do not "simplify" `LICENSE`.
- Taking the GPL route also removes JUCE's $50k revenue limit, and permits
  setting `JUCE_DISPLAY_SPLASH_SCREEN=0` (currently unset, so the badge shows).
- **Third-party notice obligations are binary-distribution obligations**, not just
  source ones: Orbitron (SIL OFL 1.1, embedded via `BinaryData`), the bundled
  Steinberg VST3 SDK, FLAC and Ogg Vorbis (via `juce_audio_formats`), libpng,
  IJG libjpeg and zlib (via `juce_graphics`/`juce_core`), and the AudioUnit SDK
  (macOS AU only) each require their terms to accompany every built artifact.
  `THIRD-PARTY-NOTICES.md` is that vehicle.
- **The bundle carries its own notices.** A CMake post-build step copies
  `LICENSE` + `THIRD-PARTY-NOTICES.md` into each format's `Contents/Resources`,
  so the terms survive installation instead of only sitting beside the bundle in
  an archive. Every channel inherits this for free — the Inno installer copies
  the bundle recursively, the `.pkg` stages built bundles as its payload, and all
  three archives contain the bundle. **A new distribution channel needs no extra
  licence wiring**, and the archives additionally carry top-level copies purely
  so nobody has to open a bundle to read the terms.
- **The packaging steps assert this.** Each of the Windows ZIP, Linux tarball,
  macOS ZIP and `.pkg` steps fails the build if the licence files are missing
  from the artifact. Do not weaken those checks to make a build pass.
- Adding a dependency means adding its notice to `THIRD-PARTY-NOTICES.md` and
  checking it is GPL v3-compatible. Scope the notices to what the build actually
  *compiles*: `JUCE_USE_FLAC`/`JUCE_USE_OGGVORBIS` are on, MP3 and LAME are off.

## Release & Packaging
- **Formats shipped**: **VST3 only on Windows + Linux**; VST3 + AU + Standalone on macOS (universal arm64 + x86_64). The Standalone target is built on macOS alone (`build-macos` is the only job passing `Distortion_Standalone`) and reaches users solely through the `.pkg`. Windows/Linux release artifacts carry the VST3 bundle and nothing else — do not advertise a Standalone on those platforms without wiring the target into those jobs first.
- **Factory presets**: single source of truth in `Source/FactoryPresets.h` (baseline + table + `apply`/`isFactory`), consumed by the editor and tests. `apply` also resets the graphic EQ (31 dots flat, `eqEnabled` on), so no drawing carries into a preset; it leaves only `monoInput` and `linearPhaseDry` (routing and quality, not sound). The **Default** preset equals a fresh instance (`testDefaultPresetMatchesAFreshInstance`): change a parameter default and the baseline together. Fresh-instance defaults a user meets first: Tube Overdrive at 20% Drive, window 80%, tooltips on (the editor owns a `juce::TooltipWindow` only while Settings > Tooltips is on; without one JUCE shows no tooltip at all). Do NOT re-hardcode preset lists in `PluginEditor`.
- **Windows installer**: Inno Setup (`installer/Distortion.iss`) → CommonFiles\VST3; built in CI. Bundles the VC++ 2015-2022 x64 runtime (CI downloads + Authenticode-verifies `vc_redist.x64.exe` into `installer/redist/`, gitignored) and installs it when the target machine's runtime is missing, older than 14.30, or has deleted DLLs; the plugin links the dynamic CRT so this is load-bearing on clean Windows 10 machines. Code-signing (Azure Trusted Signing) is wired but **inert until the `AZURE_*` repo secrets are set** — unsigned installer builds fine without them.
- **macOS installer**: `.pkg` (`installer/macos/build_pkg.sh` + `distribution.xml`) installing VST3 → `/Library/Audio/Plug-Ins/VST3`, AU → `/Library/Audio/Plug-Ins/Components`, Standalone → `/Applications`; built in CI. Developer ID code-signing + notarization (`installer/macos/entitlements.plist`) is wired but **inert until the `APPLE_*` repo secrets are set** — an unsigned `.pkg` builds fine without them (Gatekeeper warns until signed). Without a Developer ID the VST3, AU and app bundles are **ad-hoc signed** (`codesign --sign -`, before pluginval/auval, the exact complement of the Developer ID step's condition), so each bundle is sealed after the post-build licence copy and moduleinfo fix and Apple Silicon hosts can load it; it does not satisfy Gatekeeper, so the first open of the `.pkg` still needs Privacy & Security → Open Anyway. Every component package carries `installer/macos/postinstall` (clears quarantine on the installed bundle, restarts `AudioComponentRegistrar`), so the `.pkg` needs no Terminal step; only the ZIP keeps the `sudo xattr` step. `build_pkg.sh` refuses a bundle that fails `codesign --verify --deep --strict` (v2.5.0 shipped unsealed bundles), and CI checks the expanded `.pkg` for seals, the postinstall, the licences and a factory profile. Website links: `docs/WEBSITE_DOWNLOAD.md`.
- **Linux**: tarball + `SHA256SUMS`.
- **Plain ZIPs (no installer)**: Windows ships `SledgeDistortion-<version>-Windows.zip` (VST3 bundle + `vc_redist.x64.exe` + `LICENSE.txt` + `THIRD-PARTY-NOTICES.md` + `README.txt`) and macOS ships `SledgeDistortion-<version>-macOS.zip` (VST3 + AU + `LICENSE.txt` + `THIRD-PARTY-NOTICES.md`); the Linux tarball carries the same two files alongside the bundle, each archive
  under a single versioned top-level directory so extracting cannot scatter loose
  files into the user's working directory. Extracting and copying a bundle does not trip SmartScreen the way running the unsigned installer does, so these are the low-friction route until signing lands. **The Windows ZIP must keep carrying the redist** — the plugin links the dynamic CRT, so a bare `.vst3` silently fails to load on clean Windows 10, which is the failure the installer's redist bundling was added to fix. Every release asset is version-stamped.
- **Release gate**: `RELEASE_CHECKLIST.md` (DoD gates, automated/manual). Manual host pass: `docs/DAW_QA_matrix.md`.
- **Publish**: tag `v*` → CI attaches the Windows installer, the Windows + macOS ZIPs, the Linux tarball, the macOS `.pkg`, and `SHA256SUMS` to the GitHub Release. `SHA256SUMS` is the single checksum list; per-file `.sha256` sidecars are deliberately not published.
