#pragma once

#include <JuceHeader.h>
#include <functional>
#include <map>
#include <mutex>
#include <vector>

// The user's NAM profile library: a folder Sledge owns, next to Presets, that the
// browser arrows step through. A profile loaded from anywhere else is copied in
// first, so a session points at the library's copy and keeps working when the
// original is moved or deleted.
//
// Every call reads the folder afresh, so files added or removed in Explorer or
// Finder show up on the next step. Reads and copies files: never call it from
// the audio thread.
class ProfileLibrary
{
public:
    explicit ProfileLibrary(juce::File rootFolder) : root(std::move(rootFolder)) {}

    // A library that also lists the profiles in folders the user linked, read in
    // place (docs/plans/2026-12-11-profile-folders-design.md), and that looks in
    // `cacheFolder` (copies of linked profiles sessions used) when finding a
    // profile by content.
    ProfileLibrary(juce::File rootFolder, juce::Array<juce::File> linkedFolders, juce::File cacheFolder = {})
        : root(std::move(rootFolder)), linked(std::move(linkedFolders)), cache(std::move(cacheFolder)) {}

    static constexpr int kLinkedMaxDepth = 6;         // subfolder levels read in a linked folder
    static constexpr int kLinkedMaxProfiles = 2000;   // per linked folder

    // The linked folders that are actually read: not the library or inside it, not
    // inside another linked folder, each once. Missing folders stay (they list nothing).
    juce::Array<juce::File> effectiveLinkedFolders() const;

    // Where list() found `file`: the library (-1) or the linked folder at this index
    // of effectiveLinkedFolders(). -2 if it is in neither.
    int sourceOf(const juce::File& file) const;

    // For each folder of effectiveLinkedFolders() (same index), how many of its
    // profiles list() leaves out because the same profile is listed earlier (in the
    // library or a folder before it). A folder whose profiles are all copies would
    // otherwise read as empty in the menu. Reads the folders again: call it only
    // when a folder lists nothing.
    std::vector<int> copiesHiddenPerLinkedFolder() const;

    // What linking `folder` would change: how many profiles it holds and how many of
    // them list() would gain. `covered` when it would add no folder at all (the
    // library, inside it, or inside / equal to a folder already linked). A folder
    // with profiles that adds none, or a covered one, is not worth linking; an
    // empty folder still is (a download folder filled later). Reads the folders.
    struct LinkPreview
    {
        int profiles = 0;
        int added = 0;
        bool covered = false;
        bool worthLinking() const { return ! covered && (profiles == 0 || added > 0); }
    };
    LinkPreview previewLink(const juce::File& folder) const;

    // Where the cache keeps a linked profile with this fingerprint (invalid without a cache).
    juce::File cachedCopy(const juce::String& fingerprint) const;
    // Copies a profile from outside the library into the cache, once, so a session
    // that used it still opens after it is moved. Returns the cached copy, or an
    // invalid File for a library file, no cache, or a failed copy. `knownFingerprint`
    // saves hashing the file again when the caller has it.
    juce::File rememberInCache(const juce::File& file, const juce::String& knownFingerprint = {}) const;

    const juce::Array<juce::File>& getLinkedFolders() const noexcept { return linked; }

    // How a profile reads in the menu and on the card: its path in the library
    // ("Factory/viciousaudio/Cali High Gain.nam"), or a linked folder's label and
    // its path there ("TONE3000 Library/AMPS/x.nam"); else its file name.
    juce::String displayPath(const juce::File& file) const;
    // A linked folder's name, with its parent's when the name alone says nothing
    // ("TONE3000 Library", not "Library").
    static juce::String folderLabel(const juce::File& folder);

    // How a profile's name reads in the menu and on the card, from its file name
    // and the folder it sits in: no extension, runs of spaces collapsed, and a
    // leading repeat of the folder's name dropped ("Volume Max 50drive 50 tone" in
    // "Von Werlhof XXX 808", whose file starts "Von Werlhof XXX808"), compared on
    // letters and digits only. The file is never renamed, so the capture keeps its
    // creator's name; this is display only.
    static juce::String displayName(const juce::String& fileName, const juce::String& folderName = {});

    // The PROFILE menu's nesting for profiles listed by path relative to one root
    // (the library, or a linked folder), in list order: a folder node per
    // directory, placed where its first profile falls so the menu keeps the
    // arrows' order, and a profile node (`index` into `relativePaths`) labelled
    // by displayName(). A folder holding nothing but one folder merges with it
    // ("Factory / viciousaudio").
    struct MenuNode
    {
        juce::String label;
        int index = -1;                    // a profile: its index in relativePaths; a folder: -1
        std::vector<MenuNode> children;    // a folder's contents
        bool isFolder() const noexcept { return index < 0; }
    };
    static std::vector<MenuNode> menuTree(const juce::StringArray& relativePaths);

    // settings.xml keeps linked folders as absolute paths, one per line.
    static juce::Array<juce::File> parseFolderList(const juce::String& text);
    static juce::String formatFolderList(const juce::Array<juce::File>& folders);

    // Folders where apps keep downloaded profiles (the TONE3000 desktop app's
    // library), searched first. Only the ones that exist.
    static juce::Array<juce::File> knownAppFolders();

    // ---- Find profiles on this computer ----
    struct FoundFolder
    {
        juce::File folder;
        int profiles = 0;     // .nam files under it, to the linked depth
    };
    struct SearchOptions
    {
        juce::Array<juce::File> roots;          // where to walk
        juce::Array<juce::File> knownFirst;     // app folders checked before the walk
        juce::Array<juce::File> exclude;        // the library, folders already linked
        juce::Array<juce::File> neverCollapseTo; // home, Desktop, Documents, Downloads...
        int maxDepth = 24;
    };
    // Walks `roots` (skipping system and app folders, hidden folders and
    // symlinks) and returns the folders that hold profiles, a pack's subfolders
    // collapsed into the pack. `shouldStop` is polled between folders; `progress`
    // gets (folders scanned, profiles found). Pure apart from reading directories.
    static juce::Array<FoundFolder> findProfileFolders(const SearchOptions& options,
                                                       const std::function<bool()>& shouldStop = nullptr,
                                                       const std::function<void(int, int)>& progress = nullptr);
    static bool isSkippedFolderName(const juce::String& name);

    // The search of the whole computer: each fixed drive on Windows, home and
    // /Volumes on macOS, home, /mnt and /media on Linux; the library, linked
    // folders, cache and app data left out.
    SearchOptions computerSearchOptions() const;

    // <app data>/Monolit Beatz/Sledge Distortion/Profiles
    static juce::File defaultRoot();

    // Where to send someone who has no profiles yet: TONE3000, the free site most
    // NAM captures are shared on. The PROFILE menu and the search window link it.
    static constexpr const char* moreProfilesUrl = "https://www.tone3000.com";
    static void openMoreProfilesPage() { juce::URL(moreProfilesUrl).launchInDefaultBrowser(); }

    const juce::File& getRoot() const noexcept { return root; }

    // Every .nam file under the root, subfolders included, in natural order of
    // their paths relative to the root ("amp 2" before "amp 10"); then each
    // linked folder's, in the order linked, the same way.
    juce::Array<juce::File> list() const;

    bool contains(const juce::File& file) const;

    struct Position
    {
        int index = -1;   // zero-based; -1 when the file is not in the library
        int count = 0;
    };
    Position positionOf(const juce::File& file) const;

    // The profile `delta` steps away from `current`, wrapping at both ends. From a
    // file outside the library (or none), forward starts at the first profile and
    // back at the last. An invalid File when the library is empty. `where`, when
    // given, receives the result's position, from the same read of the folder.
    juce::File step(const juce::File& current, int delta, Position* where = nullptr) const;

    // A random profile for Randomize, never `current` while there is another to
    // pick; uniform over the rest. A one-profile library returns that profile; an
    // empty one an invalid File. `where` as for step().
    juce::File pickRandom(const juce::File& current, juce::Random& random, Position* where = nullptr) const;

    // Copies `source` into the top of the library and returns the copy. A file
    // already in the library comes back as it is. A same-named file with the same
    // content is reused; different content gets " (2)", " (3)" and so on. Returns
    // an invalid File and fills errorOut when the copy fails.
    // The same content already in the library under another name is reused too
    // (`alreadyThere` is set), so a profile is never copied in twice.
    juce::File import(const juce::File& source, juce::String& errorOut, bool* alreadyThere = nullptr) const;

    // Imports several files, as "Load profile..." does. `check` vets each one first
    // and returns why it isn't a usable profile, naming the file (empty when it
    // is); a file it rejects stays out of the library. A good file the library
    // can't take is still listed, from where it is, so it can play, and the
    // problem is reported.
    struct ImportResult
    {
        juce::Array<juce::File> loadable;   // in the order given; the library's copies where they could be made
        juce::StringArray problems;         // one line per file skipped or left outside the library
        juce::StringArray alreadyThere;     // one line per file the library already had under another name
    };
    ImportResult importAll(const juce::Array<juce::File>& sources,
                           const std::function<juce::String(const juce::File&)>& check) const;

    // What a drag-and-drop of `paths` offers as profiles: each .nam file as given,
    // then each folder's .nam files (subfolders included, natural order by relative
    // path, hidden files skipped). Anything else is ignored; duplicates appear once.
    static juce::Array<juce::File> collectProfiles(const juce::StringArray& paths);
    // Whether a dragged path could hold a profile: a .nam file or a folder.
    static bool mayHoldProfiles(const juce::String& path);

    // What the CLIP / NAM switch loads when it goes to NAM with nothing loaded:
    // the profile this instance last cleared, else the last one chosen in an
    // editor (settings' lastProfile), else `fallback` (the default factory
    // profile, so a fresh install plays something), whichever is first an
    // existing file. An invalid File when none is, and the switch opens the
    // profile menu instead.
    static juce::File profileToResume(const juce::String& lastCleared, const juce::String& lastChosen,
                                      const juce::File& fallback = {});

    // Identifies a profile's content independently of where it lives: its size
    // and a 64-bit FNV-1a hash of its bytes, "<size>-<hash>". Empty if unreadable.
    static juce::String fingerprint(const juce::File& file);

    // The factory profiles shipped inside the plugin bundle: Contents/Resources/Profiles,
    // found from the plugin binary (Contents/<arch or MacOS>/<binary>). Doesn't exist
    // outside a bundle (tests, console tools).
    static juce::File bundledFactoryRoot();

    // Name of the library folder the factory profiles are copied into.
    static constexpr const char* factoryFolderName = "Factory";

    // The factory profile NAM plays when no profile was ever chosen, relative to
    // the factory folder (Resources/Profiles in the source tree). The 808-style
    // drive suits the audience. A test fails if it stops shipping. The double
    // space is in the capture's own file name.
    static constexpr const char* defaultFactoryProfile =
        "viciousaudio/Von Werlhof XXX 808/Von Werlhof XXX808  Volume Max 50drive 50 tone.nam";

    // <root>/Factory/<defaultFactoryProfile>. May not exist: never seeded, or the
    // user deleted it.
    juce::File defaultProfile() const;

    // Copies every .nam under `source` into <root>/Factory, keeping subfolders, and
    // records each one in <root>/.factory-seeded. A file recorded there is never
    // copied again, so a profile the user deletes stays deleted, and a later version
    // that ships more profiles adds only the new ones. A file already at the target
    // is left alone. Each copy goes through a ".part" file and a rename, so an
    // interrupted copy never leaves a half profile in the library. Serialised across
    // processes. Returns how many profiles were copied.
    int seedFactory(const juce::File& source) const;

    // A library file with this fingerprint, preferring one named `preferredName`.
    // Lets a session whose profile was moved find the library's copy. Only files
    // of the right size are hashed. An invalid File when there is none.
    juce::File findByFingerprint(const juce::String& fingerprint,
                                 const juce::String& preferredName = {}) const;

    // A profile file as a listing finds it (size and date from the same read).
    struct Entry
    {
        juce::File file;
        juce::int64 size = 0;
        juce::Time modified;
    };

private:
    // What list() shows, plus where each hidden copy's twin is listed, so stepping
    // or picking from a copy (a session that loaded it) works from the one shown.
    struct Listing
    {
        juce::Array<juce::File> files;
        std::map<juce::String, int> twinOf;
        int indexOf(const juce::File& file) const;
    };
    std::vector<Entry> allEntries() const;   // every profile, copies included, in list order
    Listing listing() const;
    juce::File findCopyInLibrary(const juce::File& source) const;
    static void listFolder(const juce::File& folder, const juce::File& skipSubtree, int maxDepth, int maxCount,
                           bool followLinks, std::vector<Entry>& out);

    juce::File root;
    juce::Array<juce::File> linked;
    juce::File cache;
};
