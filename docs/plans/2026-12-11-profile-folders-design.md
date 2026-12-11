# Profile folders and "Find profiles on this computer" — design

Date: 2026-12-11. Status: built (branch `feat/profile-folders`).

## Problem

Users already keep NAM profiles somewhere: the TONE3000 app's library, a
downloads folder, a pack they unzipped. Today Sledge only sees a profile after
it is imported one by one ("Load profile...", drag and drop), which copies it
into Sledge's own library. Users want Sledge to find the profiles they already
have.

## Goals

- Profiles in folders the user chooses appear in the browser arrows and
  Randomize without being copied.
- A one-off search of the whole computer finds those folders for the user.
- New files dropped into a linked folder show up with no rescan.
- **Sessions never lose a profile** (the existing invariant): a session that
  used a linked profile still opens after the file is moved or deleted.

## Non-goals

- Scanning silently, or on every launch. A full-disk walk takes minutes, reads
  every directory the user has, and would sweep in sample packs and backups.
- Watching folders through OS file events. The library already re-reads its
  folders on every step.
- Cabinet IRs (`.wav`). Sledge has no IR loader.

## Design

### 1. Linked folders

- Stored in `settings.xml` as the attribute `profileFolders`: absolute paths,
  one per line, in the order added. Written through
  `PluginEditor::writeSettingsAttribute`, so `SettingsState::saveToFile` keeps
  it (it starts from the file on disk).
- `ProfileLibrary` takes them besides its root:
  `ProfileLibrary(root, linkedFolders)`.
- `list()` returns the library's own profiles first (as today), then each linked
  folder's, in the order the folders were added, natural order by relative path
  within each. The arrows, Randomize and positions all go through `list()`, so
  they need no change.
- **Overlaps** never list a file twice: a linked folder that is the library or
  inside it is ignored; a linked folder that contains the library skips the
  library's subtree; two linked folders where one holds the other list the outer
  one only; the same file reached twice is listed once.
- **Bounded reads**: a linked folder is read to depth `kLinkedMaxDepth` (6) and at
  most `kLinkedMaxProfiles` (2000) profiles; hidden files and folders are
  skipped. A missing linked folder (unplugged drive) lists nothing and stays
  linked.
- The card shows a linked profile as `<folder name> › <file name>`.

### 2. Sessions never lose a profile

A linked file can be moved or deleted behind Sledge's back, and only the
library is searched by content today. So:

- When a profile **outside the library** finishes loading (loader thread), it is
  copied to `<product dir>/ProfileCache/<fingerprint>.nam` if not already there.
  The cache is not browsed.
- `findByFingerprint` searches the library, then the linked folders, then the
  cache. A session whose linked file is gone loads the cached copy.
- Cost: one ~300 KB copy per distinct linked profile ever played. No eviction in
  v1 (100 profiles are ~30 MB); revisit if it grows.

### 3. Find profiles on this computer

- PROFILE menu: **Find profiles on this computer...**, offered at the menu's
  top until used or a folder is linked (see As built).
- A background `juce::Thread` walks every drive root (Windows: each fixed drive;
  macOS: `/Users/<me>` and `/Volumes/*`; Linux: `$HOME`, `/mnt`, `/media`),
  skipping system and app folders (`Windows`, `Program Files*`, `ProgramData`,
  `$Recycle.Bin`, `System Volume Information`, `AppData\Local\Temp`,
  `/System`, `/Library` (but not `~/Library/Application Support`), `/proc`,
  `node_modules`, `.git`, hidden folders except the known app folders below),
  symlinks not followed. It stops early on Cancel.
- Progress: folders scanned and profiles found, every 100 ms, to a modal dialog
  with Cancel.
- Result: the **folders that directly hold profiles**, collapsed upwards so a
  pack with 40 subfolders reads as one entry (the nearest common folder that
  holds at least 2 of them and no more than `kCollapseMaxDepth` 2 levels above),
  each with its profile count and a tick box, ticked by default. Sledge's own
  library and already-linked folders are left out.
- **Add selected** links them. Nothing is copied.
- Known app folders are checked first and listed first, so a cancelled scan
  still finds them: TONE3000 desktop app `%APPDATA%\TONE3000\Library` on Windows
  (seen on the owner's machine), `~/Library/Application Support/TONE3000/Library`
  on macOS (unverified).

### 4. Managing folders

PROFILE menu, under a **Profile folders** submenu: each linked folder with its
profile count, Show in Explorer/Finder, Remove; then **Add folder...**. Removing
a folder only unlinks it.

## Interactions

- Import (Load profile..., drag and drop) is unchanged: it still copies in.
- Factory profiles (`Factory/`) are part of the library and list first.
- `lastProfile` and Randomize history store paths; a linked path that is gone
  resolves by fingerprint as in section 2.
- Unit tests and console tools read no settings, so they link no folders.

## Risks

- **Slow listing**: each arrow click re-reads every linked folder on the
  message thread. The sandbox measures it (below); if a large folder is too
  slow, cache each folder's listing and refresh it on a background thread.
- **Network drives**: a linked folder on a slow share would stall the arrows.
  The full-disk search skips network drives; Add folder... allows them.
- **Privacy**: the search reads directory names only, never file contents
  beyond `.nam` extensions, and nothing leaves the machine.

## Sandbox prototype

Branch `feat/profile-folders`, worktree beside the main checkout, its own build
folder and scratch folders only (no real library or settings touched). It
implements section 1 and the cache lookup of section 2 in `ProfileLibrary`, plus
the folder search of section 3 as a pure function, with unit tests. Results:
see "Sandbox results" below.

## Sandbox results (2026-12-11, Windows 11, Debug build)

All of section 1, the cache of section 2 and the search of section 3 are
implemented in `ProfileLibrary` and covered by unit tests (linked listing and
overlaps, the depth limit, the cache after a file is deleted, the search on a
fake disk with a pack, system/hidden/AppData folders, plugin bundles,
CMake `_deps`, excluded library and linked folders, Cancel). `verify.sh` passes
(7400 assertions).

**Listing speed.** The first run took **2.9 s** to list 2,100 profiles, and
Sledge's *existing* library listing was as slow: its sort worked out each
file's relative path inside every comparison. Working each path out once
brought both to **~110 ms** (Debug, 2,100 profiles across 50 subfolders). A
test now bounds both at 500 ms. That fix is worth taking on its own.

**Search on a real machine** (owner's home folder, read only, opt-in test
`DISTORTION_SCAN_REAL=1`): 12,362 folders in **2.5 s**. It found:

| Profiles | Folder |
|---:|---|
| 2 | `AppData\Roaming\TONE3000\Library` (known app folder, listed first) |
| 808 | `Desktop\MONOLIT BEATZ\NAM` (a pack of subfolders, collapsed into one row) |
| 28 | `Distortion\Resources\Profiles\viciousaudio` (a developer's repo) |
| 20 | `Documents\Two notes Audio Engineering\Captures\Stock` (real NAM files) |
| 9 + 3 | example and test models in a developer checkout |

The first real run also listed Sledge's own VST3 bundle and CMake `_deps`
copies (18,878 folders, 10.4 s); skipping plugin bundles (`*.vst3`,
`*.component`, `*.app`, `*.bundle`, `*.vst`, `*.aaxplugin`) and `_deps` removed
them.

**Changes to the design from the sandbox**

- Plugin and app bundles are never searched (section 3).
- The listing sort fix ships with the feature (or before it).
- A found folder can hold files with a `.nam` extension that are not NAM
  profiles; they fail like any broken profile (amber pill, error on the card).
  Not seen on this machine, so no up-front vetting in v1.

## As built

- The offer is the top of the PROFILE menu ("Already have NAM profiles? Find
  them on this computer..."), shown until the search has run
  (`profileSearchOffered`) or a folder is linked. A first version opened the
  window by itself on an editor open after the first-run notice; Linux
  pluginval's editor test died on it with an X11 `BadAtom`, and a window that
  pops up when the plugin opens is unwelcome in a host anyway.
- Each result row shows the folder's label and count, its full path dimmed
  underneath; clicking anywhere on the row toggles it.
- Folder labels: a generic name (`Library`, `Profiles`, `Captures`...) takes
  its parent's (`TONE3000 Library`).
- A processor test plays a profile from a linked folder, deletes the file, and
  restores the session from the cached copy.
- Copies are refused twice over. Importing a profile the library already holds,
  under any name, loads the library's file and says so instead of adding a
  second copy. Browsing lists each profile once (size, then a 16 KB middle and
  end key, then the full fingerprint, all cached by path and date), keeping the
  first, so the library's copy beats a linked folder's; the arrows and
  Randomize never land on the same sound twice.
