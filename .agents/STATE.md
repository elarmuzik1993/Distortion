# State

## Now
- v2.5.0 released 2026-11-25 (tag `v2.5.0`; notes = `CHANGELOG.md` v2.5). CI macOS: `macos-15`,
  JUCE patched (`cmake/PatchJuce.cmake`), ad-hoc signed with no Developer ID.
- 2026-12-01, first Mac pass (macOS 27.2.1, Apple Silicon, Xcode 27.2): a local arm64 Debug build
  passes `verify.sh` (4584, golden audio included) and `auval`. The v2.5.0 release `.pkg`
  (checksum ok) installs through Open Anyway; License / Read Me panes and Customize are fine; all
  three formats land root-owned with no quarantine (no `xattr` step needed); the app opens; Reaper
  runs the plugin; `auval` passes on the installed AU. Its bundles' signatures are broken (VST3
  seal invalid, AU/app "not signed at all": the ad-hoc step `66ad3dc` postdates the tag), yet
  nothing refused them here. Logic not tried.
- Branch `feat/smooth-tone-label-app-icon` (unreleased, CHANGELOG "Unreleased"): Settings
  "Anti-Alias" relabelled "Smooth Tone" (param `waveshaperClean` unchanged, default off); the
  Standalone gets `Resources/AppIcon.png` (`ICON_BIG`), the website favicon's mark redrawn at
  1024 px from `images/distortion-logo.png` (favicon.ico is only 64 px). Randomize on NAM loads
  a random other library profile (`ProfileLibrary::pickRandom`), on CLIP rolls the clip type;
  never switches engines (owner's choice); lock `namProfile`. Also on the branch: Randomize
  history (back / forward), Mutate, and EQ shapes in the roll (lock `eqCurve`); see AGENTS.md.
  The roll, shapes and history are unit-tested; the editor glue (buttons, applying, profile
  reload on back) has not been clicked yet. The new strip sits on the MIX slider's row, which
  overlaps the scope's top edge by ~5 px at 100% like the slider does.
- Bug-report backend live from `supabase/` (deployed 2026-11-30): `report` stores each report and
  posts a Discord alert, with rate limits, alert caps and retry; `ping` stores launch pings.
  `report?health` was all ok after the deploy. Details: `AGENTS.md`, Diagnostics.
- 2026-11-30: `verify.sh` passes (4584 plugin assertions, 34 backend tests); the three CI builds
  passed on this code.

## Next
1. Next plugin release, report fixes: limit the message box to 4000 chars (a body over 16 KB
   never arrives) and drop reports refused 400 / 413 (429 stays queued); queue the auto report at
   the first bad block (a crash loses it, against `docs/PRIVACY.md`); Send needs text and shows a
   result; prune auto reports before user ones.
2. Owner: check the first scheduled `Backend` health run (2026-12-07 07:17 UTC; never run yet);
   delete the rows with `install_id` `setup-test` from `reports` (six on 2026-11-30).
3. Owner, post-release listening: CLIP / NAM flip on a bass with a large capture (no click);
   EXTREME +9 dB on clip types and NAM; EQ end dots (HP/LP sweep, all -24 dB = band-pass).
4. Owner, one Release host pass: EQ at zero drive, v2.3 sessions, `.nam` drag and drop, XY pad,
   profile browser, Windows installer incl. interactive upgrade, macOS `.pkg` upgrade over
   v2.5.0, Logic (AU); an ASIO standalone pass. (macOS `.pkg` fresh install: done 2026-12-01.)
5. Owner: NAM calibrated files; 12 dBu as a setting?; then drop "prototype" or label it beta.
6. Owner: Sub Guard listening; re-voice Hard Clip, 808 Safe, Vocal Warmth, EXTREME, Bass Driver,
   Lo-Fi Crush, Diode Bite at 100-150 Hz; rename PRESERVE/CONTROL/AGGRO.
   Release CPU, measured 2026-12-01 (M-series Mac, arm64, `DistortionRender`, stereo 48 kHz, 4x):
   active presets 3.3-4.4% of one core per instance (Bass Driver heaviest), bypass 0.26%, 96 kHz
   6.7%. Time Profiler (`xctrace`): `SubGuardSplitter::runHalf` is 33% of CPU with Sub Guard on
   and 44% with it OFF (it runs warm in double at the oversampled rate, 4 halves x 2 sections x
   2 channels); the 4x up/down sampler ~20-24%; per-sample log10f/pow/exp10f ~4%.
   Fixed on the branch: the splitter's sections now run in one sample loop (six recursions
   overlap instead of six serial passes), bit-identical renders (6 cases byte-compared), 24-32%
   less CPU in total (drive 70: 3.3% -> 2.2%; Bass Driver 4.4% -> 3.3%); Sub Guard now ~18%,
   the 4x sampler ~35% is the top cost. Next if needed: base-rate low band (sound change).
   Sanitizers, 2026-12-01 (macOS arm64, Debug -O1, `DistortionTests`, all 408 cases): TSan and
   ASan+UBSan both clean, 4626 assertions pass, zero reports; positive controls fired. Apple's
   ASan has no leak checker (use Instruments Leaks). Then pluginval 1.0.4 built from source
   with TSan (the installed one is hardened, so no DYLD injection) on a TSan VST3, strictness 10,
   GUI tests on: 1 normal run SUCCESS + 5 randomised repeats, zero TSan reports. The repeats
   fail "Plugin state restoration" on bool params only: with --randomise an earlier test leaves a
   bool at a raw 0.77 that no state can hold (JUCE keeps raw bool values); a pluginval artefact,
   not a Sledge bug, and CI's normal order passes. Limits: on macOS the message thread is the
   main thread, so Linux's timer-on-a-background-thread race (#44, destructor `stopTimer()`)
   cannot show here; that needs a TSan run on Linux.
7. Website: Windows exe + zip, Linux tarball, macOS ZIP and `.pkg` now. Add GPL source,
   checksums, guide. The first properly ad-hoc signed macOS build is the next release; check it.

## Decisions
- v2.5.0 shipped before the owner's checks (owner, 2026-11-25). No Apple Developer ID (cost).
- JUCE stays 7.0.12 with a fetch-time patch, not JUCE 8 (different licence terms; GPL v3).
- Merge once all three builds pass. Manual dispatch is refused (403): merge `main` in and push.
- Releases: bump CMake + `installer/Distortion.iss`, new CHANGELOG section (never edit a shipped
  one), merge, `git push origin refs/tags/vX.Y.Z`; put the CHANGELOG section atop release notes.

## Known issues
- Backend: locks untested in parallel; a failed alert waits for the next report; one lost mid-send.
- v2.4.0 sessions with EQ dot 0 or 30 below 0 dB hear a HP / LP now (no migration; in changelog).
- A `JUCE_PATH` / `../JUCE` checkout is unpatched: a Mac on Xcode 16 needs the fetched JUCE.
  The owner's Mac has JUCE 9.0.6 at `../JUCE`, which CMake would take silently; its build uses
  `-DJUCE_PATH=$PWD/build/_juce/JUCE` (7.0.12, patched by hand). A fresh `build/` loses that.
- Local macOS builds are not re-signed: re-sign (`codesign --force --deep --sign -`) before
  installing, or the seal is broken by the post-build licence copy.
- No test proves a re-enabled profile starts from rest. Crossing drive 0.5% jumps ~1.7x peak.
- EQ refit ~97 µs per block while a dot moves; 36 dB jumps ring ~8.6 dB.
- `verify.sh` never builds the editor (use `DistortionUiSnapshot`). Legacy switch may click.
- Host bypass freezes the island, delay lines and Sub Guard splitter; IIR ring after a gap.
- Installer interactive upgrade waits 5 s for the old uninstaller; untested, else restore 30 s.
