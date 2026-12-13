# DAW QA matrix

The manual host pass for `RELEASE_CHECKLIST.md` §4. Start a new results table for each release
(newest on top) and keep the old ones; a host nobody tried stays blank, not ticked. Hosts are
ordered by the audience (`ROADMAP.md`, "Who it is for"): FL Studio, Ableton Live and Logic first.

## Hosts

| Host | Windows | macOS | Linux | Formats to test |
|---|---|---|---|---|
| FL Studio | yes | yes | - | VST3 (+ AU on macOS) |
| Ableton Live | yes | yes | - | VST3 (+ AU on macOS) |
| Logic Pro | - | yes | - | AU |
| Reaper | yes | yes | yes | VST3 (+ AU on macOS) |
| Bitwig Studio | yes | yes | yes | VST3 |
| Studio One | yes | yes | - | VST3 (+ AU on macOS) |
| Cubase | yes | yes | - | VST3 |
| Standalone app | - | yes | - | Standalone |

## Checks (each host and format)

1. **Scan and load**: the plugin is found, loads, the editor opens at every window scale.
2. **Play**: audio passes at 44.1 and 48 kHz (96 kHz if the host allows), buffer 64 and 1024.
3. **Mono and stereo**: on a mono track and a stereo track; a mono input plays from both speakers.
4. **Latency**: a parallel dry copy nulls with Drive below 0.5% (PDC works); toggling
   Oversampling or a NAM profile does not shift the timing.
5. **Host bypass**: the DAW's own bypass on and off while playing, no click; output resumes.
6. **Automation**: record and play back Drive, Tone and Mix; no zipper noise.
7. **Save and recall**: save the project with a factory preset, an EQ curve and a NAM profile,
   reopen it; everything comes back and sounds the same.
8. **Presets**: load three factory presets, save and reload a user preset.
9. **Multiple instances**: four instances, editors open, no crosstalk; close the project cleanly.
10. **Offline render**: bounce a section with a NAM profile; the profile plays from the first block.
11. **Report a Bug**: Settings > Report a Bug sends (or is saved for the next launch).

## Results

### v2.6.0 (released 2026-12-12 without a host pass, owner waiver; fill in when tested)

| Host | Version | OS | Format | Checks passed | Notes | Tester | Date |
|---|---|---|---|---|---|---|---|
| FL Studio | | Windows | VST3 | | | | |
| FL Studio | | macOS | VST3 | | | | |
| Ableton Live | | Windows | VST3 | | | | |
| Ableton Live | | macOS | VST3 | | | | |
| Logic Pro | | macOS | AU | | | | |
| Reaper | | Linux | VST3 | | | | |
