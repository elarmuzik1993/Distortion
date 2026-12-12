# Changelog — Sledge Distortion (Monolit Beatz)

Full development history, newest first.

---

## v2.6 — Gentle Drive, Mutate & Factory NAM Profiles

**Audio**
- **Drive (formerly Distortion Amount) now builds up gently.** The knob used to jump straight into full distortion the moment it left zero and then change surprisingly little; Tube stayed at the same grit whatever the knob said, and Bit Crusher got cleaner as you turned it up. Now the bottom of the knob is clean, the first 10% fades the distortion in without a jump (Auto-Gain on or off), and from there it builds up steadily to the same maximum as before, reacting more to how hard you play. Tube warms up with the knob instead of starting gritty, Diode no longer crackles on quiet signals, and Bit Crusher crushes harder as you turn it. **Existing sessions and the factory presets keep the drive they had**: their knob moves to the position that sounds as driven as before. Tube and Diode can sound a little different at low settings. **Bit Crusher sessions sound less crushed** unless the knob was at the top: its bit depth now follows the knob, so an old 50% keeps its drive but gets about 2 more bits, and lower settings more (an old 20% about 4.6 more); raise the knob for more crush. EXTREME is unchanged. Host automation of Drive in older projects plays through the new range, so it starts cleaner at the same values.
- **Loud inputs no longer drop in level when the drive comes in.** With Auto-Gain on, a signal peaking above −12 dBFS came out 3–5 dB quieter as soon as Drive left zero (3 dB at −6 dBFS, 5 dB at −3 dBFS), because Auto-Gain matched the level after the built-in transient tamer instead of the level that came in. It now matches the input, so the output stays as loud as the input across the whole knob. **Sessions with Auto-Gain on and a hot input play louder than before**, by up to the same 3–5 dB; turn Output down to match an old mix.
- **Decimator no longer hollows out the low end or the mix.** Its output was upside down relative to the input. On its own that is inaudible, but anything that blends it with the clean signal cancelled instead of adding: with Sub Guard on (the default), a bass note at the Sub Guard frequency lost its fundamental almost entirely (up to 70 dB down) and notes around it lost level; at Mix 50% the whole signal fell by 14–17 dB; and lowering Blend (formerly Dist Mix) made it more distorted instead of less. All three now behave as they do on the other clip types. **Sessions using Decimator with Sub Guard on, or with either Mix below 100%, sound fuller and louder in the bass**, including the EXTREME preset.
- **A fast LFO on Tone no longer clicks.** The Tone filter's cutoff used to jump once per audio block, and with Tone near the top the filter switched off and on as the LFO swept past 19.5 kHz, coming back with stale sound in its memory: loud clicks at fast rates. The cutoff now glides smoothly, and the filter never switches off. With the LFO off, the sound is unchanged.
- **About a quarter to a third less CPU.** Sub Guard's crossover, which runs on every block even while Sub Guard is off, now processes its filter stages together instead of one after another. The sound is unchanged, bit for bit. Measured on an Apple Silicon Mac at 48 kHz: 3.3% → 2.2% of one core at drive 70, 4.4% → 3.3% for Bass Driver.
- **Factory presets reset the graphic EQ.** Loading a preset used to keep whatever curve was drawn (or rolled by Randomize), so even **Default** could sound EQ'd. Every factory preset now loads with the EQ flat and switched on.
- **New instances start on Tube Overdrive** instead of Brutal Fuzz, a gentler first sound at the default 20% Drive. The **Default** preset matches. Saved sessions and the other presets keep their clip type.

**UI**
- **Tooltips work, and are on to start.** The Settings switch never showed any; now hovering the main knobs and buttons says what they do. Turn it off in Settings once you know them.
- **The window opens at 80%** instead of 70% on a fresh install. Your saved size is kept.
- **"Lin. Phase Dry" is now called "Linear Phase"**, in Settings and in your host's automation list: it changes the whole signal path, not only the dry one. Off is still the default. On adds about 0.8 ms of latency. Sessions and automation are unaffected.
- **New Monolit logo in the title bar**: the new outline MONOLIT mark, drawn a little larger and clear of the toolbar buttons.
- **Clearer knob names: Distortion Amount is now Drive, Dist Mix is now Blend, and Wave Mix is now Harmonics.** Wave Mix never blended anything back in (it adds a second saturator), so it read like a third mix control. The new names also appear in your host's automation list, the LFO Target menu and the lock menu. Only the names changed: sessions, presets and automation are unaffected.
- **"Anti-Alias" is now called "Smooth Tone".** The Settings switch never touched aliasing (the oversampler handles that); it moves the Tone filter after the waveshaper, so the filter also tames the harmonics the waveshaper adds. Only the label changed: sessions, presets and automation are unaffected, and it still defaults to off.
- **The Standalone app has an icon**: the Monolit Beatz mark.
- **Randomize rolls NAM profiles.** On NAM it loads a different profile from your Profiles folder (never the one already playing), and the profile card names it. On CLIP it rolls the clip type as before and leaves the profile alone, so Randomize never switches engines. A new **NAM Profile** entry in the right-click lock menu keeps the profile while the knobs roll.
- **Back and forward through your rolls.** Arrows under Randomize step through the last 50 Randomize and Mutate results, also after closing and reopening the window. Tweaks you made on a roll are kept when you return to it, and locked controls are never moved.
- **Mutate** takes a small random step from the current sound: each knob moves a fifth of the way toward a fresh roll, and switches change only now and then (Sub Guard turning on or off counts as a switch). It never changes the NAM profile or the engine.
- **Randomize draws EQ curves.** Each roll picks a musical shape (tilt, smile, mid scoop, resonant peak, notch, or a "telephone" band using the end filters), or leaves it flat about a quarter of the time. Lock **EQ Curve** to keep your drawing; the EQ's power button is never touched.
- **28 factory NAM profiles ship with Sledge** (amp and pedal captures by viciousaudio, CC BY; credits in THIRD-PARTY-NOTICES). They are copied into your Profiles library, in a **Factory** folder, the first time Sledge opens; one you delete stays deleted. The first time you switch to **NAM**, it plays the **Von Werlhof XXX808** (an 808-style drive) instead of asking you to pick a profile.
- **A tidier PROFILE menu.** Profiles are grouped in submenus by folder instead of one long list of paths, the folder holding the profile that plays is ticked, and names read cleanly: no doubled spaces, and no repeat of the folder's name ("Volume Max 50drive 50 tone" under **Von Werlhof XXX 808**). The files themselves are never renamed. The name card shows the same name and its folder.
- **Use the profiles you already have.** PROFILE > **Add profile folder** links a folder (a TONE3000 download, say) and plays its profiles where they are, and **Find profiles on this computer** looks for them for you. The same profile in two places is listed once and never imported twice; a folder whose profiles are all already in Sledge isn't added (Sledge says so) or offered by the search, and one linked before reads "All 28 already listed above" rather than looking empty. A session still opens after its profile file was moved. With no profiles yet, the menu links to TONE3000 (free).
- **A profile that fails to load no longer takes the place of the one still playing.** Clicking the failed file again retries it instead of only naming it, and new instances no longer start with the file that failed; they keep the last profile that loaded.

**Bug reports**
- **Report a Bug shows what happened.** Send stays off until you type something; after it, the window says Sending..., then Sent, or that the report is saved and goes out the next time Sledge starts.
- **Long messages arrive.** A message is kept to 4,000 characters, and shortened further if it would not fit the server's limit (accented letters and emoji take more room once sent). A long one used to be refused and never arrived.
- **An automatic report is saved as soon as the audio goes bad**, not only when the plugin closes, so a host that crashes no longer loses it.
- **A report the server refuses as invalid is dropped** instead of being retried at every launch for 30 days. A report turned away for being over the hourly limit still waits and goes later.
- **When the queue is full, automatic reports are dropped before ones you wrote.**

**Install**
- **The macOS installer needs no Terminal step.** It clears the download quarantine and refreshes the Audio Unit list itself, ends on a page saying where everything went, and refuses macOS older than 11 up front. The plug-ins inside are properly sealed now (2.5.0's were changed after signing, which Apple Silicon hosts can refuse), and the build fails if they ever are not.

---

## v2.5 — CLIP / NAM Switch, EQ End Filters & Better Installers

**Audio**
- **EXTREME is a notch tamer.** It now pushes the drive by 9 dB instead of 12 dB, for clip types and NAM profiles alike. Sessions and presets with EXTREME on sound a little less saturated; nothing else about EXTREME changes.
- **The graphic EQ follows steep drawings.** The 31 dots now drive 61 internal peaks, one on each dot and one halfway between neighbours, instead of one peak per dot. A drawing that jumps sharply between neighbouring dots rings far less around the jump, and a broad plateau stays within about 0.1 dB of what you drew. Saved drawings play with the new fit, so steep shapes from v2.4 sessions sound tighter.
- **The first and last EQ dots are a high-pass and a low-pass.** At 0 dB or above they are off. Pulling one down moves its cutoff inward an octave per 6 dB (12 dB/octave slope): at −24 dB the high-pass sits at 320 Hz and the low-pass at 1.25 kHz. Switching one on or off is smooth, never a click. **v2.4 sessions with the first or last dot below 0 dB now hear a filter there** instead of a narrow cut at 20 Hz or 20 kHz; set the dot back to 0 dB to turn it off.

**UI**
- **Switch between the clip types and your NAM profile in one click** (prototype). A CLIP / NAM switch under the clip-type column picks which one plays. Switching to CLIP keeps the profile loaded but idle, so it costs no CPU; switching back brings the same profile in without reloading it, starting clean rather than replaying what it last heard. Each switch fades out and back in over a few tens of milliseconds, and the latency the host compensates never changes. With no profile loaded, clicking NAM brings back your last profile (the one you last cleared, else the last one you picked); only if that file is gone does it open the profile menu. Loading a profile switches to NAM. The switch is saved with each session but not with presets, so changing presets never switches engines. It is not automatable.
- **The EQ shows its end filters.** An active high-pass or low-pass is marked on the curve with a ring and its cutoff, and hovering the end dot reads "HIGH PASS 120 Hz" or "OFF".
- **A bypassed EQ dims its grid too.** The dB and frequency guide lines now fade with the curve when the EQ's power button is off, instead of drawing brighter than it.

**Installing**
- **Linux has install scripts.** The tarball now carries `install.sh`, `uninstall.sh` and a `README.txt`: install for yourself (`~/.vst3`), for everyone (`--system`, `/usr/lib/vst3`) or into any folder (`--dir`). `uninstall.sh --purge` also deletes presets, settings and NAM profiles; without it they are kept.
- **Windows Setup asks before downgrading**, and an interactive uninstall asks whether to delete your presets, settings and NAM profiles. Silent uninstalls and upgrades never delete them.
- **Silent Windows upgrades no longer wait on the old uninstaller.** A `/SILENT` or `/VERYSILENT` install over an existing version no longer starts the previous uninstaller; the installer's own cleanup removes the old VST3 bundle before the new one is copied in. An interactive upgrade still offers to uninstall the previous version first, but now waits at most 5 seconds for it to finish and then carries on instead of stopping with an error.
- **macOS upgrades always land in the system plug-in folders.** Before, the installer could update a copy of the plug-in it found elsewhere on the disk and leave the one your DAW loads on the old version.

---

## v2.4 — NAM Profiles, Shape, Sub Guard & a 31-Band EQ

**Audio**
- **The graphic EQ has 31 bands and draws cuts anywhere.** It went from 12 bands (30 Hz to 16 kHz, ±12 dB) to 31, one every 1/3 octave from 20 Hz to 20 kHz, with cuts down to −24 dB and boosts up to +12 dB. There are now eight dots below 100 Hz and five from 10 kHz up, so a low cut, a sub notch or an air lift can be drawn where it belongs. The bands are fitted to the drawing at the session's sample rate, so what you hear follows what you drew: one dot pulled down is a 1/3-octave notch that reaches −24 dB, where before neighbouring bands piled up past the drawn level and narrow shapes smeared. The line on the scope is now the EQ's real response, with frequency and dB guides, and hovering names the band under the mouse. The EQ is computed in double precision, so deep bass cuts hold at high sample rates (in single precision a −24 dB cut at 20 Hz reached only −16 dB at 192 kHz), and dragging or automating a dot no longer steps audibly. v2.3 sessions and presets are converted on load and sound the same; host automation recorded on the old 12 bands no longer applies, since the bands moved. Automation of the new bands moves the drawn dots, one dot per lane.
- **The graphic EQ now plays with the drive at zero.** With Distortion Amount below 0.5% and the compressor off, the plugin passes audio straight through, and the drawn EQ used to be skipped along with everything else. It now plays there too, so it works as a tone control on its own.
- **Sub Guard keeps the sub at its level.** With Sub Guard on, the transient tamer in front of the drive now works on the band above the crossover only. Before, a loud sub went through it too and came out 3 to 5 dB quieter, and pumped the mids going into the drive. The sub below the crossover now leaves at the level it came in. Sessions with Sub Guard on (the default) and the drive engaged sound different: a fuller sub, and mids that drive a little harder.
- **Switching Sub Guard on or off no longer clicks.** It now crossfades over 15 ms, and the crossover keeps running while Sub Guard is off, so switching it back on never starts from a stale or cold filter. Before, turning it on with a loud bass playing could pop at nearly the full signal level. Automating Sub Guard on and off, even every few tens of milliseconds, is now smooth. Because the crossover keeps running, Sub Guard now costs some CPU even when it is off.
- **Sub Guard keeps distortion out of the sub.** Sub Guard is now one steep crossover (8th order) at every setting, split around the drive: half of it before the distortion and half after, so the rumble and low harmonics the drive creates below the crossover are filtered out instead of landing on top of the clean sub (about 70 dB quieter in tests). It replaces the three slopes that changed with the knob (the gentle one at 150 Hz included), which also removes their switching clicks while the knob moves. Sessions with Sub Guard on and the drive engaged sound different: a cleaner, tighter sub, and less low-mid grit at 100-150 Hz. The steeper crossover also delays the low end longer, about 14 ms at 60 Hz against 7.5 ms before. Both bands are delayed the same, so they still sum flat, but judge kick punch by ear.
- **Clean Boost leaves the sub alone under Sub Guard.** With Sub Guard on, Clean Boost's 6 dB lift and its treble tilt now apply only to the band above the crossover. Before, they lifted the sub too and left it 3.5 to 6 dB louder than it came in. Sessions using Clean Boost with Sub Guard on (the Screamer preset, for one) have a tighter, quieter sub.
- **Shape replaces the input filter.** The input filter's cutoff knob and High/Low/Band Pass selector are gone, replaced by one bipolar **Shape** knob: left is Bark (a mid-forward push), centre is Flat (bit-transparent), right is Scoop (a mid cut). It runs both before the drive and again after it, so it sculpts what the distortion sees and what it produces, and leaves the sub region alone. Factory presets are re-voiced with Shape and Sub Guard instead of a low cut. The old filter is one switch away: **Settings > Legacy Filter** turns the knob back into the v2.3 cutoff knob with its High/Low/Band Pass picker, and Shape is off while it is on. The switch is saved with each session. Sessions that used the old filter open with it on and sound as they did, including an LFO that swept the filter: the LFO target formerly called "Hi-Pass" is "Shape" in Shape mode and "Filter" in Legacy mode, and sweeps whichever has the knob.
- **NAM profiles sound as trained at any sample rate** (prototype). A loaded `.nam` model now runs at the rate it was trained at (48 kHz for almost every capture) inside a resampler, so 44.1, 88.2, 96 and 192 kHz sessions hear the same tone as 48 kHz ones; before, the model's whole response shifted with the session rate. Sledge now reports one fixed latency whether or not a profile is loaded — about 0.5 ms more than before at rates other than 48 kHz, unchanged at 48 kHz — so loading, swapping or clearing a profile never changes what the host compensates. Swapping one profile for another crossfades, and turning profile mode on or off, or changing the Oversampling setting, now fades out and back in over a few tens of milliseconds instead of clicking.
- **EXTREME drives NAM profiles too, and captures follow their calibration** (prototype). With a profile loaded, EXTREME pushes the model's input by 12 dB (×4), the same push it gives a clip type's drive, ramped so switching it doesn't step. A capture whose file records the interface level it was made at (`input_level_dbu`) is trimmed against 12 dBu, the NAM plugin's default: a capture made at 18 dBu is driven 6 dB less, one made at 6 dBu 6 dB more. Captures without that field play as before.
- **Distortion Amount now defaults to 20% instead of 0%.** Below 0.5% the distortion stage is a true bypass, so a freshly inserted instance previously passed audio through unchanged — a distortion plugin that visibly did nothing until a knob was turned. The new default (and the "Default" factory preset, which shares the same baseline) now produces an audible, moderate effect out of the box; Auto Gain (on by default) keeps the level matched.

**UI**
- **Browse NAM profiles with arrows** (prototype). Arrows on the two ends of the PROFILE button step through your profile library, wrapping at the ends, and a card over the oscilloscope names each one as it loads, with its place in the library ("FENDER  |  3 / 24"). It slides in from the side you clicked, stays while you keep clicking and while the profile loads, then fades; with the scope folded away it appears as a bubble above the button. The button itself always reads PROFILE and lights up once a profile has loaded. Clicking quickly through the library loads only the profile you stop on.
- **The clip-type column reads as one group.** The clip type, EXTREME and BOOST buttons, now joined by PROFILE, share one shape, outline and font, and stack evenly between the Distortion Amount and Tone knobs. Before, the clip type was a red-edged box and the two switches grey-edged pills.
- **A profile library that sessions can rely on.** Load profile... (now several files at once) copies profiles into a Profiles folder next to Presets, which the arrows step through, the PROFILE menu lists, and "Show library folder" opens. A project points at the library's copy, so moving or deleting the downloaded file no longer breaks it. Sessions also remember each profile's content: if the saved file has gone, the library's copy of the same profile loads instead (never a different profile that happens to share its name). Reopening a project whose profile failed to load (a drive not yet connected) now tries again.
- **Drag NAM profiles onto the plugin** (prototype). Drop `.nam` files, or folders of them, anywhere on the window: they are imported into the library as with Load profile..., and the first one loads. While a drag is over the window it dims and reads "DROP TO LOAD PROFILE".
- **New instances start with your last profile.** The last profile you picked loads in each new Sledge instance; a saved project always restores its own profile, or none. Turn it off with Settings > Recall Profile.
- **The XY Morph pad shows what it is doing.** It used to be invisible while dragged. It now draws a puck at the morph position with crosshairs, a short trail, axis hints and a live readout (`DRIVE 88%   SHAPE Scoop 24`); after release the puck holds briefly, then fades. At rest only an "XY MORPH" label shows.

**Fixes**
- **No more click on preset or session load with Sub Guard at 100-150 Hz.** Loading a preset or session while playing reset only the crossover used at low Sub Guard settings, so at 100 Hz and 150 Hz the first moment after the load ran filters still holding the previous audio and could pop. Every Sub Guard crossover is now cleared on load.
- **Offline renders hear the NAM profile from the first sample.** A render started straight after opening a session played its opening through the built-in clip type while the profile was still loading.
- **Profile imports are checked, and problems are reported.** A file that is not a usable `.nam` model stays out of the library, and every file skipped, or left playing from its original folder because the copy failed, is listed in a warning. Before, those errors were silent.
- **No more thump when the drive comes back from zero.** With Distortion Amount below 0.5% and the compressor off, the plugin passes audio straight through, and the filters it skips kept whatever they held. Turning the drive back up replayed it: a loud bass from before came back as a thump at about -4 dB, even over silence. Those filters now restart clean.
- **A rare crash on Linux is fixed.** If the host switched the plugin off just as it was rebuilding its oversampling (after a NAM profile loaded, or the Oversampling or Linear Phase setting changed), it could crash. Found by the plugin validator, about once in a thousand runs.

---

## v2.3 — macOS, Graphic EQ & UI Texture

**New**
- **UI texture**: cracked-glass / diamond-plate artwork behind the whole editor — metal at the title strip and the knob row, red cracked glass across the oscilloscope. Authored 1:1 against the 960x564 layout and stored at that exact size, so every window-scale setting (70/80/90/100%) downsamples and none upscale. The oscilloscope composites the texture **over** its own backdrop (not behind it) so cracks darken the grey they cover instead of merely tinting it; the collapsed strip draws only the two metal bands, still pinned to the title and control rows.
- **EXTREME crack intensification**: toggling EXTREME crossfades a full-canvas shatter layer in over ~0.28s (quintic ease, `kExtremeFadeSeconds`) and back out on release — cracks spread across the title strip and knob band as well as the scope, with the panel going red-hot. Driven by the editor's existing 60Hz tick, repainting only while the fade is moving; no new timer and no audio-thread involvement.
- **Free-draw Graphic EQ overlay**: draw a magnitude curve directly on the oscilloscope to shape a 12-band peaking EQ (log-spaced ~30 Hz–16 kHz, ±12 dB) at the output stage. Double-click flattens the curve; band gains are automatable and saved with presets. Engages only when the curve is non-flat (bit-transparent otherwise). RT-safe: coefficients are written in place (no audio-thread allocation). Bands at or above 45% of the sample rate are skipped — a peaking filter is unstable at Nyquist — so the 16 kHz band is inactive at session rates of 32 kHz and below; every band is live at 44.1 kHz and up.
- **Scope overlay selector**: a single Settings "Overlay" dropdown chooses which overlay owns the oscilloscope — Off (clicks pass through), XY Morph, or Graphic EQ — replacing the standalone XY Morph toggle. Existing `xyMorph` settings migrate automatically.
- **Toolbar overlay toggles**: title-bar buttons (matching the scope/settings buttons) quick-toggle the XY Morph and Graphic EQ overlays on/off; they're mutually exclusive and stay in sync with the Settings selector.
- **One-click EQ bypass**: a power button on the EQ overlay (new `eqEnabled` param) mutes the EQ click-free while preserving the drawn curve — a true A/B, not a destructive flatten.
- **Mono Input switch** (Settings). A bass or guitar on interface input 1 arrives on a stereo bus with the second channel silent, which plays back through one speaker. Switching this on copies the input across both channels so the source is centred. Default off, and the plugin never engages it on its own: a hard-panned source is legitimately silent on one side, and collapsing that unasked would wreck a mix. When it does see a sustained one-sided signal it highlights the control as a hint, without touching the audio.
- **Mono-in / stereo-out is now supported.** A bass or guitar arrives on a single interface input, but the plugin previously required the input and output channel counts to match, so a mono source on a stereo track was processed on the left channel only and played back through one speaker. The mono input is now copied across the output channels before any processing, so a single-input instrument is centred.
- **EXTREME reads less saturated.** The whole texture surface — base artwork and crack layer together — eases back by 26% as EXTREME comes in, rather than the intensified layer stacking on top of a base still at full strength. Roughly 18% less red across the panel; the resting state is unchanged.

**Fixes**
- **Neon window frame drew inconsistently**: the frame was painted beneath the child components, so anything reaching into the 1.5px border erased part of it — the oscilloscope (positioned at `(int) 1.5f` == 1) thinned the left edge for its whole height, and the JUCE badge blanked the frame outright along the bottom-right. It is now drawn in `paintOverChildren()`, so it renders above every child and is independent of child bounds.
- **Nothing is drawn across the middle of the oscilloscope any more.** Silence is a flat buffer, so with no audio the trace drew as a hard line through the centre, and the zero-reference graticule sat under it — together they read as a divider rather than a scope. Signal presence is now tracked per channel: an idle scope draws no trace, a mono source no longer leaves a flat line beside its live channel, and the only thing crossing the centre is the waveform.

**Platform / packaging**
- **macOS build**: universal binary (arm64 + x86_64, min macOS 11.0) shipping **VST3 + AU + Standalone** — AU adds Logic Pro / GarageBand support. CMake adds the AU format and universal arch on Apple; a new `build-macos` CI job (`macos-14`) builds, runs the unit suite, and validates the VST3 with `pluginval` strictness 10 plus the AU with `auval`.
- **macOS installer**: signed/notarizable `.pkg` (`installer/macos/`) installing VST3 → `/Library/Audio/Plug-Ins/VST3`, AU → `/Library/Audio/Plug-Ins/Components`, Standalone → `/Applications`. Developer ID code-signing + notarization are wired but inert until the `APPLE_*` repo secrets are set (mirrors the Windows Azure signing pattern); unsigned `.pkg` builds until then.

**Licensing**
- **Sledge Distortion is now free software under the GNU General Public License v3**, replacing PolyForm Noncommercial 1.0.0. JUCE 7 offers either paid tier-leveled terms or the GPL v3, and this project takes the GPL route — which is also why a permissive licence is not an option while the build links the non-ISC JUCE modules. Practical effects: the source may be used, modified and redistributed commercially provided derivatives stay GPL v3 with source available, and JUCE's $50k revenue limit no longer applies.
- **Distribution model**: pay-what-you-want. The GPL guarantees the freedom to use and share the plugin whether or not anyone pays; what is sold is prebuilt, ready-to-install binaries and continued development.
- **Resolved a contradiction in the old terms**: the installer presented PolyForm Noncommercial as its EULA while the README directed commercial users to buy a licence, so a paying customer was shown terms forbidding commercial use. One licence now covers source and binary.

**Fixes — third-party notice compliance**
- **`THIRD-PARTY-NOTICES.md` added, and embedded in the plugin bundle itself.** Every previous release, the proprietary ones included, shipped binaries whose notice obligations were unmet — the repository carried only its own `LICENSE`. The notices now cover everything the build actually compiles in: the Orbitron typeface (SIL OFL 1.1, embedded via `BinaryData`), the Steinberg VST3 SDK (used under its GPL v3 option, with a BSD-3-Clause subset), FLAC and Ogg Vorbis via `juce_audio_formats`, libpng, IJG libjpeg and zlib via `juce_graphics`/`juce_core`, the AudioUnit SDK (Apache 2.0, macOS AU only), the four ISC JUCE modules — now with the copyright line the ISC terms require — and the Microsoft VC++ redistributable shipped on the Windows channels.
- **The terms survive installation.** A CMake post-build step copies `LICENSE` + `THIRD-PARTY-NOTICES.md` into each bundle's `Contents/Resources`, so a plugin copied out of an archive still carries its own notices. Every channel inherits this: the Windows installer, the Windows ZIP, the Linux tarball, the macOS ZIP and the macOS `.pkg`. Each packaging step now fails the build if the files are missing.
- **Archives extract into a single versioned directory.** The Linux tarball and macOS ZIP previously unpacked several entries into the current directory; both now contain one `SledgeDistortion-<version>-<platform>/` root.

**Known limitations**
- **Both platforms ship unsigned.** Windows code-signing (Azure Trusted Signing) and macOS code-signing + notarization (Developer ID) are fully wired in CI but stay inert until their respective `AZURE_*` / `APPLE_*` repo secrets exist — each needs a paid account. Practical effect for users: Windows SmartScreen shows an "unrecognised app" warning on the installer (More info → Run anyway), and macOS Gatekeeper blocks the `.pkg` on double-click (right-click → **Open** to bypass). Nothing else about the builds changes when signing is switched on. See `RELEASE_CHECKLIST.md` §5 for the activation steps.

---

## v2.2 — Filters, Modulation & Reliability

**New**
- **Multimode input filter**: High-Pass / Low-Pass / Band-Pass mode selector on the pre-distortion filter; runs in true-bypass so it works without distortion engaged.
- **LFO BPM Sync + Invert**: SYNC button locks the LFO rate to host tempo with a note-division selector; INV flips modulation polarity. Rate knob doubles as the division control when SYNC is on.
- **Linear Phase Dry**: optional linear-phase FIR on the dry path so parallel/mix blends stay phase-coherent (no comb filtering); rebuilds in lock-step with the wet oversampler.
- **Clean boost pre-emphasis**: toggled gain/EQ shaping in front of the distortion stage.
- **XY Morph pad on/off toggle**.
- **Anonymous bug reporting (opt-out, USE-53)**: RT-safe diagnostics probe, on-disk queue, send-on-next-launch; first-run consent notice, Settings consent switch, and a "Report a Bug" dialog. Minimal payload (version/OS/host), no PII.
- **Factory bank expanded 8 -> 16**, centralised into a single source of truth.

**Improved / UI**
- Rotary knobs redesigned (layered arcs, value-driven colour); gain-reduction meter redrawn as a 5-LED strip; scrollable settings panel; compact window fold when the oscilloscope is off; toolbar oscilloscope toggle.
- State now carries a **version stamp** for forward-compatible preset/session migration.

**Fixes**
- **Sub Guard**: corrected crossover phase/magnitude defects, click-free slope-order crossfade, and an auto-gain harshness fix.
- **Phase-aligned global wet/dry mix** through a matched oversampler (removes partial-mix comb filtering).
- **LFO phase-rate** correction in the oversampled path.
- **Output limiter**: strict -0.5 dBFS ceiling with no first-sample overshoot.
- **Latency-compensated true bypass**; harmonic-density channel-bounds clamp.

**Platform / packaging**
- VST3 + Standalone only (**VST2 removed**), Windows + Linux.
- CI host-validation via **pluginval (strictness 10)**; Windows installer + Linux tarball + SHA256SUMS packaging.
- **Windows installer hardening**: bundles the VC++ 2015-2022 x64 runtime and installs it when the target machine's runtime is missing, older than 14.30, or has its DLLs deleted despite the registry entry (the "works everywhere but one clean Windows 10 machine" failure mode); redist exit code is verified and failures surface an error with the manual download link instead of a false success.
- **Upgrade reliability**: Setup waits for the previous version's uninstaller to fully finish before copying files (fixes a race where the detached uninstall phase could delete freshly installed files), and removes leftover pre-rebrand `Monolit Distortion.vst3` bundles that would otherwise be scanned alongside the new one (same plugin UID — crashes some hosts).
- **Supply chain / reach**: CI verifies the downloaded redist's Authenticode signature (Microsoft, Valid) before bundling; architecture identifiers moved to `x64compatible`, admitting ARM64 Windows machines running x64 DAWs under emulation.

---

## LED Gain Reduction Meter

- **New GR meter design**: Replaced the single vertical green→yellow→red gradient bar (with dB readout) in `GainReductionMeter::paint()` with a vertical strip of 5 round LEDs that illuminate top-down as gain reduction increases. Thresholds and colours: red `≥85%`, dark amber `≥60%`, amber `≥35%`, green `≥15%`, green `≥0%` (bottom LED stays lit as a floor indicator).
- **Per-LED rendering**: Each lit LED gets a wide low-alpha glow bloom (same two-pass trick as the knob arcs), a tinted border, and a top-left specular highlight; off LEDs get a subtle inset shadow.
- **VCA-style ballistics**: `timerCallback()` normalises the processor's dB reduction via `METER_MAX_DB` and applies fast-attack / slow-release smoothing (coeffs 0.85 / 0.97) to a `displayGR` value.
- **No housing, no label**: Dropped the rounded housing background, border, and top inset shadow — the LEDs float directly on the panel. The "GR" text caption was also removed.
- **Bounds**: Meter resized `S(16)×S(45)` → `S(22)×S(60)` in `resized()` to suit the taller strip. Layout scales uniformly from a 26×72 reference.

---

## Scrollable & Compact Settings Panel

- **Scrollable settings overlay**: Extracted the settings rows into a `SettingsContent` component hosted in a `juce::Viewport`. The panel content now scrolls (vertical neon scrollbar + mouse-wheel) instead of being clipped when the window is short — fixes unreachable bottom rows (Stereo, Scope Length) in compact mode and at 70–80% window scale.
- **Removed window-expand hack**: `showSettingsOverlay()` no longer grows the window to fit; it stays compact and scrolls. `SettingsOverlay` keeps the fixed backdrop, panel frame, "SETTINGS" header, and close button pinned outside the scroll area.
- **Tighter layout**: Row heights 24→20px, gaps 6→4px, label font 12→11px, section headers 10→9px, section gap 16→12px, "SETTINGS" header 12→10px with reduced padding. Content height ~336px → ~272px.
- **Smaller toggle**: `PillToggleLookAndFeel` pill 36×18 → 30×14 (knob auto-scales), keeping the slide animation.
- **Safety**: `SettingsContent` declared before its `Viewport` so destruction order is explicit (viewport detaches the still-valid viewed component first).

---

## v2.1 — Oscilloscope Quality Audit

- **Removed SpinLock from scope pipeline**: `juce::AbstractFifo` is lock-free SPSC by design. The `scopeLock` SpinLock and `bufferLock` CriticalSection were redundant and risked audio-thread stalls. Both removed entirely.
- **Fixed FIFO drain logic in `fillScopeBuffer()`**: Previously read oldest 512 samples from a nearly-full 2048-sample FIFO, causing ~64ms display latency. Now drains excess samples first so the display always shows the most recent audio.
- **Zero-crossing trigger**: `Oscilloscope::timerCallback()` scans the first `SCOPE_TRIGGER_MARGIN` (256) samples of the buffer for a rising zero-crossing on channel 0, stores `triggerOffset`, and both draw functions offset all reads by it. Waveform is now phase-stable across frames.
- **Anti-alias decimation filter**: Both `pushSampleToScope` call sites now average `sample[n]` and `sample[n+1]` before pushing (2-point box filter). Prevents visual aliasing from naive 2x downsampling.
- **Removed `setBufferedToImage(true)`**: Backing bitmap was invalidated every 30Hz frame anyway — pure memory overhead with no benefit.
- **Removed `resized()` timer workaround**: The stop/restart-timer-after-50ms lambda (with unsafe `this` capture) existed only to avoid a race condition that never existed on the single JUCE message thread.
- **Refactored draw functions**: `drawChannelWithGlow` and `drawMonoWithGlow` shared ~130 lines of identical path-building code. Extracted into `buildWaveformPath(numSamples, readSample)` (takes a lambda) and `strokeWithGlow(g, path, colour, mainAlpha)`.
- **Reduced glow stroke passes**: 3 strokes per channel (3px + 2px + 1px) merged into 2 (3px glow + 1px main). Stereo: 6→4 strokes per frame.
- **`SCOPE_TRIGGER_MARGIN = 256`** constant added to `DSPConstants` in `PluginProcessor.h`.
- Tests: All 2033 assertions pass. New `testScopeDrainExcess` test added to `ThreadSafetyTests`.

---

## v1.8 — LFO Destination Routing

- **LFO Destination Parameter**: Added `"lfoDestination"` AudioParameterChoice with 5 destinations
  - 0: Distortion Amount (default, backward compatible)
  - 1: Tone Filter (logarithmic ±2 octave sweep, 2000-20000 Hz)
  - 2: Hi-Pass Filter (logarithmic ±1.5 octave sweep, 20-500 Hz)
  - 3: Dist Mix (linear ±50% swing)
  - 4: Output Gain (linear ±25% swing for tremolo)
- **SmoothedValue for Filter Modulation**: Added `smoothedModulatedToneFreq` and `smoothedModulatedHighPassFreq` (10ms smoothing) to prevent zipper noise during filter sweeps.
- **Bipolar Modulation**: LFO swings ±range around current parameter value for natural, musical modulation.
- **Visual Feedback**: Modulated knob shows pulsing cyan glow ring when LFO is active (30Hz timer with sine wave intensity).
- **GUI**: Added "Target" dropdown in LFO section (5 options: Distortion, Tone, Hi-Pass, Dist Mix, Out Gain) with lock icon support.
- **CustomKnob Modulation Indicator**: Added `setModulationIndicator(bool, float)` method with pulsing glow rendering.
- **Randomization Support**: Added `lfoDestination` to `randomizeAllParameters()` using existing `randomizeChoiceParam()` helper.
- **Unit Tests**: Added `LFODestinationTests` class with 142 new assertions covering all 5 destinations, extreme depth, fast rates, and NaN validation.

---

## v1.6 — Soft Drive (Reduced Internal Drive Scaling)

- **Reduced Main Drive Range**: Distortion drive formula changed from 1.0-8.0 to 1.0-4.0 range for more gradual response at low percentages.
  - `* 7.0f` → `* 3.0f` in main `processBlock` calculation and `prepareToPlay` initialization.
- **Reduced Per-Algorithm Multipliers (50% reduction)**: All 7 clip types now have halved internal drive multipliers.
  - Brutal Fuzz: 4.5f → 2.25f
  - Tube Overdrive: 2.8f → 1.4f
  - Bit Crusher: 3.2f → 1.6f
  - Tape Saturation: 2.5f → 1.25f
  - Transformer Saturation: 3.0f → 1.5f
  - Diode Clipper: 3.8f → 1.9f
  - Decimator: 5.0f → 2.5f
- **Effective Drive Summary**:
  - 10% distortion: was 1.7× algo mult, now 1.3× algo mult
  - 50% distortion: was 4.5× algo mult, now 2.5× algo mult
  - 100% distortion: was 8.0× algo mult, now 4.0× algo mult
- Tests: All 2000 assertions pass.

---

## v1.5 — Sub Guard & Output Limiter

- **Sub Guard Variable-Slope Crossover**: Replaces old 808-Safe toggle with continuous frequency control.
  - Range: 0 Hz (OFF) to 200 Hz with snap points at 60/100/150 Hz.
  - Variable filter slopes: LR24 (60Hz), LR18 (100Hz), LR12 (150Hz).
  - 10ms crossfade for order transitions, 50ms frequency smoothing.
  - Parameter: `"subGuardFreq"` (float, 0-200Hz, default 0=OFF).
- **Output Limiter**: Final stereo-linked safety limiter (always-on). Prevents digital overs at final output stage.
  - `OUTPUT_LIMITER_THRESHOLD_DB = -0.5f`, attack 0.5ms, release 50ms, knee 1dB.
- **Tone Filter**: Post-distortion lowpass for brightness/darkness control. Parameter: `"tone"` (2000-20000Hz, default 20kHz = bright/bypass).
- **Waveshaper Mix**: Parallel waveshaper blend control. Parameter: `"waveshaperMix"` (0-100%, default 0%).

---

## v1.4 — Auto-Gain Compensation & ISP Protection

- **Auto-Gain Compensation**: Maintains consistent perceived loudness as distortion amount changes.
  - Measures input/output RMS with envelope followers (5ms attack, 100ms release).
  - Compensation clamped to -20dB to +12dB range.
  - Applied in oversampled domain after distortion processing.
- **Soft Clipper (ISP Protection)**: Applied at -0.3dBFS with 0.5dB soft knee before downsampling. Prevents inter-sample peaks during sample rate conversion.
- **Input-Dependent Analog Noise (Brutal Fuzz)**: Noise scales with input level for realistic analog behavior. Formula: `noiseAmount = min(abs(x) * 0.01, 0.002)` — caps at 0.2% noise.

---

## v1.3 — Real-Time Audio Safety Audit

- **Removed all logging from processBlock()**: Eliminated 25+ blocking `juce::Logger::writeToLog()` calls. Replaced with atomic debug flags: `debugHadNaN`, `debugHadBufferOverflow`, `debugHadDistortionCorruption`.
- **Latency reporting**: Added `setLatencySamples()` in `prepareToPlay()` to report oversampling latency to host.
- **Tail time reporting**: Fixed `getTailLengthSeconds()` to return 0.5s (compression release time) instead of 0.0.
- **Bypass crossfade**: Added 10ms crossfade via `bypassRamp` to prevent clicks when toggling bypass on/off.
- **DSP state reset**: Thread-safe state reset system with `stateNeedsReset` atomic flag and `resetDSPState()` helper. Resets all envelopes, filters, DC blocker state on preset load.
- **Parameter smoothing**: Added `SmoothedValue` for automation-sensitive parameters (`lfoDepth`, `compWetDry`, `distMix`).
- **Thread safety**: `setStateInformation()` now uses atomic flag handoff instead of directly modifying DSP state from GUI thread.
- Tests: All 1991 assertions pass.

---

## v1.2 — Sub-Linear Harmonic Density Scaling

- **Harmonic Density Control**: Input-level-dependent harmonic scaling to prevent 2-5 kHz harshness at high input levels.
  - High input → fewer harmonics (prevents harshness); Low input → full harmonics (preserves richness).
  - Affected clip types: Tube Overdrive (1), Tape Saturation (3), Transformer Saturation (4).
  - Algorithm: envelope follower (2ms attack, 30ms release) with inverse sqrt scaling: `harmonicScale = 1 / (1 + sqrt(envelope))`.
  - Always-on when distortion is engaged (like transient tamer).
- Tests: Added `HarmonicDensityTests` class with 429 new assertions.

---

## v1.1 — Waveshaper Order Toggle & UI Layout

- **Waveshaper Order Toggle ("Clean Mode")**: Parameter `"waveshaperClean"` (AudioParameterBool, default false = Gritty mode).
  - **Gritty Mode (OFF)**: Tone Filter → Waveshaper (edgier character, potential aliasing).
  - **Clean Mode (ON)**: Waveshaper → Tone Filter (reduced aliasing, smoother analog character).
  - Implemented as conditional lambda-based signal flow in `processBlock()`.
  - GUI: "Anti-Alias" toggle at bottom-left.
- **UI Layout Optimization**: Anti-Alias toggle repositioned below Clean Sub toggle; both stack vertically in the same 60px column.

---

## v1.0 — Code Cleanup & Refactoring

- **Removed Deprecated Code**: Cleaned up 69 lines of unused code.
  - Removed `dcBlockingFilter` member (replaced by manual DC blocker).
  - Removed 4 deprecated normal-rate compression filters (`compLowPassFilter1/2`, `compHighPassFilter1/2`).
  - Removed 3 deprecated normal-rate compression buffers (`compLowBandBuffer`, `compHighBandBuffer`, `compDryBuffer`).
  - Removed unused `lastCompCrossoverFreq` cache variable and `#include <iostream>`.
  - All 1562 tests pass, no functional changes.

---

## Earlier Changes

**VST2 & LA2A Oversampling**:
- VST2 format support added to CMake build.
- LA2A band-split filters moved to oversampled domain for improved anti-aliasing.
- Added ISP protection constants (soft clipper at -0.3dBFS, 0.5dB knee).

**Pre-Distortion Compression & CMake**:
- Pre-distortion transient tamer: 1ms attack, 50ms release, 2.5:1 ratio, -12dB threshold.
- CMake build system with automatic JUCE 7.0.12 fetching.
- Unit tests for pre-compression (47 assertions covering all edge cases).

**Studio Distortion Implementation**:
- Replaced original 5 clip types with 7 professional algorithms from Python prototype.
- Implemented true bypass mode (skips all processing when distortion < 0.5%).
- Fixed input gain to unity at default (removed 0.7× multiplier causing level drop).
- Removed one-pole lowpass filters (12kHz pre, 10kHz post) to preserve high frequencies.
- Lowered DC blocking frequencies (20Hz → 5Hz) to preserve bass.
- Custom DC block filter (R=0.999, ~1Hz cutoff) for minimal phase impact.
- Added `distMix` parameter for parallel distortion blending (0-100%, default 100% wet).
- Fixed loop ordering (sample-first) for proper smoothed parameter consumption.

**Phase Coherence & Transparency**:
- True bypass eliminates all IIR filter phase shift when inactive.
- Pre-hipass default changed: 120Hz → 20Hz (preserves deep bass).
- Level matching: 40Hz sine wave maintains constant amplitude in bypass.

**Initial Changes**:
- Gain reduction meter added (visual compression feedback).
- Hi-pass filter initialization bug fixed (missing pointer dereference).
- Thread-safe scope buffer access improvements.
- Dual-stage DC blocking implementation.
- Dist Mix knob added to GUI (50x50px, between Distortion Amount and Output Gain).
- Clip Type dropdown updated from 5 to 7 clip types.
- Oscilloscope freeze fixed when distortion = 0.

---

## NaN Root Cause Investigation & Fixes

Comprehensive investigation identified and fixed 9 critical NaN sources. Initial test suite had 100+ failures; after all fixes: **100% pass rate**.

**Root Causes & Fixes**:

1. **Test Parameter Setting Race Condition** (`Source/Tests/TestUtilities.h:19-30`)
   - `setParameter()` used `getParameterAsValue()` / `juce::Value` proxy, creating a race where atomic pointers weren't updated before audio processing.
   - Fix: Direct `getParameter()` + `setValueNotifyingHost()`.

2. **Sample Rate Coefficient Calculation** (`Source/PluginProcessor.cpp:287-332`)
   - `exp(-1.0 / (timeConstant * sampleRate))` produced NaN for invalid sample rates.
   - Fix: Validate sample rate (1kHz-500kHz), fallback to 44.1kHz, validate coefficients (must be 0-1).

3. **Parameter Loading Without Validation** (`Source/PluginProcessor.cpp:756-793`)
   - Corrupted atomic pointers could inject NaN into the entire processing chain.
   - Fix: NaN checks for all parameters with safe default fallbacks.

4. **LFO Modulation Calculation** (`Source/PluginProcessor.cpp:810-852`)
   - LFO chain could produce NaN at phase increment division, modulation calc, and final drive.
   - Fix: Validate at each step; safe fallback of 1.0 for distortion drive.

5. **Filter State Management** (`Source/PluginProcessor.cpp:992-1015`)
   - `makeHighPass()` called without validating oversampledSR or highPassFreq.
   - Fix: Validate both inputs (1kHz-1MHz range; 1Hz to Nyquist); check state before dereferencing.

6. **Automatic NaN Recovery System** (`Source/PluginProcessor.cpp:1041-1047`)
   - NaN in filter state persisted forever.
   - Fix: Detect NaN after filter processing, reset filter state, zero the buffer.

7. **Pre-highpass Filter Instability** (`Source/PluginProcessor.cpp:469-472, 1008-1012`)
   - Second-order biquad at 20Hz / 176kHz oversampled rate was numerically unstable.
   - Fix: Replaced with `makeFirstOrderHighPass()`.

8. **DC Blocking Filter Instability** (`Source/PluginProcessor.cpp:479-481, 511-516, 750, 990`)
   - DC blocking at 5Hz produced extreme frequency ratios causing IIR NaN.
   - Fix: First-order filters; increased cutoff from 5Hz to 20Hz.

9. **Manual DC Blocker Implementation** (`Source/PluginProcessor.cpp:1269-1293`, `Source/PluginProcessor.h:163-166`)
   - Even first-order JUCE IIR produced NaN in `dcBlockingFilter2`.
   - Fix: Replaced with one-pole DC blocker: `y[n] = x[n] - x[n-1] + R * y[n-1]` (R=0.995, ~35Hz cutoff).

**Files Modified**: `Source/PluginProcessor.cpp` (~300 lines), `Source/PluginProcessor.h`, `Source/Tests/DistortionTests.cpp`, `DSPConstants::DC_BLOCKING_FREQ` (5Hz → 20Hz).
