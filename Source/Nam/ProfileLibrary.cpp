#include "ProfileLibrary.h"
#include "../Diagnostics/AppPaths.h"

juce::File ProfileLibrary::defaultRoot()
{
    return diag::profilesDir();
}

juce::Array<juce::File> ProfileLibrary::list() const
{
    if (! root.isDirectory())
        return {};

    auto files = root.findChildFiles(juce::File::findFiles | juce::File::ignoreHiddenFiles, true,
                                     "*.nam", juce::File::FollowSymlinks::noCycles);

    struct ByRelativePath
    {
        const juce::File& base;
        int compareElements(const juce::File& a, const juce::File& b) const
        {
            return a.getRelativePathFrom(base).compareNatural(b.getRelativePathFrom(base));
        }
    };
    ByRelativePath order { root };
    files.sort(order);
    return files;
}

bool ProfileLibrary::contains(const juce::File& file) const
{
    return root != juce::File() && file.isAChildOf(root);
}

juce::File ProfileLibrary::step(const juce::File& current, int delta, Position* where) const
{
    const auto files = list();
    const int count = files.size();
    int next = -1;
    if (count > 0)
    {
        const int index = files.indexOf(current);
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
    const auto files = list();
    const int count = files.size();
    int next = -1;
    if (count == 1)
        next = 0;
    else if (count > 1)
    {
        const int index = files.indexOf(current);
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
    const auto files = list();
    return { files.indexOf(file), files.size() };
}

juce::File ProfileLibrary::import(const juce::File& source, juce::String& errorOut) const
{
    if (! source.existsAsFile())
    {
        errorOut = "Can't find " + source.getFileName();
        return {};
    }
    if (contains(source))
        return source;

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
        const auto copy = import(source, error);
        if (copy.existsAsFile())
        {
            result.loadable.add(copy);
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

juce::File ProfileLibrary::profileToResume(const juce::String& lastCleared, const juce::String& lastChosen)
{
    for (const auto& path : { lastCleared, lastChosen })
        if (juce::File::isAbsolutePath(path) && juce::File(path).existsAsFile())
            return juce::File(path);
    return {};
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

    auto candidates = list();
    candidates.removeIf([size](const juce::File& f) { return f.getSize() != size; });

    // The same name first: almost always the one, and it saves hashing the rest.
    std::stable_partition(candidates.begin(), candidates.end(),
                          [&](const juce::File& f) { return f.getFileName() == preferredName; });

    for (const auto& candidate : candidates)
        if (fingerprint(candidate) == print)
            return candidate;
    return {};
}
