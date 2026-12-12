# Website download links

Release assets carry the version in their name (`SledgeDistortion-2.6.0-macOS.pkg`),
so there is no fixed URL for "the latest Mac installer". Two ways to link it:

## 1. Always the latest (recommended)

Paste this where the download button goes. It asks GitHub for the latest release and
points each button at that release's file; if the lookup fails (offline, rate limit),
the buttons still open the release page.

```html
<a id="dl-mac" href="https://github.com/elarmuzik1993/Distortion/releases/latest">Download for macOS (.pkg)</a>
<a id="dl-win" href="https://github.com/elarmuzik1993/Distortion/releases/latest">Download for Windows (.exe)</a>
<a id="dl-linux" href="https://github.com/elarmuzik1993/Distortion/releases/latest">Download for Linux (.tar.gz)</a>
<span id="dl-version"></span>

<script>
fetch("https://api.github.com/repos/elarmuzik1993/Distortion/releases/latest")
  .then(r => r.ok ? r.json() : Promise.reject(r.status))
  .then(rel => {
    const pick = (suffix) => rel.assets.find(a => a.name.endsWith(suffix));
    const links = { "dl-mac": "-macOS.pkg", "dl-win": "-Windows.exe", "dl-linux": "-Linux.tar.gz" };
    for (const [id, suffix] of Object.entries(links)) {
      const asset = pick(suffix), el = document.getElementById(id);
      if (asset && el) el.href = asset.browser_download_url;
    }
    const v = document.getElementById("dl-version");
    if (v) v.textContent = rel.tag_name;
  })
  .catch(() => { /* keep the release-page fallback */ });
</script>
```

GitHub allows 60 unauthenticated API calls an hour per visitor IP, which a download
page never comes near.

## 2. A fixed link per release

`https://github.com/elarmuzik1993/Distortion/releases/download/v<version>/SledgeDistortion-<version>-macOS.pkg`

Update it on every release.

## What to say next to the Mac button

The build has no Apple Developer ID, so the first open is blocked once:

> **macOS 11 or later, Apple Silicon and Intel.** On first open macOS says it can't
> check the installer. Open **System Settings → Privacy & Security**, scroll down and
> click **Open Anyway** (macOS 14 and older: right-click the file → **Open**).
> Full steps: [INSTALL.md](https://github.com/elarmuzik1993/Distortion/blob/main/INSTALL.md#macos).

Link the GPL source (the repository) and `SHA256SUMS` from the same release next to it.

## Install from Terminal, no warning

A file `curl` downloads is never marked as downloaded from the internet, so macOS
does not check it and shows no warning. Offer this as a second option for people
comfortable with Terminal; it always fetches the latest release:

```bash
url=$(curl -fsSL https://api.github.com/repos/elarmuzik1993/Distortion/releases/latest | grep -o 'https://[^"]*-macOS\.pkg' | head -n1) && curl -fL -o /tmp/SledgeDistortion.pkg "$url" && sudo installer -pkg /tmp/SledgeDistortion.pkg -target /
```

It asks for the user's login password (`sudo`), because the plug-ins go into system
folders. The installer's own script still clears quarantine and refreshes the AU list.

Only a Developer ID signature plus notarization removes the warning for the normal
download button (CI does both once the `APPLE_*` secrets are set). Changing the
format (`.dmg`, `.zip`) or self-signing does not help.
