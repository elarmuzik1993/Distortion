#pragma once

#include <JuceHeader.h>
#include <map>
#include <vector>

// Back / forward through Randomize and Mutate results.
//
// Each entry is a snapshot of every parameter a roll can touch (normalised values)
// plus the NAM profile playing then (empty on CLIP). The cursor is the entry the
// sound came from. Before moving, the cursor's entry is overwritten with the live
// sound, so tweaks made on a roll are kept: back, then forward, returns to the roll
// as tweaked, not as rolled. A roll after going back drops the entries ahead; a roll
// that changed nothing (everything locked) is not a step at all.
//
// Owned by the processor, so it outlives the editor window (hosts close and reopen
// it all the time). Message thread only; nothing here touches audio.
class RandomizeHistory
{
public:
    struct Snapshot
    {
        std::map<juce::String, float> values;   // parameter ID -> normalised value
        juce::String profilePath;               // the profile on NAM, empty on CLIP

        bool operator==(const Snapshot& other) const
        {
            return values == other.values && profilePath == other.profilePath;
        }
        bool operator!=(const Snapshot& other) const { return ! (*this == other); }
    };

    static constexpr int kMaxEntries = 50;

    // A roll took the sound from `before` to `after`.
    void record(const Snapshot& before, const Snapshot& after)
    {
        if (before == after)
            return;
        if (entries.empty())
        {
            entries.push_back(before);
            cursor = 0;
        }
        else
        {
            entries[(size_t) cursor] = before;
            entries.erase(entries.begin() + cursor + 1, entries.end());
        }
        entries.push_back(after);
        cursor = (int) entries.size() - 1;

        while ((int) entries.size() > kMaxEntries)
        {
            entries.erase(entries.begin());
            --cursor;
        }
    }

    bool canGoBack() const noexcept { return cursor > 0; }
    bool canGoForward() const noexcept { return cursor >= 0 && cursor < (int) entries.size() - 1; }

    // The entry to restore, or nullptr when there is none. `current` is the live
    // sound, which replaces the entry being left.
    const Snapshot* goBack(const Snapshot& current) { return move(-1, current); }
    const Snapshot* goForward(const Snapshot& current) { return move(+1, current); }

    int size() const noexcept { return (int) entries.size(); }
    int position() const noexcept { return cursor; }
    void clear() { entries.clear(); cursor = -1; }

private:
    const Snapshot* move(int delta, const Snapshot& current)
    {
        const int target = cursor + delta;
        if (cursor < 0 || target < 0 || target >= (int) entries.size())
            return nullptr;
        entries[(size_t) cursor] = current;
        cursor = target;
        return &entries[(size_t) cursor];
    }

    std::vector<Snapshot> entries;
    int cursor = -1;
};
