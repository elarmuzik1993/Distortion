# Housekeeping plan (2026-12-07)

A survey of the repo for clutter, stale docs and small inconsistencies. Nothing here changes the
sound or the code paths; every item is docs, layout or ignore rules. Items marked **owner** need a
decision before anyone acts.

## Outcome (2026-12-07, same day)

- **Done**: A1-A6; B (`RELEASE_CHECKLIST.md` and `docs/DAW_QA_matrix.md` rewritten and tracked,
  the realtime-checklist and Architecture Contract references now point at `AGENTS.md`); C1
  (`library/` gone: the DoD became the checklist, the DSP note moved to `docs/notes/`); C2 (the
  marketing draft moved to `docs/notes/` with an out-of-date banner, not deleted); C4; C6.
- **Not needed**: A7, the User Guide already covers history (the ◀ ▶ row).
- **Left as is**: C3, source comments cite the review's path, so moving it would churn code for
  nothing; C5, the remaining ignore lines may still match the owner's private local files, and
  dropping them could get those committed.
- **Deferred**: D, the `AGENTS.md` split, its own PR after the v2.6 release (`.agents/STATE.md`).

## A. Facts that are wrong in user-facing docs (fix first)

| # | Where | Problem | Fix |
|---|---|---|---|
| A1 | `README.md` "Shape" | Says the post-drive stage runs "at half strength"; it is up to three-quarters (`SHAPE_POST_AMOUNT` 0.75). | "at up to three-quarter strength" |
| A2 | `README.md` intro | Stray " , " after "captures". | Remove the space and comma glitch |
| A3 | `README.md`, `AGENTS.md` (Build & Test), `CONTRIBUTING.md` | Assertion counts disagree and are stale: 4500+, 4500+, 3100+; the last verify counted 7380. | Say "7000+" everywhere (or drop the number from README/CONTRIBUTING so it cannot rot) |
| A4 | `README.md` "Build from source" | Configures Release, then runs the tests from `.../Debug/DistortionTests`. | Use `.../Release/DistortionTests` or configure Debug for the test snippet |
| A5 | `README.md`, `CONTRIBUTING.md` | Linux deps list only ALSA + curl; a fresh machine also needs the X11/Xrandr/freetype headers (STATE.md Known issues has the full line). | Copy the full `apt-get` line into both |
| A6 | `README.md` "LFO modulation" | Destinations named "distortion amount ... dist mix"; the UI now says Drive / Blend. | Use the current names |
| A7 | `docs/USER_GUIDE.md` | No mention of Randomize history (back / forward arrows). Mutate appears once. | Add a short row for history next to Randomize / Mutate |

## B. Dangling references to files that are not in git

`.gitignore` hides `RELEASE_CHECKLIST.md`, `docs/DAW_QA_matrix.md`, `docs/Architecture Contract.md`
and `realtime-audio-safety-checklist.md`, yet tracked files point at them:

- `AGENTS.md` (6 places), `ROADMAP.md` (4), `CHANGELOG.md` (1), `.github/workflows/build.yml` (a
  comment), `docs/SUB_GUARD_TRANSITION_REVIEW.md` (1), `.agents/STATE.md`.
- `AGENTS.md` says "keep the two in step" with the Architecture Contract, which no fresh clone has.

**Owner**: for each file, either track it (drop the ignore line, commit it) or remove the references.
Recommended: track `RELEASE_CHECKLIST.md` and `docs/DAW_QA_matrix.md` (STATE.md Next #3 already
wants them restored before v2.6), and fold the useful part of the Architecture Contract and the RT
safety checklist into `AGENTS.md` / `CONTRIBUTING.md`, then drop those references.

## C. Clutter and misplaced files

| # | Item | Problem | Proposal |
|---|---|---|---|
| C1 | `library/` (2 Markdown notes) | AGENTS.md calls it "shared utility code"; it holds a DSP note and a generic "Definition of done" checklist, half of whose boxes contradict the current state (e.g. "soft bypass (crossfaded)" is ticked, but bypass is a hard true bypass with matched latency). `.gitignore` also ignores a copy of the DSP note under `docs/`. | Move the DSP note to `docs/notes/`, merge the still-useful DoD lines into `RELEASE_CHECKLIST.md` (B), delete `library/`, fix the AGENTS.md layout line and the stray ignore entry |
| C2 | `Releases/Distortion-Plugin-Marketing-Note.md` | Old marketing draft: calls the product "Distortion", claims "fractional phase alignment" (the dry path is matched through a second oversampler instead), no NAM / EQ / Shape. A lone file in a top-level folder. | **Owner**: delete, or move to `docs/marketing/` and rewrite for v2.6 / v3.0 launch |
| C3 | `docs/SUB_GUARD_TRANSITION_REVIEW.md` (47 KB) | A finished review (step 6 landed). Still cited by AGENTS.md as the history. | Move to `docs/plans/` (or `docs/archive/`) so `docs/` holds only living docs; update the one AGENTS.md link |
| C4 | `docs/plans/2026-12-05-gentle-drive-plan.md` | Header tells agents to use the `superpowers:` skills, which this repo does not ship (`docs/superpowers/` is ignored). Work is done. | Strip the tool header; mark the plan "Done (v2.6)" |
| C5 | `.gitignore` | Lists files that no longer exist anywhere or never will (`docs/DISTORTION_44KHZ_TEST_PROCEDURE.txt`, `docs/Fractional Delay Compensation (DSP).md`, `GEMINI.md`, `My plugin package/`). | Prune after B and C1 are decided |
| C6 | Branch `ccr-7b898887-cg7msa` | Breaks the `<type>/<work>` convention. | Rename to `chore/housekeeping` before the first push |

Checked and **not** clutter: every `docs/measurements/*.csv` is cited by `MEASUREMENTS.md` or a
tool; every `docs/images/*` is used; all `Source/` headers are included somewhere; no `.orig`,
`.bak` or stray build output is tracked; the 16 golden WAVs are needed by `GoldenAudioTests`.

## D. Size and redundancy of the agent docs

- `AGENTS.md` is 63 KB and loads into every agent session. Long feature write-ups (Graphic EQ,
  NAM browser, Sub Guard, UI texture) duplicate `CHANGELOG.md`, `USER_GUIDE.md` and code comments.
  **Owner**: move the per-feature deep dives into `docs/architecture/<feature>.md` and keep a
  one-paragraph summary plus link in `AGENTS.md`. Target under 25 KB. Do this as its own PR; it is
  the only item here with real risk of losing knowledge.
- `AGENTS.md` "Coverage" and the README tree comments repeat test counts (A3); state each number
  once.

## E. Order of work

1. One PR, docs only (skips the CI builds): A1-A7, C4, C6.
2. Owner decisions on B, C2, D.
3. Second PR: B + C1 + C3 + C5 (moves and ignore pruning), then run `bash scripts/verify.sh --quick`.
4. Third PR (optional): D, the AGENTS.md split.

Each PR ends with `bash scripts/verify.sh`; docs-only changes cannot break it, but the moves in step
3 touch paths that `verify.sh` or CI might read, so check before merging.
