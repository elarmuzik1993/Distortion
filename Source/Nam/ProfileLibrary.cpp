#include "ProfileLibrary.h"
#include "../Diagnostics/AppPaths.h"
#include <algorithm>
#include <limits>
#include <map>
#include <mutex>
#include <set>
#include <vector>

juce::File ProfileLibrary::defaultRoot()
{
    return diag::profilesDir();
}


namespace
{
    juce::uint64 fnv1a(const juce::uint8* data, size_t size, juce::uint64 hash = 14695981039346656037ull)
    {
        for (size_t i = 0; i < size; ++i)
        {
            hash ^= data[i];
            hash *= 1099511628211ull;
        }
        return hash;
    }

    // A cheap stand-in for the fingerprint: 16 KB from the middle and 16 KB from
    // the end. Different captures differ there (weights, metadata), so only true
    // copies reach the full hash.
    juce::String quickKey(const juce::File& file, juce::int64 size)
    {
        juce::FileInputStream in(file);
        if (! in.openedOk())
            return {};
        constexpr int span = 16384;
        juce::HeapBlock<juce::uint8> buffer(span);
        juce::uint64 hash = 14695981039346656037ull;
        // std::max, not jmax<int64>: on GCC the explicit argument also tries juce_dsp's
        // SIMDRegister overload, and SIMDRegister<long long> does not exist on Linux.
        const juce::int64 none = 0;
        for (const auto start : { std::max(none, size / 2 - span / 2), std::max(none, size - span) })
        {
            in.setPosition(start);
            const int read = in.read(buffer.get(), span);
            if (read > 0)
                hash = fnv1a(buffer.get(), (size_t) read, hash);
        }
        return juce::String::toHexString(static_cast<juce::int64>(hash));
    }

    // Fingerprints already worked out, by path, kept while the file's size and
    // date stay the same, so browsing hashes a file once, not on every step.
    struct PrintCache
    {
        struct Entry
        {
            juce::int64 size = -1;
            juce::Time modified;
            juce::String quick, full;
        };

        template <typename Make>
        juce::String get(const juce::File& file, juce::int64 size, juce::Time modified, bool full, Make make)
        {
            const auto key = file.getFullPathName();
            {
                const std::lock_guard<std::mutex> hold(lock);
                auto& e = entries[key];
                if (e.size != size || e.modified != modified)
                    e = { size, modified, {}, {} };
                const auto& known = full ? e.full : e.quick;
                if (known.isNotEmpty())
                    return known;
            }
            const auto made = make();
            const std::lock_guard<std::mutex> hold(lock);
            auto& e = entries[key];
            if (e.size == size && e.modified == modified)
                (full ? e.full : e.quick) = made;
            return made;
        }

        std::mutex lock;
        std::map<juce::String, Entry> entries;
    };

    PrintCache& printCache()
    {
        static PrintCache cache;
        return cache;
    }

    juce::String cachedQuick(const ProfileLibrary::Entry& e)
    {
        return printCache().get(e.file, e.size, e.modified, false, [&] { return quickKey(e.file, e.size); });
    }

    juce::String cachedFull(const ProfileLibrary::Entry& e)
    {
        return printCache().get(e.file, e.size, e.modified, true, [&] { return ProfileLibrary::fingerprint(e.file); });
    }

    bool sameContent(const ProfileLibrary::Entry& a, const ProfileLibrary::Entry& b)
    {
        if (a.size != b.size)
            return false;
        const auto qa = cachedQuick(a);
        if (qa.isEmpty() || qa != cachedQuick(b))
            return false;
        const auto fa = cachedFull(a);
        return fa.isNotEmpty() && fa == cachedFull(b);
    }
}

int ProfileLibrary::Listing::indexOf(const juce::File& file) const
{
    const int index = files.indexOf(file);
    if (index >= 0)
        return index;
    const auto twin = twinOf.find(file.getFullPathName());
    return twin != twinOf.end() ? twin->second : -1;
}

std::vector<ProfileLibrary::Entry> ProfileLibrary::allEntries() const
{
    std::vector<Entry> entries;
    listFolder(root, {}, std::numeric_limits<int>::max(), std::numeric_limits<int>::max(), true, entries);
    for (const auto& folder : effectiveLinkedFolders())
        listFolder(folder, root.isAChildOf(folder) ? root : juce::File(), kLinkedMaxDepth, kLinkedMaxProfiles, false, entries);
    return entries;
}

ProfileLibrary::Listing ProfileLibrary::listing() const
{
    const auto entries = allEntries();

    // The same profile twice (a copy under another name, or in the library and a
    // linked folder) is listed once: the first, so the library's copy wins. Files
    // are bucketed by size, then by a cheap key, then by fingerprint, so each file
    // is hashed at most once and only files that might be copies are read at all.
    std::vector<int> keptAs(entries.size(), -1);   // for a dropped copy, the entry kept instead
    const auto keepFirstOfEach = [&](const std::vector<size_t>& group, auto keyOf, auto next)
    {
        if (group.size() < 2)
            return;
        std::map<juce::String, std::vector<size_t>> byKey;
        for (const auto i : group)
            if (const auto key = keyOf(entries[i]); key.isNotEmpty())
                byKey[key].push_back(i);
        for (const auto& [key, same] : byKey)
            next(same);
    };

    std::map<juce::int64, std::vector<size_t>> bySize;
    for (size_t i = 0; i < entries.size(); ++i)
        bySize[entries[i].size].push_back(i);
    for (const auto& [size, group] : bySize)
        keepFirstOfEach(group, cachedQuick, [&](const std::vector<size_t>& sameQuick)
        {
            keepFirstOfEach(sameQuick, cachedFull, [&](const std::vector<size_t>& copies)
            {
                for (size_t k = 1; k < copies.size(); ++k)
                    keptAs[copies[k]] = (int) copies[0];
            });
        });

    Listing result;
    std::vector<int> listedAt(entries.size(), -1);
    for (size_t i = 0; i < entries.size(); ++i)
        if (keptAs[i] < 0)
        {
            listedAt[i] = result.files.size();
            result.files.add(entries[i].file);
        }
    for (size_t i = 0; i < entries.size(); ++i)
        if (keptAs[i] >= 0)
            result.twinOf[entries[i].file.getFullPathName()] = listedAt[(size_t) keptAs[i]];
    return result;
}

juce::Array<juce::File> ProfileLibrary::list() const
{
    return listing().files;
}

void ProfileLibrary::listFolder(const juce::File& folder, const juce::File& skipSubtree, int maxDepth, int maxCount,
                                bool followLinks, std::vector<Entry>& out)
{
    if (folder == juce::File() || ! folder.isDirectory())
        return;

    std::vector<Entry> found;
    std::set<juce::String> seenDirs;   // a linked folder that loops back is read once
    std::vector<std::pair<juce::File, int>> pending { { folder, 0 } };
    while (! pending.empty() && (int) found.size() < maxCount)
    {
        const auto [dir, depth] = pending.back();
        pending.pop_back();
        if (! seenDirs.insert(dir.getLinkedTarget().getFullPathName()).second)
            continue;
        for (const auto& entry : juce::RangedDirectoryIterator(dir, false, "*",
                                                               juce::File::findFilesAndDirectories | juce::File::ignoreHiddenFiles))
        {
            const auto file = entry.getFile();
            if (file.getFileName().startsWithChar('.'))
                continue;
            if (entry.isDirectory())
            {
                if (depth < maxDepth && file != skipSubtree && (followLinks || ! file.isSymbolicLink()))
                    pending.push_back({ file, depth + 1 });
            }
            else if (file.hasFileExtension("nam"))
            {
                found.push_back({ file, entry.getFileSize(), entry.getModificationTime() });
                if ((int) found.size() >= maxCount)
                    break;
            }
        }
    }

    // Natural order of paths relative to the folder, each worked out once.
    std::vector<std::pair<juce::String, size_t>> keyed;
    keyed.reserve(found.size());
    for (size_t i = 0; i < found.size(); ++i)
        keyed.emplace_back(found[i].file.getRelativePathFrom(folder), i);
    std::sort(keyed.begin(), keyed.end(), [](const auto& a, const auto& b) { return a.first.compareNatural(b.first) < 0; });
    for (const auto& k : keyed)
        out.push_back(found[k.second]);
}

juce::Array<juce::File> ProfileLibrary::effectiveLinkedFolders() const
{
    juce::Array<juce::File> folders;
    for (const auto& folder : linked)
    {
        if (folder == juce::File() || (root != juce::File() && (folder == root || folder.isAChildOf(root))))
            continue;
        const bool insideAnother = std::any_of(linked.begin(), linked.end(), [&](const juce::File& other)
                                               { return other != folder && folder.isAChildOf(other); });
        if (! insideAnother)
            folders.addIfNotAlreadyThere(folder);
    }
    return folders;
}

int ProfileLibrary::sourceOf(const juce::File& file) const
{
    if (contains(file))
        return -1;
    const auto folders = effectiveLinkedFolders();
    for (int i = 0; i < folders.size(); ++i)
        if (file.isAChildOf(folders[i]))
            return i;
    return -2;
}

std::vector<int> ProfileLibrary::copiesHiddenPerLinkedFolder() const
{
    const auto folders = effectiveLinkedFolders();
    std::vector<int> counts((size_t) folders.size(), 0);
    for (const auto& hidden : listing().twinOf)
    {
        const juce::File file(hidden.first);
        if (contains(file))
            continue;
        for (int i = 0; i < folders.size(); ++i)
            if (file.isAChildOf(folders[i]))
            {
                ++counts[(size_t) i];
                break;
            }
    }
    return counts;
}

ProfileLibrary::LinkPreview ProfileLibrary::previewLink(const juce::File& folder) const
{
    LinkPreview preview;
    auto withFolder = linked;
    withFolder.add(folder);
    const ProfileLibrary candidate(root, withFolder, cache);
    const auto folders = candidate.effectiveLinkedFolders();
    const int index = folders.indexOf(folder);
    preview.covered = index < 0 || effectiveLinkedFolders().contains(folder);
    if (preview.covered)
        return preview;

    const auto before = list().size();
    const auto files = candidate.list();
    for (const auto& file : files)
        preview.profiles += candidate.sourceOf(file) == index ? 1 : 0;
    const auto hidden = candidate.copiesHiddenPerLinkedFolder();
    preview.profiles += (size_t) index < hidden.size() ? hidden[(size_t) index] : 0;
    preview.added = juce::jmax(0, files.size() - before);
    return preview;
}

bool ProfileLibrary::contains(const juce::File& file) const
{
    return root != juce::File() && file.isAChildOf(root);
}

juce::File ProfileLibrary::step(const juce::File& current, int delta, Position* where) const
{
    const auto list = listing();
    const auto& files = list.files;
    const int count = files.size();
    int next = -1;
    if (count > 0)
    {
        const int index = list.indexOf(current);   // a hidden copy steps from the one listed
        if (index < 0)
            next = delta >= 0 ? 0 : count - 1;
        else
            next = ((index + delta) % count + count) % count;
    }
    if (where != nullptr)
        *where = { next, count };
    return next >= 0 ? files[next] : juce::File();
}

juce::File ProfileLibrary::pickRandom(const juce::File& current, juce::Random& random, Position* where) const
{
    const auto list = listing();
    const auto& files = list.files;
    const int count = files.size();
    int next = -1;
    if (count == 1)
        next = 0;
    else if (count > 1)
    {
        const int index = list.indexOf(current);
        if (index < 0)
            next = random.nextInt(count);
        else
        {
            // Draw from the other count - 1 and skip over the current one.
            next = random.nextInt(count - 1);
            if (next >= index)
                ++next;
        }
    }
    if (where != nullptr)
        *where = { next, count };
    return next >= 0 ? files[next] : juce::File();
}

ProfileLibrary::Position ProfileLibrary::positionOf(const juce::File& file) const
{
    const auto list = listing();
    return { list.indexOf(file), list.files.size() };
}

juce::File ProfileLibrary::findCopyInLibrary(const juce::File& source) const
{
    const Entry incoming { source, source.getSize(), source.getLastModificationTime() };
    std::vector<Entry> own;
    listFolder(root, {}, std::numeric_limits<int>::max(), std::numeric_limits<int>::max(), true, own);
    for (const auto& e : own)
        if (sameContent(e, incoming))
            return e.file;
    return {};
}

juce::File ProfileLibrary::import(const juce::File& source, juce::String& errorOut, bool* alreadyThere) const
{
    if (alreadyThere != nullptr)
        *alreadyThere = false;
    if (! source.existsAsFile())
    {
        errorOut = "Can't find " + source.getFileName();
        return {};
    }
    if (contains(source))
        return source;

    // The same profile under any name: use the library's copy, never a second one.
    if (const auto copy = findCopyInLibrary(source); copy.existsAsFile())
    {
        if (alreadyThere != nullptr)
            *alreadyThere = copy.getFileName() != source.getFileName();
        return copy;
    }

    if (! root.isDirectory())
    {
        const auto created = root.createDirectory();
        if (created.failed())
        {
            errorOut = "Can't create the profile library: " + created.getErrorMessage();
            return {};
        }
    }

    const auto stem = source.getFileNameWithoutExtension();
    const auto extension = source.getFileExtension();
    for (int n = 1; n < 1000; ++n)
    {
        const auto target = root.getChildFile(n == 1 ? source.getFileName()
                                                     : stem + " (" + juce::String(n) + ")" + extension);
        if (target.existsAsFile())
        {
            if (target.hasIdenticalContentTo(source))
                return target;
            continue;
        }
        if (! source.copyFileTo(target))
        {
            errorOut = "Can't copy " + source.getFileName() + " into the profile library";
            return {};
        }
        return target;
    }

    errorOut = "Too many profiles named " + source.getFileName();
    return {};
}

ProfileLibrary::ImportResult ProfileLibrary::importAll(const juce::Array<juce::File>& sources,
                                                      const std::function<juce::String(const juce::File&)>& check) const
{
    ImportResult result;
    for (const auto& source : sources)
    {
        if (const auto problem = check != nullptr ? check(source) : juce::String(); problem.isNotEmpty())
        {
            result.problems.add(problem);
            continue;
        }
        juce::String error;
        bool alreadyThere = false;
        const auto copy = import(source, error, &alreadyThere);
        if (copy.existsAsFile())
        {
            result.loadable.add(copy);
            if (alreadyThere)
                result.alreadyThere.add(source.getFileName() + " is already in your library as "
                                        + displayPath(copy).upToLastOccurrenceOf(".", false, false));
            continue;
        }
        if (! source.existsAsFile())
        {
            result.problems.add(error);
            continue;
        }
        // It plays from where it is, but a session then depends on that file staying put.
        result.loadable.add(source);
        result.problems.add(error + "; it plays from its own folder");
    }
    return result;
}

juce::Array<juce::File> ProfileLibrary::collectProfiles(const juce::StringArray& paths)
{
    juce::Array<juce::File> found;
    for (const auto& path : paths)
    {
        const juce::File item(path);
        if (item.existsAsFile() && item.hasFileExtension("nam"))
            found.addIfNotAlreadyThere(item);
        else if (item.isDirectory())
            for (const auto& file : ProfileLibrary(item).list())
                found.addIfNotAlreadyThere(file);
    }
    return found;
}

bool ProfileLibrary::mayHoldProfiles(const juce::String& path)
{
    const juce::File item(path);
    return item.isDirectory() || item.hasFileExtension("nam");
}

juce::File ProfileLibrary::profileToResume(const juce::String& lastCleared, const juce::String& lastChosen,
                                           const juce::File& fallback)
{
    for (const auto& path : { lastCleared, lastChosen })
        if (juce::File::isAbsolutePath(path) && juce::File(path).existsAsFile())
            return juce::File(path);
    return fallback.existsAsFile() ? fallback : juce::File();
}

juce::File ProfileLibrary::defaultProfile() const
{
    return root == juce::File() ? juce::File()
                                : root.getChildFile(factoryFolderName).getChildFile(defaultFactoryProfile);
}

juce::String ProfileLibrary::fingerprint(const juce::File& file)
{
    juce::FileInputStream in(file);
    if (! in.openedOk())
        return {};

    juce::uint64 hash = 14695981039346656037ull;   // FNV-1a 64 offset basis
    juce::HeapBlock<juce::uint8> chunk(65536);
    for (;;)
    {
        const int read = in.read(chunk.get(), 65536);
        if (read <= 0)
            break;
        for (int i = 0; i < read; ++i)
        {
            hash ^= chunk[i];
            hash *= 1099511628211ull;               // FNV-1a 64 prime
        }
    }
    return juce::String(file.getSize()) + "-" + juce::String::toHexString(static_cast<juce::int64>(hash));
}

juce::File ProfileLibrary::bundledFactoryRoot()
{
    // In a plugin this is the plugin binary itself, not the host.
    const auto binary = juce::File::getSpecialLocation(juce::File::currentExecutableFile);
    return binary.getParentDirectory().getParentDirectory().getChildFile("Resources").getChildFile("Profiles");
}

int ProfileLibrary::seedFactory(const juce::File& source) const
{
    if (! source.isDirectory() || root == juce::File())
        return 0;

    const auto sources = ProfileLibrary(source).list();
    if (sources.isEmpty())
        return 0;

    // Two hosts opening Sledge at once must not copy over each other.
    juce::InterProcessLock lock("SledgeDistortionFactoryProfiles");
    const juce::InterProcessLock::ScopedLockType hold(lock);

    const auto marker = root.getChildFile(".factory-seeded");
    juce::StringArray seeded;
    seeded.addLines(marker.loadFileAsString());
    seeded.removeEmptyStrings();
    const int recordedBefore = seeded.size();

    const auto destination = root.getChildFile(factoryFolderName);
    int copied = 0;
    for (const auto& file : sources)
    {
        const auto relative = file.getRelativePathFrom(source).replaceCharacter('\\', '/');
        if (seeded.contains(relative))
            continue;

        const auto target = destination.getChildFile(relative);
        if (! target.existsAsFile())
        {
            const auto part = target.withFileExtension(".part");
            if (! target.getParentDirectory().createDirectory().wasOk()
                || ! file.copyFileTo(part) || ! part.moveFileTo(target))
            {
                part.deleteFile();
                continue;   // not recorded: tried again next time
            }
            ++copied;
        }
        seeded.add(relative);
    }

    if (seeded.size() != recordedBefore)
        marker.replaceWithText(seeded.joinIntoString("\n") + "\n");
    return copied;
}

juce::File ProfileLibrary::findByFingerprint(const juce::String& print, const juce::String& preferredName) const
{
    const auto size = print.upToFirstOccurrenceOf("-", false, false).getLargeIntValue();
    if (print.isEmpty() || size <= 0)
        return {};

    // Every file, copies the browser hides included, so the session's own name
    // can still win among identical files.
    auto candidates = allEntries();
    candidates.erase(std::remove_if(candidates.begin(), candidates.end(),
                                    [size](const Entry& e) { return e.size != size; }),
                     candidates.end());

    // The same name first: almost always the one, and it saves hashing the rest.
    std::stable_partition(candidates.begin(), candidates.end(),
                          [&](const Entry& e) { return e.file.getFileName() == preferredName; });

    for (const auto& candidate : candidates)
        if (cachedFull(candidate) == print)
            return candidate.file;

    // A linked profile a session used, kept after its file went away.
    if (const auto cached = cachedCopy(print); cached.existsAsFile() && fingerprint(cached) == print)
        return cached;
    return {};
}

juce::File ProfileLibrary::cachedCopy(const juce::String& print) const
{
    return cache != juce::File() && print.isNotEmpty() ? cache.getChildFile(print + ".nam") : juce::File();
}

juce::String ProfileLibrary::folderLabel(const juce::File& folder)
{
    static const juce::StringArray generic { "Library", "Profiles", "Models", "Captures", "Stock", "NAM", "Tones" };
    const auto name = folder.getFileName();
    const auto parent = folder.getParentDirectory();
    if (generic.contains(name, true) && parent != folder && parent.getFileName().isNotEmpty())
        return parent.getFileName() + " " + name;
    return name.isNotEmpty() ? name : folder.getFullPathName();
}

juce::String ProfileLibrary::displayPath(const juce::File& file) const
{
    if (contains(file))
        return file.getRelativePathFrom(root).replaceCharacter('\\', '/');
    for (const auto& folder : effectiveLinkedFolders())
        if (file.isAChildOf(folder))
            return folderLabel(folder) + "/" + file.getRelativePathFrom(folder).replaceCharacter('\\', '/');
    return file.getFileName();
}

juce::String ProfileLibrary::displayName(const juce::String& fileName, const juce::String& folderName)
{
    auto name = fileName.endsWithIgnoreCase(".nam") ? fileName.dropLastCharacters(4) : fileName;
    juce::StringArray words;
    words.addTokens(name, " \t", "");
    words.removeEmptyStrings();
    name = words.joinIntoString(" ");

    // Drop the folder's name when the file repeats it, matching letters and digits
    // only ("Von Werlhof XXX 808" matches "Von Werlhof XXX808 ..."), and only up
    // to a word boundary, so "Cali" never clips "California".
    juce::String key;
    for (auto c : folderName.toLowerCase())
        if (juce::CharacterFunctions::isLetterOrDigit(c))
            key << juce::String::charToString(c);
    if (key.length() < 3)
        return name;
    const auto lower = name.toLowerCase();
    int matched = 0, at = 0;
    for (; at < lower.length() && matched < key.length(); ++at)
    {
        const auto c = lower[at];
        if (! juce::CharacterFunctions::isLetterOrDigit(c))
            continue;
        if (c != key[matched])
            return name;
        ++matched;
    }
    if (matched < key.length() || (at < name.length() && juce::CharacterFunctions::isLetterOrDigit(name[at])))
        return name;
    const auto rest = name.substring(at).trimCharactersAtStart(" -_.:|");
    for (auto c : rest)
        if (juce::CharacterFunctions::isLetterOrDigit(c))
            return rest;
    return name;
}

std::vector<ProfileLibrary::MenuNode> ProfileLibrary::menuTree(const juce::StringArray& relativePaths)
{
    std::vector<MenuNode> top;
    for (int i = 0; i < relativePaths.size(); ++i)
    {
        juce::StringArray parts;
        parts.addTokens(relativePaths[i].replaceCharacter('\\', '/'), "/", "");
        parts.removeEmptyStrings();
        if (parts.isEmpty())
            continue;

        auto* level = &top;
        for (int d = 0; d < parts.size() - 1; ++d)
        {
            auto folder = std::find_if(level->begin(), level->end(),
                                       [&](const MenuNode& n) { return n.isFolder() && n.label == parts[d]; });
            if (folder == level->end())
            {
                level->push_back({ parts[d], -1, {} });
                folder = level->end() - 1;
            }
            level = &folder->children;
        }
        level->push_back({ displayName(parts[parts.size() - 1], parts.size() > 1 ? parts[parts.size() - 2] : juce::String()),
                           i, {} });
    }

    // A folder that holds only one folder reads as one step: "Factory / viciousaudio".
    std::function<void(std::vector<MenuNode>&)> merge = [&](std::vector<MenuNode>& nodes)
    {
        for (auto& node : nodes)
        {
            if (! node.isFolder())
                continue;
            while (node.children.size() == 1 && node.children.front().isFolder())
            {
                auto only = std::move(node.children.front());
                node.label << " / " << only.label;
                node.children = std::move(only.children);
            }
            merge(node.children);
        }
    };
    merge(top);
    return top;
}

juce::Array<juce::File> ProfileLibrary::parseFolderList(const juce::String& text)
{
    juce::Array<juce::File> folders;
    for (const auto& line : juce::StringArray::fromLines(text))
        if (juce::File::isAbsolutePath(line.trim()))
            folders.addIfNotAlreadyThere(juce::File(line.trim()));
    return folders;
}

juce::String ProfileLibrary::formatFolderList(const juce::Array<juce::File>& folders)
{
    juce::StringArray lines;
    for (const auto& f : folders)
        lines.addIfNotAlreadyThere(f.getFullPathName());
    return lines.joinIntoString("\n");
}

juce::Array<juce::File> ProfileLibrary::knownAppFolders()
{
    // The TONE3000 desktop app keeps its downloads in <app data>/TONE3000/Library
    // (seen on Windows; the macOS and Linux paths follow the same rule).
    const auto appData = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory);
   #if JUCE_MAC
    const auto t3k = appData.getChildFile("Application Support/TONE3000/Library");
   #else
    const auto t3k = appData.getChildFile("TONE3000/Library");
   #endif
    juce::Array<juce::File> found;
    if (t3k.isDirectory())
        found.add(t3k);
    return found;
}

ProfileLibrary::SearchOptions ProfileLibrary::computerSearchOptions() const
{
    SearchOptions options;
    const auto home = juce::File::getSpecialLocation(juce::File::userHomeDirectory);
   #if JUCE_WINDOWS
    juce::Array<juce::File> drives;
    juce::File::findFileSystemRoots(drives);
    for (const auto& drive : drives)
        if (drive.isOnHardDisk() && drive.isDirectory())   // no CD, network or removable drives
            options.roots.add(drive);
   #elif JUCE_MAC
    options.roots.add(home);
    for (const auto& volume : juce::File("/Volumes").findChildFiles(juce::File::findDirectories, false))
        if (! volume.isSymbolicLink())   // the start-up disk appears here as a link to /
            options.roots.add(volume);
    options.exclude.add(home.getChildFile("Library"));   // app data; known folders are searched first
   #else
    options.roots.add(home);
    options.roots.add(juce::File("/mnt"));
    options.roots.add(juce::File("/media"));
    options.exclude.add(home.getChildFile(".config"));
   #endif
    options.knownFirst = knownAppFolders();
    options.exclude.add(root);
    options.exclude.addArray(linked);
    if (cache != juce::File())
        options.exclude.add(cache);
    options.neverCollapseTo.add(home);
    for (const auto* name : { "Desktop", "Documents", "Downloads", "Music", "Music/Audio Music Apps" })
        options.neverCollapseTo.add(home.getChildFile(name));
    options.neverCollapseTo.add(home.getParentDirectory());   // Users / home
    return options;
}

juce::File ProfileLibrary::rememberInCache(const juce::File& file, const juce::String& knownFingerprint) const
{
    if (cache == juce::File() || contains(file) || ! file.existsAsFile())
        return {};
    const auto target = cachedCopy(knownFingerprint.isNotEmpty() ? knownFingerprint : fingerprint(file));
    if (target == juce::File() || target.existsAsFile())
        return target;
    const auto part = target.withFileExtension(".part");
    if (! cache.createDirectory().wasOk() || ! file.copyFileTo(part) || ! part.moveFileTo(target))
    {
        part.deleteFile();
        return {};
    }
    return target;
}

bool ProfileLibrary::isSkippedFolderName(const juce::String& name)
{
    static const juce::StringArray skipped { "Windows", "Program Files", "Program Files (x86)", "ProgramData",
                                             "$Recycle.Bin", "System Volume Information", "Recovery", "PerfLogs",
                                             "AppData", "node_modules", "_deps", "System", "proc", "sys", "dev" };
    // Plugin and app bundles: their profiles belong to that plugin (Sledge's own
    // factory set included), not to the user.
    static const juce::StringArray bundles { ".vst3", ".component", ".app", ".bundle", ".vst", ".aaxplugin" };
    for (const auto& suffix : bundles)
        if (name.endsWithIgnoreCase(suffix))
            return true;
    return name.startsWithChar('.') || skipped.contains(name, true);
}

juce::Array<ProfileLibrary::FoundFolder> ProfileLibrary::findProfileFolders(const SearchOptions& options,
                                                                            const std::function<bool()>& shouldStop,
                                                                            const std::function<void(int, int)>& progress)
{
    std::map<juce::String, int> direct;     // folder path -> .nam files directly in it
    std::set<juce::String> visited;
    int scanned = 0, profiles = 0;

    const auto excluded = [&](const juce::File& dir)
    {
        return std::any_of(options.exclude.begin(), options.exclude.end(),
                           [&](const juce::File& e) { return dir == e; });
    };

    bool stopped = false;
    auto walk = [&](const juce::File& start)
    {
        std::vector<std::pair<juce::File, int>> pending { { start, 0 } };
        while (! pending.empty() && ! stopped)
        {
            const auto [dir, depth] = pending.back();
            pending.pop_back();
            if (! visited.insert(dir.getFullPathName()).second || excluded(dir))
                continue;
            if (shouldStop != nullptr && shouldStop())
            {
                stopped = true;
                break;
            }
            if (progress != nullptr && ++scanned % 64 == 0)
                progress(scanned, profiles);

            for (const auto& entry : juce::RangedDirectoryIterator(dir, false, "*",
                                                                   juce::File::findFilesAndDirectories | juce::File::ignoreHiddenFiles))
            {
                const auto file = entry.getFile();
                if (entry.isDirectory())
                {
                    if (depth < options.maxDepth && ! isSkippedFolderName(file.getFileName()) && ! file.isSymbolicLink())
                        pending.push_back({ file, depth + 1 });
                }
                else if (file.hasFileExtension("nam"))
                {
                    ++direct[dir.getFullPathName()];
                    ++profiles;
                }
            }
        }
    };

    for (const auto& known : options.knownFirst)
        if (known.isDirectory())
            walk(known);
    for (const auto& start : options.roots)
        if (start.isDirectory())
            walk(start);
    if (progress != nullptr)
        progress(scanned, profiles);

    // Collapse a pack: siblings that hold profiles become their parent, twice at most.
    juce::Array<juce::File> folders;
    for (const auto& [path, count] : direct)
        folders.add(juce::File(path));

    const auto mayCollapseTo = [&](const juce::File& parent)
    {
        const auto isListed = [&](const juce::Array<juce::File>& list)
        { return std::any_of(list.begin(), list.end(), [&](const juce::File& f) { return f == parent; }); };
        return parent != parent.getParentDirectory()   // not a drive root
            && ! isListed(options.neverCollapseTo) && ! isListed(options.roots) && ! excluded(parent)
            && std::none_of(options.roots.begin(), options.roots.end(),
                            [&](const juce::File& r) { return r.isAChildOf(parent); });
    };
    for (int round = 0; round < 2; ++round)
    {
        std::map<juce::String, int> siblings;
        for (const auto& f : folders)
            ++siblings[f.getParentDirectory().getFullPathName()];
        juce::Array<juce::File> next;
        for (const auto& f : folders)
        {
            const auto parent = f.getParentDirectory();
            next.addIfNotAlreadyThere(siblings[parent.getFullPathName()] >= 2 && mayCollapseTo(parent) ? parent : f);
        }
        folders = next;
    }

    // A folder inside another found one is covered by it.
    juce::Array<FoundFolder> found;
    for (const auto& f : folders)
    {
        if (std::any_of(folders.begin(), folders.end(), [&](const juce::File& o) { return f.isAChildOf(o); }))
            continue;
        int count = 0;
        for (const auto& [path, n] : direct)
            if (const juce::File d(path); d == f || d.isAChildOf(f))
                count += n;
        found.add({ f, count });
    }

    // Known app folders first, then the most profiles first.
    const auto rank = [&](const FoundFolder& x)
    {
        for (int i = 0; i < options.knownFirst.size(); ++i)
            if (x.folder == options.knownFirst[i] || x.folder.isAChildOf(options.knownFirst[i]))
                return i;
        return options.knownFirst.size();
    };
    std::stable_sort(found.begin(), found.end(), [&](const FoundFolder& a, const FoundFolder& b)
    {
        const int ra = rank(a), rb = rank(b);
        return ra != rb ? ra < rb : a.profiles > b.profiles;
    });
    return found;
}
