Sledge Distortion: XMAS / now on macOS post
===========================================

Ready to post
  sledge-launch-feed.png      Instagram feed / ad, 1080 x 1350 (4:5)
  sledge-launch-story.png     Stories / Reels, 1080 x 1920 (9:16)
  caption.md                  post caption, hashtags, and the ad text for Meta Ads Manager

Full resolution
  hires/sledge-launch-feed@3x.png    3240 x 4050
  hires/sledge-launch-story@3x.png   3240 x 5760
  hires/sledge-launch-post.pdf       both, one per page, losslessly embedded

Headline options
  variants/sheet.png          the six headlines side by side; variants/1-6.png full size

Source, for re-rendering
  post.html                   the design (edit text and layout here)
  assets/                     the plugin image (ui.png, 2880 x 1692) and the logo (logo.png, 4x docs/images/logo.png)
  render.js                   writes the PNGs above (Node.js with Playwright)
  warp.py                     draws the tilted plugin window at full quality (Python: Pillow, numpy)
  make-pdf.py                 packs the 3x PNGs into the PDF (Python: img2pdf)
  variants.js                 renders the headline options
  snapshot.sh                 re-renders assets/ui.png from the plugin itself

The scripts expect this folder at marketing/launch inside a local copy of the
Sledge Distortion repository: post.html takes the Orbitron font from the repo's
Resources folder, and snapshot.sh builds and runs the repo's screenshot tool.
Nothing needs to be committed; the folder can stay untracked.

snapshot.sh also needs the screenshot-tool additions (--pixel-scale, --marketing,
--param, --signal-hz, --signal-amp). They are in screenshot-tool.patch, refreshed to
apply to the current repo (with --profile-search); apply it with:
git apply marketing/launch/screenshot-tool.patch
The snow is seeded, so re-renders come out the same.
