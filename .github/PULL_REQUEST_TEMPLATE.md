## Summary of Changes

<!-- A concise description of what this PR introduces or fixes -->

## Real-Time Audio & Architecture Invariants

- [ ] **No heap allocations in audio thread**: No `new`/`delete`, `std::vector` resize, `juce::String` creation, or memory operations inside `processBlock` or sub-stage helpers.
- [ ] **No locks in fast path**: the scope queue stays a lock-free SPSC `juce::AbstractFifo` (`scopeFifo`).
- [ ] **Phase coherence preserved**: Dry/wet alignment maintained across DSP changes.
- [ ] **Bypass compensation**: PDC and latency reporting updated if DSP latency changed.

## Contributor Licence Agreement

- [ ] I have read and agree to the [CLA](https://github.com/elarmuzik1993/Distortion/blob/main/CLA.md). *(You keep your copyright — it grants permission to relicense if the project ever has to move off the GPL. Not needed for typo or docs-only fixes.)*

## Testing & Verification

- [ ] `bash scripts/verify.sh` passes (backend tests, build, every `DistortionTests` group).
- [ ] Added new unit test assertions for new functionality or bug fixes.
- [ ] If the sound changed: golden references regenerated, and this description says why.
- [ ] User-visible change: `CHANGELOG.md` (*Unreleased*) and `docs/USER_GUIDE.md` updated.
- [ ] Verified host compatibility or `pluginval` strictness level 10 pass.
