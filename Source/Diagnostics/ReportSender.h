#pragma once
#include <JuceHeader.h>
#include <atomic>
#include "ReportStore.h"
#include "Report.h"
#include "ITransport.h"

namespace diag
{
    // Drains the queue via ITransport. The synchronous drainOnce() is the testable core;
    // requestDrain() runs it on a stoppable background thread under a process-wide lock.
    class ReportSender : private juce::Thread
    {
    public:
        static constexpr int maxSendsPerLaunch = 10;
        // Per-POST network timeout. Kept short so a mid-flight POST can finish and the
        // drain loop can observe threadShouldExit() within the stopThread budget below.
        static constexpr int timeoutMs    = 3000;
        // Teardown stop budget. MUST exceed timeoutMs so an in-flight POST completes and
        // the thread exits cleanly, avoiding JUCE killThread() on a thread in network I/O
        // (which would leak the InterProcessLock fd in the host process).
        static constexpr int stopThreadMs = timeoutMs + 2000;

        ReportSender (ReportStore& storeToUse, ITransport& transportToUse, juce::String endpointUrl);
        ~ReportSender() override;

        // Synchronous core: claim -> POST -> remove (success or refusal) / revert (any
        // other failure). Returns #sent. When allowAutoReports is false (consent revoked),
        // pending 'auto' reports are purged unsent; 'user' reports always send (the Send
        // click was their consent).
        int drainOnce (int maxSends, bool allowAutoReports = true);

        // The server refuses this report for good (400 malformed, 413 too big): sending it
        // again can only be refused again. 429 (rate limit), 5xx and no answer are retried.
        static bool isRefusal (int statusCode) noexcept { return statusCode == 400 || statusCode == 413; }

        // Async: kick a background drain. If one is already running it drains once more
        // when done, so a report queued meanwhile is not left for the next launch. No-op
        // if another process holds the inter-process lock. Message thread only.
        // Pass the current consent state so opted-out 'auto' reports are purged, not sent.
        void requestDrain (bool allowAutoReports = true);

        bool isDraining() const { return isThreadRunning(); }

    private:
        void run() override;

        ReportStore&  store;
        ITransport&   transport;
        juce::String  endpoint;
        std::atomic<bool> drainAllowsAuto { true };   // snapshot for the background run()
        std::atomic<bool> drainAgain { false };       // requested while a drain was running
    };
}
