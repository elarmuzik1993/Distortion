# Installing Sledge Distortion

Sledge Distortion is a **VST3** plugin on every platform, plus **AU** and a
**Standalone** app on macOS. Install it, then load it on a track inside your DAW.

> **Is it safe? Why does my OS warn me?**
> Sledge is free software under the GPL v3 and the builds are **not yet code-signed**
> (signing is a paid certificate we'll add as the plugin grows). Unsigned does
> **not** mean unsafe — it just means your OS can't verify the publisher name,
> so it shows a caution prompt. Every release is built in public on GitHub
> Actions from the source in this repo, and each download has a matching
> **SHA256** checksum, so you can confirm the file arrived intact. The steps
> below get you past the prompt in a few seconds. Source code and releases:
> <https://github.com/elarmuzik1993/Distortion>.

---

## Windows

**Recommended: the ZIP (no SmartScreen prompt).**

1. Download `SledgeDistortion-<version>-Windows.zip`.
2. Right-click → **Extract All**.
3. Copy `Sledge Distortion.vst3` into your VST3 folder:
   ```
   C:\Program Files\Common Files\VST3\
   ```
   Windows asks for **administrator permission** to write there. If you'd rather
   not grant it, copy the plugin to your own folder instead and add that path to
   your DAW's plugin search paths:
   ```
   %LOCALAPPDATA%\Programs\Common\VST3
   ```
4. **If the plugin doesn't appear, or your DAW says it failed to load**, run
   `vc_redist.x64.exe` from the ZIP and rescan. This installs the Microsoft VC++
   2015–2022 runtime, which the plugin needs and which clean Windows 10 machines
   often lack. It's safe to run even if you already have it.
5. Rescan plugins in your DAW. Done.

> The ZIP avoids the SmartScreen "Windows protected your PC" box, because
> nothing unsigned is *run* — you're copying a folder. Windows still asks for
> administrator permission at step 3 if you install to the shared VST3 folder;
> that's a normal file-permission prompt, not a security warning about Sledge.

**Prefer an installer?** `SledgeDistortion-<version>-Windows.exe` also exists. It
places the plugin automatically **and** installs the VC++ runtime for you — but
because it's unsigned, Windows SmartScreen shows a blue "Windows protected your
PC" box. Click **More info → Run anyway** to proceed. If you're on a fresh
Windows 10 machine, the installer is the more reliable choice.

**System requirements:** 64-bit Windows 10 or later (ARM64 Windows works via x64
emulation).

---

## macOS

The macOS build is **unsigned** (ad-hoc signed, no Apple Developer ID), so macOS
asks for one extra click the first time you open the installer.

1. Open `SledgeDistortion-<version>-macOS.pkg`. Because it's unsigned, macOS
   blocks the first double-click:
   - **macOS 15 (Sequoia) and later:** click **Done**, open **System Settings →
     Privacy & Security**, scroll down to the message about the `.pkg` and click
     **Open Anyway**, then confirm with your password.
   - **macOS 11–14:** **right-click the `.pkg` → Open**, then confirm.

   It installs to:
   - VST3 → `/Library/Audio/Plug-Ins/VST3`
   - AU → `/Library/Audio/Plug-Ins/Components`
   - Standalone → `/Applications`
2. Rescan plugins in your DAW. Done. The installer clears the download
   quarantine and refreshes the Audio Unit list itself (2.5.0 and older needed
   the Terminal step below).

> If Logic Pro doesn't list the AU, open **Settings → Plug-in Manager**, select
> Sledge Distortion and click **Reset & Rescan Selection**.

**Comfortable with Terminal?** This downloads and installs the latest release with
no security prompt (files fetched with `curl` aren't quarantined). It asks for your
login password:
```bash
url=$(curl -fsSL https://api.github.com/repos/elarmuzik1993/Distortion/releases/latest | grep -o 'https://[^"]*-macOS\.pkg' | head -n1) && curl -fL -o /tmp/SledgeDistortion.pkg "$url" && sudo installer -pkg /tmp/SledgeDistortion.pkg -target /
```

**Prefer not to use the installer?** `SledgeDistortion-<version>-macOS.zip`
contains the VST3 and AU bundles to copy into the folders listed above by hand.
Then clear the quarantine flag in **Terminal** (it needs `sudo` because those
folders belong to the system; enter your login password when asked):
```bash
sudo xattr -dr com.apple.quarantine "/Library/Audio/Plug-Ins/VST3/Sledge Distortion.vst3"
sudo xattr -dr com.apple.quarantine "/Library/Audio/Plug-Ins/Components/Sledge Distortion.component"
```
Note the Standalone app ships only in the `.pkg`.

**System requirements:** macOS 11.0 (Big Sur) or later. Universal binary — runs
natively on both Apple Silicon and Intel.

---

## Linux

1. Download `SledgeDistortion-<version>-Linux.tar.gz`.
2. Unpack it and run the installer script:
   ```bash
   tar -xzf SledgeDistortion-*-Linux.tar.gz
   cd SledgeDistortion-*-Linux
   ./install.sh                # for you:      ~/.vst3
   sudo ./install.sh --system  # for everyone: /usr/lib/vst3
   ```
   `./install.sh --dir PATH` installs into any other folder your host scans.
   Running it again upgrades in place. Prefer to do it by hand? Copy
   `Sledge Distortion.vst3` into `~/.vst3`; extract the archive first rather than
   straight into `~/.vst3`, which would bury the plugin a level too deep for some
   hosts and leave the licence files loose in your plugin folder.
3. Rescan plugins in your DAW. Done.

The folder you unpacked also holds `LICENSE.txt` and `THIRD-PARTY-NOTICES.md`.
Copies of both travel inside the `.vst3` bundle as well, so the terms stay with
the plugin wherever it ends up.

No signing prompts on Linux.

---

## Verify your download (optional)

Each release ships a `SHA256SUMS` file listing every download. To confirm your
file arrived complete and uncorrupted, hash the one you downloaded and compare
it against the matching line:

- **Windows (PowerShell):** `Get-FileHash <the-file-you-downloaded> -Algorithm SHA256`
- **macOS / Linux:** `shasum -a 256 <the-file-you-downloaded>`

> This catches a truncated or corrupted download. It is not a substitute for
> code signing: `SHA256SUMS` is published on the same release page as the files
> it describes, so anyone who could alter one could alter both. Signing is
> tracked and will replace this.

---

## Formats & hosts

| Format | Platforms | Example hosts |
|--------|-----------|---------------|
| VST3 | Windows, macOS, Linux | Ableton Live, FL Studio, Cubase, Reaper, Bitwig |
| AU | macOS | Logic Pro, GarageBand |
| Standalone | macOS | run without a DAW to try it out |

> The Standalone app currently ships on macOS only, in the `.pkg`. Windows and
> Linux downloads contain the VST3 plugin.

## Uninstalling

Delete `Sledge Distortion.vst3` (and on macOS the `.component`) from the folders
listed above. Windows installer users can also uninstall from
**Settings → Apps**; it asks whether to delete your presets, settings and NAM
profiles too (default: keep). On Linux, run `./uninstall.sh` from the unpacked
folder (add `--system` or `--dir PATH` to match how you installed, and `--purge`
to delete presets, settings and profiles as well).

---

**Next:** the [User Guide](docs/USER_GUIDE.md) explains every control, with a quick start.

Trouble? Found a bug? Sledge has a built-in **Report a Bug** button in its
Settings panel (anonymous, opt-out) — or open an issue at
<https://github.com/elarmuzik1993/Distortion/issues>.
