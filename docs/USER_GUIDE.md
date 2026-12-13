# Sledge Distortion: User Guide

Sledge Distortion is a distortion plugin for bass, 808s, guitars, drums and vocals. It
keeps your low end clean while it distorts the rest, and it can also play your own NAM amp
and pedal captures. This guide explains every control in plain terms.

Not installed yet? See [INSTALL.md](../INSTALL.md).

---

## Quick start

1. **Insert it** on a track, like any other effect.
2. **Pick a preset** from the box at the top left. *808 Safe* and *Bass Driver* are good
   starting points for low end, *Warm Tube* and *Vintage Tape* for gentle colour, *Hard
   Clip* and *EXTREME* for heavy sounds.
3. **Turn Drive** (the big knob in the middle) until you like the grit. A fresh
   instance starts on Tube Overdrive at 20%, a light warmth; most of the grit is in the
   upper half.
4. **Set Sub Guard** if the bass gets muddy: it keeps everything below its frequency clean.
5. **Use Blend** to blend clean signal back in, and **Output Gain** to match the level.

Auto Gain is on by default, so turning the drive up does not make the track much louder.

---

## The main knobs (bottom row, left to right)

| Knob | What it does |
|---|---|
| **Sub Guard** | Keeps the lows clean. Everything below the set frequency (up to 200 Hz) bypasses the distortion and is added back afterwards. Turn it fully left (25 Hz or below) to switch it off. Start around 80–120 Hz for 808s and bass. |
| **Input Gain** | How hard the signal hits the distortion. The centre is unchanged; fully right adds 9 dB, fully left turns it down to silence. |
| **Shape** | One-knob voicing. Left (Bark) pushes the mids for a forward, aggressive sound; centre (Flat) does nothing; right (Scoop) cuts the mids and brightens the top. Double-click to reset to Flat. |
| **Blend** | Blend of distorted and clean signal inside the distortion stage. 100% is fully distorted; lower it for parallel distortion that keeps the original punch. The clean part still goes through Tone, the compressor and the EQ, so the two stay glued together (MIX, below, is different). Called "Dist Mix" before. |
| **Drive** | How much distortion. It starts clean: the first 10% fades the distortion in, and from there it builds up steadily, with the top of the knob the heaviest. Below 0.5% (with the compressor off) the distortion is skipped entirely and the sound passes through clean. EXTREME pushes the whole range much harder. Called "Distortion Amount" before. |
| **Tone** | Smooths the top end of the distortion, from 2 kHz (dark) to 20 kHz (fully open). |
| **Harmonics** | Adds an extra waveshaper after the distortion for more harmonic density. 0% leaves it out. Called "Wave Mix" before. |
| **Output Gain** | Final level, ±9 dB. The centre is unchanged. |

**MIX** (the slider under the preset box) blends the whole processed sound with your dry
signal. 100% is fully processed. Its clean part skips the effect: no distortion, compressor or
EQ.

---

## The clip-type column (between Drive and Tone)

- **Clip type** (top button): the character of the distortion. Click to step to the next
  one, double-click for the full list:
  - *Brutal Fuzz*: thick, saturated fuzz
  - *Tube*: warm, smooth overdrive
  - *Bit Crusher*: lo-fi, reduced bit depth
  - *Tape*: soft, compressed saturation
  - *Transformer*: dense, gluey saturation
  - *Diode*: hard, bright clipping
  - *Decimator*: lo-fi, reduced sample rate
- **EXTREME**: pushes the drive another 9 dB for very heavy sounds (the glass artwork
  cracks while it is on).
- **BOOST**: a clean lift in front of the distortion that drives it harder and brighter,
  like a boost pedal before an amp.
- **PROFILE**: plays a NAM capture instead of the clip type (see below).
- **CLIP / NAM** switch (under the column): chooses whether the clip type or the loaded
  NAM profile plays.

---

## NAM profiles (prototype)

NAM (Neural Amp Modeler) profiles are `.nam` files that capture a real amp or pedal. Many
are free to download online.

- **Where profiles come from**: a NAM profile is a capture of a real amp or pedal, made with
  Neural Amp Modeler. Thousands are shared for free on **TONE3000** (tone3000.com): PROFILE →
  **Get more profiles at TONE3000 (free)...** opens it in your browser. Download a tone there,
  unzip it if needed, and drop its `.nam` files on Sledge. Check each tone's licence on its
  page before sharing the files yourself.
- **Load profiles**: click **PROFILE** and choose **Load profile...** (you can pick several),
  or simply **drag `.nam` files or whole folders onto the plugin window**. They are copied
  into Sledge's own Profiles folder, so your projects keep working if you move or delete the
  originals. A profile already in the library, even under another name, is not copied again:
  Sledge tells you which file it already has and loads that.
- **Factory profiles**: Sledge comes with a set of profiles, which it puts in the
  **Factory** folder of your library the first time it runs. Delete any you don't want;
  they won't come back. Their creators and licences are listed in THIRD-PARTY-NOTICES.md.
- **Use the profiles you already have**: PROFILE → **Find profiles on this computer...** looks
  for folders of `.nam` files (your TONE3000 downloads, packs you unzipped) and lists them
  with tick boxes; the ones you keep ticked are added to the browser. Or add one folder with
  **Add profile folder...**. Nothing is copied: the profiles stay where they are, and new ones
  you put in those folders show up on their own. Each folder gets its own entry in the PROFILE
  menu, with **Remove from Sledge**. A folder whose profiles are all already in Sledge (a pack
  you imported earlier) isn't added; Sledge tells you so. Until you have searched or added a
  folder, the PROFILE menu asks at its top: **Already have NAM profiles? Find them on this
  computer...**
- **Browse**: the small arrows on the ends of the PROFILE button step through your library.
  A card shows the name of each profile as it loads, with the folder it sits in. In the
  PROFILE menu, profiles are grouped in submenus by folder (the factory set under
  **Factory / viciousaudio**), and the folder holding the profile that plays is ticked. The same profile in two places (renamed,
  or in the library and in a linked folder) is listed once, so the arrows and Randomize never
  play it twice. A linked folder holding only copies says "All 28 already listed above".
- **Switch engines**: the **CLIP / NAM** switch flips between the clip types and the loaded
  profile without reloading. With nothing loaded, NAM brings back your last profile, or the
  first time, the factory **Von Werlhof XXX808** (an 808-style drive).
- **Remove**: PROFILE → **Clear profile**. **Show library folder** opens the folder in your
  file browser.
- Drive sets how hard the capture is driven, and EXTREME pushes it further.
- New instances reopen your last profile; turn that off in Settings → **Recall Profile**.

---

## Top bar

- **Preset box**: factory presets and your own. Choose **Save Preset...** to save the
  current sound, **Delete Preset...** to remove one of yours.
- **Randomize**: a random sound to spark ideas. **Right-click** it to lock controls so
  Randomize leaves them alone (you can also right-click a knob to lock it). It keeps
  the engine you are on: on **NAM** it loads a different profile from your Profiles
  folder, on **CLIP** it picks a clip type and leaves your profile alone. Lock
  **NAM Profile** to keep the profile while the knobs roll. It also draws an EQ
  curve (a tilt, smile, scoop, peak, notch or "telephone" band, or flat); lock
  **EQ Curve** to keep yours. The EQ's power button is left as it is.
- **◀ ▶** (under Randomize): back and forward through your rolls. Anything you
  tweaked on a roll is kept when you come back to it. Locked controls stay put.
- **Mutate**: a small random step from the current sound, for refining a roll you
  like. Knobs move a little; switches change only now and then, and so does Sub
  Guard turning on or off; the profile never changes.
- **Gear**: opens Settings.
- **Scope, XY and EQ buttons**: show or hide the oscilloscope, and turn the XY Morph pad or
  the graphic EQ on or off (only one of the two at a time).
- **LFO** and **COMPRESSION**: tick the box to switch each on, click the name to open its
  panel.

---

## The screen: oscilloscope, XY Morph and graphic EQ

The large display shows your waveform. It can also host one of two tools:

**XY Morph**: drag anywhere on the display to morph several distortion settings at once.
Left to right adds drive; bottom to top goes from Bark (mid push) to Scoop (mid cut). A puck and a short trail
show where you are, with a readout of the drive and Shape.

**Graphic EQ**: draw an EQ curve straight onto the display. Each of the 31 dots is one
third of an octave, from 20 Hz to 20 kHz, and can cut down to −24 dB or boost up to +12 dB.

- Drag across the dots to draw. Hover a dot to see its frequency and level.
- **Double-click** to flatten the whole curve.
- The **first and last dots are filters**: drag the first one down for a high-pass (low
  cut), the last one down for a low-pass (high cut). At 0 dB or above they are off. A ring
  on the curve marks where each filter starts.
- The **power button** in the top-left corner bypasses the EQ for an A/B comparison; your
  curve is kept.
- The EQ is part of each preset and session, and works even with the distortion off, so
  you can use Sledge as an EQ alone.

---

## LFO (movement)

The LFO moves a control up and down automatically, for wobbles, pulses and tremolo.

- **Rate**: speed, in Hz. Press **SYNC** to lock it to your song's tempo instead; Rate then
  picks a note length (1/1 to 1/32, including triplets).
- **LFO Depth**: how far it moves the target.
- **Wave**: the movement's shape: sine, triangle, square, saw or random.
- **Target**: what it moves: Drive, Tone, Shape, Blend or Output Gain.
- **INV**: reverses the direction of the movement.

Knobs being moved by the LFO pulse so you can see what is happening.

---

## Compression

An LA-2A-style compressor that evens out the level after the distortion.

- **Peak Reduction**: how much it compresses. The meter shows the gain reduction.
- **Makeup Gain**: brings the level back up after compressing (±12 dB).
- **Mode**: *Compress* (gentle, 3:1) or *Limit* (firm, 12:1).

---

## Settings (gear button)

**Processing**
- **Smooth Tone**: puts the Tone filter after the Harmonics waveshaper, so it also softens the
  harmonics the waveshaper adds. Off (default) is grittier. It only matters with
  Harmonics turned up and Tone turned down. (Called "Anti-Alias" before; aliasing is
  handled by Oversampling.)
- **Oversampling**: Off, 2x or 4x (default). Higher sounds cleaner on bright, heavy
  distortion and uses more CPU.
- **Auto Gain**: keeps the level steady as you change the drive. On by default.
- **Linear Phase**: linear-phase oversampling filters instead of the default ones. It removes
  a small phase shift in the top octave, but adds about 0.8 ms of latency and a faint
  pre-ring on sharp hits. Off (default) suits playing live. Blending with MIX never phases
  either way: the clean signal is always lined up with the processed one. (Called "Lin.
  Phase Dry" before.)
- **Legacy Filter**: turns the Shape knob back into the filter knob from version 2.3, for
  old projects. Sessions that used it switch it on by themselves.
- **Recall Profile**: new instances reopen your last NAM profile.
- **Mono Input**: if a mono source (a bass or guitar on one input) plays from only one
  speaker, switch this on to centre it. A light in the title bar tells you when Sledge
  spots a one-sided signal.

**Interface**
- **Window Scale**: plugin size, 70% to 100% (80% to start).
- **Tooltips**: hover help on the controls (on to start; turn it off once you know them).
- **Oscilloscope**: switch it off to fold the window down to a compact strip of controls.
- **Overlay**: Off, XY Morph or Graphic EQ on the display.
- **Stereo** and **Scope Length**: how the oscilloscope draws.

**Diagnostics**
- **Bug Reports**: sends anonymous crash and error reports, and a once-a-day usage ping, so
  problems can be fixed. On by default; switch it off any time (both stop). **Report a Bug** lets you describe a problem yourself.
  What is sent is described in [PRIVACY.md](PRIVACY.md).

---

## Tips

- **808s and bass**: Sub Guard at 80–120 Hz, Shape slightly toward Bark, Tube or Tape.
  The sub stays clean and solid; the distortion adds harmonics you hear on small speakers.
- **Drums**: Transformer or Tape with Blend around 50% keeps the transient punch.
- **Vocals**: low Drive, Tube, Blend 30–50%, Tone around 8–10 kHz.
- **Too harsh?** Lower Tone, try Shape toward Bark, or switch on Smooth Tone.
- **Too quiet or loud after tweaking?** Check that Auto Gain is on, then trim Output Gain.

---

## Help

Found a bug or have a question? Use **Report a Bug** in Settings, or open an issue at
<https://github.com/elarmuzik1993/Distortion/issues>. Telling us which DAW you use and
whether Sledge worked in it helps a lot:
[DAW compatibility results](https://github.com/elarmuzik1993/Distortion/issues/39).
