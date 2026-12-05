#pragma once
#include <JuceHeader.h>
#include "Report.h"

namespace diag
{
    // On-disk queue of pending reports. Pending = "*.json"; in-flight = "*.sending".
    // Safe to construct in multiple instances/processes pointing at the same dir.
    class ReportStore
    {
    public:
        static constexpr int maxFiles   = 50;
        static constexpr int maxAgeDays = 30;

        explicit ReportStore (juce::File directory);

        juce::File              enqueue (const Report&);   // writes <uuid>.json then prune(); {} if the write failed
        juce::Array<juce::File> listPending() const;       // *.json only, oldest first
        juce::File              claim (const juce::File& pending);   // .json -> .sending (atomic)
        void                    revert (const juce::File& claimed);  // .sending -> .json
        void                    remove (const juce::File&);
        void                    recoverStaleClaims();       // *.sending -> *.json (startup)
        // Cap age, then count: over the cap, auto reports go first (oldest first), and
        // user reports only once no auto report is left.
        void                    prune();

        // Rewrites a pending report. It claims the file first, so a drainer that holds it
        // (or already sent it) wins and nothing is re-created to send twice. False then.
        bool                    update (const juce::File& pending, const Report&);

    private:
        juce::File dir;
    };
}
