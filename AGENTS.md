# Sledge Distortion — Source of Truth (AGENTS.md)

<!-- Shared by every coding agent; no CLAUDE.md needed. Scaffolded by /workflow:kit.
     Loads in every session: only what each one needs, in present tense. Feature detail goes in
     docs/architecture/. Keep the state import below. -->

## Current state

@.agents/STATE.md

## Session workflow
- **Start**: read the current state above (`.agents/STATE.md`). If `git log` shows commits after
  its last update, that work is unrecorded; check it before trusting the note.
- **Work**: nothing is done until `bash scripts/verify.sh` passes. Add tests for fixes and features.
- **End**: hand off. Verify, rewrite `.agents/STATE.md` (Now, Next, Decisions, Known issues),
  commit, and in a cloud session push the branch.

## Project
A JUCE 7 distortion plugin (C++17, GPL v3): VST3 on Windows and Linux; VST3, AU and Standalone
on macOS. `Source/` holds the plugin, `Source/Tests/` the tests, `supabase/` the backend.

**Read the page for the area before changing it**, and update it in the same PR:

| Area | Page in `docs/architecture/` |
|---|---|
| Signal chain, Shape, LFO, latency, bypass, channel layouts, threading | [signal-chain.md](docs/architecture/signal-chain.md) |
| Graphic EQ | [graphic-eq.md](docs/architecture/graphic-eq.md) |
| NAM profiles, library, CLIP / NAM switch | [nam-profiles.md](docs/architecture/nam-profiles.md) |
| Randomize, Mutate, history | [randomize.md](docs/architecture/randomize.md) |
| Editor, overlays, knobs, artwork | [ui.md](docs/architecture/ui.md) |
| Tests, goldens, benchmark, soak, UI snapshots | [testing.md](docs/architecture/testing.md) |
| Build, CI, licensing, presets, installers, release | [build-and-release.md](docs/architecture/build-and-release.md) |
| Bug reports, usage ping, `supabase/` | [diagnostics.md](docs/architecture/diagnostics.md) |
| What each folder and tool is | [layout.md](docs/architecture/layout.md) |

## Commands
| Task | Command |
|---|---|
| Verify (definition of done) | `bash scripts/verify.sh` (options in its header) |
| Quick check (static only) | `bash scripts/verify.sh --quick` |
| Backend tests (Node 24+) | `npm ci --prefix supabase/tests` once, then `node --test "supabase/tests/*.test.mjs"` |
| Build plugin | `cmake --build build --target Distortion_Standalone --target Distortion_VST3`; never `--target Distortion` (stale link) |
| Run one test group | `DistortionTests <name filter>` |

## Rules
- **Audio thread**: no allocation, locks or file I/O in `processBlock`. Parameters are
  `std::atomic`; the scope FIFO stays lock-free. Consume `SmoothedValue` sample-first.
- **Timers** run alongside host calls in a Linux VST3: what a timer changes is under the
  callback lock on both sides.
- **DSP constants** go in the `DSPConstants` namespace.
- **Parameter IDs never change.** The UI names differ: Drive is `distortionAmount`, Blend
  `distMix`, Harmonics `waveshaperMix`, MIX `globalMix`.
- **A new parameter** follows the steps in `ROADMAP.md`, "Every milestone that adds a parameter".
- **A change to the sound** regenerates the golden audio, and the PR says why.
- **UI changes**: check with `DistortionUiSnapshot`, never standalone screenshots; keep
  `docs/USER_GUIDE.md` in step.
- **Licence**: a new dependency must be GPL v3-compatible and noticed in
  `THIRD-PARTY-NOTICES.md`. Never weaken the packaging licence checks.
- **A merge to `main` deploys `supabase/` to production.** Never edit an applied migration.
- **New feature ideas**: check `ROADMAP.md` first.
- **Global rules apply** (the owner's; in cloud sessions, the `workflow` plugin's core rules):
  git, branch names, no AI attribution, secrets.
