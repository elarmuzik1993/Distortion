#pragma once

#if JUCE_DEBUG

#include <limits>
#include <JuceHeader.h>
#include "../PluginProcessor.h"
#include "../PluginEditor.h"
#include "../FastMath.h"
#include "TestUtilities.h"
#include "../Diagnostics/AppPaths.h"
#include "../Diagnostics/Report.h"
#include "../Diagnostics/ReportStore.h"
#include "../RTAllocationGuard.h"
#include "../Diagnostics/DiagnosticsSink.h"
#include "../Diagnostics/ReportComposer.h"
#include "../Diagnostics/ReportSender.h"
#include "../Diagnostics/PingSender.h"
#include "../Nam/ResamplingIsland.h"
#include "../LegacyInputFilter.h"

//==============================================================================
// Test Categories
//==============================================================================

namespace TestCategories
{
    const juce::String DSP = "DSP";
    const juce::String Parameters = "Parameters";
    const juce::String ProcessBlock = "ProcessBlock";
    const juce::String ThreadSafety = "ThreadSafety";
    const juce::String StateIO = "StateIO";
    const juce::String GoldenAudio = "GoldenAudio";
}

//==============================================================================
// DSP Tests
//==============================================================================

/** Tests for applyStudioDistortion() - all 7 clip types */
class DistortionDSPTests : public juce::UnitTest
{
public:
    DistortionDSPTests() : UnitTest("Distortion DSP Algorithms", TestCategories::DSP) {}
    void runTest() override;

private:
    void testClipType(PluginProcessor& processor, int clipType, const juce::String& label);
    void testEdgeCases(PluginProcessor& processor);
    void testOutputRange(PluginProcessor& processor);
};

/** Tests for applyLA2ACompression() */
class CompressionDSPTests : public juce::UnitTest
{
public:
    CompressionDSPTests() : UnitTest("LA2A Compression", TestCategories::DSP) {}
    void runTest() override;

private:
    void testThresholdMapping();
    void testRatioModes();
    void testMakeupGain();
    void testEnvelopeFollower();
    void testGainReductionMeter();
};

/** Tests for pre-distortion transient tamer compression */
class PreCompressionTests : public juce::UnitTest
{
public:
    PreCompressionTests() : UnitTest("Pre-Distortion Compression", TestCategories::DSP) {}
    void runTest() override;

private:
    void testTransientReduction();
    void testBypassWhenDistortionOff();
    void testEnvelopeAttackRelease();
    void testStereoIndependence();
    void testNoInvalidSamples();
    void testGainReductionRange();
};

/** Tests for Clean Boost (pre-emphasis toggle in front of the distortion) */
class CleanBoostTests : public juce::UnitTest
{
public:
    CleanBoostTests() : UnitTest("Clean Boost", TestCategories::DSP) {}
    void runTest() override;

private:
    void testNoInvalidSamplesAcrossSampleRates();
    void testBoostRaisesLevel();
    void testBypassWhenDistortionOff();
    void testStateRoundTrip();
    void testNoAllocationWhenToggling();
    void testRuntimeOversamplingChange();
};

/** Tests for sub-linear harmonic density scaling */
class HarmonicDensityTests : public juce::UnitTest
{
public:
    HarmonicDensityTests() : UnitTest("Harmonic Density Scaling", TestCategories::DSP) {}
    void runTest() override;

private:
    void testSubLinearScaling();
    void testClipTypeSpecificity();
    void testNoNaNOrInf();
};

/** Tests for generateLFOWaveform() - all 5 waveforms */
class LFOTests : public juce::UnitTest
{
public:
    LFOTests() : UnitTest("LFO Waveforms", TestCategories::DSP) {}
    void runTest() override;

private:
    void testWaveformShape(PluginProcessor& processor, int waveformType, const juce::String& label);
    void testOutputRange(PluginProcessor& processor);
    void testRandomSampleHold(PluginProcessor& processor);
};

/** Tests for LFO destination routing */
class LFODestinationTests : public juce::UnitTest
{
public:
    LFODestinationTests() : UnitTest("LFO Destination Routing", TestCategories::DSP) {}
    void runTest() override;

private:
    void testDestination(int destIndex, const juce::String& paramID, float centerValue);
};

/** Tests for LFO BPM sync toggle and division parameter */
class LFOBpmSyncTests : public juce::UnitTest
{
public:
    LFOBpmSyncTests() : UnitTest("LFO BPM Sync", TestCategories::DSP) {}
    void runTest() override;
};

//==============================================================================
// Integration Tests
//==============================================================================

/** Tests for full processBlock() signal chain */
class ProcessBlockTests : public juce::UnitTest
{
public:
    ProcessBlockTests() : UnitTest("Process Block Integration", TestCategories::ProcessBlock) {}
    void runTest() override;

private:
    void testTrueBypass();
    void test808SafeMode();
    void testOversampling();
    void testDCBlocking();
    void testWetDryMix();
    void testEmptyBufferHandling();
    void testOutputGain();
    void testMonoInStereoOut();
    void testMonoInputToggle();
    void testMonoSourceDetection();
    void testMonoSourceDetectionWithNoiseFloor();
};

/** Null-test gate for PR-8 processBlock decomposition — bit-exact determinism check */
class ProcessBlockDecompTest : public juce::UnitTest
{
public:
    ProcessBlockDecompTest() : UnitTest("ProcessBlock Decomposition", TestCategories::ProcessBlock) {}
    void runTest() override;
};

/** Tests for dry/wet alignment across the oversampling boundary */
class DryWetAlignmentTests : public juce::UnitTest
{
public:
    DryWetAlignmentTests() : UnitTest("Dry/Wet Alignment", TestCategories::ProcessBlock) {}
    void runTest() override;

private:
    void testDryOnlyLatency();
    void testNoCombFiltering();
    void testFullyWetPathUnaffected();
    void testOversamplingReinit();
    void testIirPartialMixCoherence();
    void testBypassLatencyCompensation();
    void testDryOversamplerStaysWarm();
    void testResetClearsWetOversampler();
};

/** Tests for all parameters - ranges and smoothing */
class ParameterTests : public juce::UnitTest
{
public:
    ParameterTests() : UnitTest("Parameter Validation", TestCategories::Parameters) {}
    void runTest() override;

private:
    void testParameterRanges(PluginProcessor& processor);
    void testParameterDefaults(PluginProcessor& processor);
    void testParameterSmoothing(PluginProcessor& processor);
    void testParameterPointerValidity(PluginProcessor& processor);
};

/** Tests for multi-sample-rate support */
class SampleRateTests : public juce::UnitTest
{
public:
    SampleRateTests() : UnitTest("Sample Rate Adaptation", TestCategories::ProcessBlock) {}
    void runTest() override;

private:
    void testSampleRate(double sampleRate);
    void testRuntimeSampleRateChange();
};

//==============================================================================
// Safety Tests
//==============================================================================

/** Tests for thread safety - scope buffer, atomics */
class ThreadSafetyTests : public juce::UnitTest
{
public:
    ThreadSafetyTests() : UnitTest("Thread Safety", TestCategories::ThreadSafety) {}
    void runTest() override;

private:
    void testScopeBufferAccess();
    void testScopeDrainExcess();
    void testAtomicGainReduction();
    void testMultiInstanceIndependence();
    void testReleaseWaitsForRebuild();
    void testPerInstanceRandomGenerators();
};

/** Tests for the debug RT-allocation guard (PR-0 instrumentation). */
class RTAllocationGuardTest : public juce::UnitTest
{
public:
    RTAllocationGuardTest() : UnitTest("RT Allocation Guard", TestCategories::ThreadSafety) {}
    void runTest() override;
};

class RTBufferPreallocTest : public juce::UnitTest
{
public:
    RTBufferPreallocTest() : UnitTest("RT Buffer Preallocation", TestCategories::ThreadSafety) {}
    void runTest() override;
};

class RTCleanPreHighPassTest : public juce::UnitTest
{
public:
    RTCleanPreHighPassTest() : UnitTest("RT Clean Pre HighPass", TestCategories::ThreadSafety) {}
    void runTest() override;
};

class RTCleanSubGuardTest : public juce::UnitTest
{
public:
    RTCleanSubGuardTest() : UnitTest("RT Clean Sub Guard", TestCategories::ThreadSafety) {}
    void runTest() override;
};

class RTCleanOversamplingTest : public juce::UnitTest
{
public:
    RTCleanOversamplingTest() : UnitTest("RT Clean Oversampling", TestCategories::ThreadSafety) {}
    void runTest() override;
};

// Verifies the Sub Guard band-split sums flat (no notch/dip) at the crossover through
// processBlock, at the old zone frequencies (60, 100, 150 Hz). Before step 6 these were
// the LR24, LR18 and LR12 banks; now one LR48 split around the drive.
class SubGuardCrossoverFlatnessTest : public juce::UnitTest
{
public:
    SubGuardCrossoverFlatnessTest() : UnitTest("Sub Guard Crossover Flatness", TestCategories::DSP) {}
    void runTest() override;
};

// Verifies that sweeping the Sub Guard crossover frequency 60 -> 200 -> 60 Hz is
// click-free. It once guarded the order crossfade at the old zone boundaries (92 Hz,
// 142 Hz); since step 6 there is one LR48 at every frequency.
class SubGuardSweepTest : public juce::UnitTest
{
public:
    SubGuardSweepTest() : UnitTest("Sub Guard Sweep", TestCategories::DSP) {}
    void runTest() override;
};

// SubGuardSplitter on its own (step 6): low + high, with the post-drive half applied and
// nothing between, is an LR48 sum, flat to 0.01 dB from 20 Hz to 20 kHz at 60-200 Hz; and
// the double-precision sections stay finite and settle at 192 kHz x 4, down to a 1 Hz
// crossover (true bypass skips Sub Guard at drive 0, so processBlock cannot show this).
class SubGuardSplitterTest : public juce::UnitTest
{
public:
    SubGuardSplitterTest() : UnitTest("Sub Guard Splitter", TestCategories::DSP) {}
    void runTest() override;
};

class RTCleanToneSweepTest : public juce::UnitTest
{
public:
    RTCleanToneSweepTest() : UnitTest("RT Clean Tone Sweep", TestCategories::ThreadSafety) {}
    void runTest() override;
};

class RTCleanSampleRateDriftTest : public juce::UnitTest
{
public:
    RTCleanSampleRateDriftTest() : UnitTest("RT Clean Sample Rate Drift", TestCategories::ThreadSafety) {}
    void runTest() override;
};

// PR-6: Linear-Phase Dry toggle — FIR oversampling path
class LinearPhaseDryTest : public juce::UnitTest
{
public:
    LinearPhaseDryTest() : UnitTest("Linear Phase Dry", TestCategories::DSP) {}
    void runTest() override;
};

// PR-14: verify coefficient updates actually reach the per-channel Filter.
class CoefficientPropagationTest : public juce::UnitTest
{
public:
    CoefficientPropagationTest() : UnitTest("Coefficient Propagation", TestCategories::DSP) {}
    void runTest() override;
};

// PR-7: verify FastMath approximation accuracy and plugin tolerance with fast math.
class FastMathAccuracyTest : public juce::UnitTest
{
public:
    FastMathAccuracyTest() : UnitTest("Fast Math Accuracy", TestCategories::DSP) {}
    void runTest() override;
};

// Free-draw graphic EQ: boost/cut, band selectivity, SR stability, RT-safety, state.
class GraphicEqTests : public juce::UnitTest
{
public:
    GraphicEqTests() : UnitTest("Graphic EQ", TestCategories::DSP) {}
    void runTest() override;
};

/** Tests for state save/load */
class StateIOTests : public juce::UnitTest
{
public:
    StateIOTests() : UnitTest("State Save/Load", TestCategories::StateIO) {}
    void runTest() override;

private:
    void testGetStateInformation();
    void testSetStateInformation();
    void testRoundTrip();
    void testInvalidDataHandling();
    void testVersionStamp();
    void testLegacyMigration();
};

//==============================================================================
// Factory Preset Tests
//==============================================================================

/** Tests for the shared factory preset bank (FactoryPresets.h) */
class FactoryPresetTests : public juce::UnitTest
{
public:
    FactoryPresetTests() : UnitTest("Factory Presets", TestCategories::StateIO) {}
    void runTest() override;

private:
    void testBankSize();
    void testParamIdsExist();
    void testPresetsProduceFiniteOutput();
    void testPresetsLeaveLegacyFilterOff();
    void testPresetsResetTheEq();
    void testDefaultPresetMatchesAFreshInstance();
};

//==============================================================================
// Golden Audio Tests
//==============================================================================

/** Renders fixed cases (explicit parameters, seeded noise, a synthetic 808 + mids input)
    and compares them with the 32-bit float WAVs in Resources/TestAudio. A missing reference
    fails; DISTORTION_GOLDEN_GENERATE=1 writes the references instead of comparing. */
class GoldenAudioTests : public juce::UnitTest
{
public:
    GoldenAudioTests() : UnitTest("Golden Audio Reference", TestCategories::GoldenAudio) {}
    void runTest() override;
};

//==============================================================================
// Output Limiter Tests
//==============================================================================

/** Tests for final output soft limiter */
class OutputLimiterTests : public juce::UnitTest
{
public:
    OutputLimiterTests() : UnitTest("Output Limiter", TestCategories::DSP) {}
    void runTest() override;

private:
    void testThresholdEnforcement();
    void testTransparencyBelowThreshold();
    void testStereoLinking();
    void testSoftKnee();
    void testEnvelopeAttackRelease();
    void testStateReset();
    void testGlobalMixCeiling();
    void testFirstSampleCeiling();
};

//==============================================================================
// Normalization Tests (clip type level matching)
//==============================================================================

/** Tests that all clip types produce similar RMS output levels */
class NormalizationTests : public juce::UnitTest
{
public:
    NormalizationTests() : UnitTest("Clip Type Normalization", TestCategories::DSP) {}
    void runTest() override;

private:
    void testClipTypeLevelMatching();
};

//==============================================================================
// Stateful Distortion Tests (Tube/Tape memory)
//==============================================================================

/** Tests that Tube and Tape algorithms have signal-history-dependent output */
class StatefulDistortionTests : public juce::UnitTest
{
public:
    StatefulDistortionTests() : UnitTest("Stateful Distortion", TestCategories::DSP) {}
    void runTest() override;

private:
    void testTubeBiasShift();
    void testTapeHysteresis();
};

//==============================================================================
// Sub Guard / Input Filter Spectral Tests
//==============================================================================

/** Sub Guard crossover sums flat: same noise through Sub Guard OFF vs ON should
    leave the spectrum unchanged (no dip/null at the crossover). Migrated from the
    render harness's --verify-subguard so it runs automatically in CI. */
class SubGuardFlatnessTest : public juce::UnitTest
{
public:
    SubGuardFlatnessTest() : UnitTest("Sub Guard Spectral Flatness", TestCategories::DSP) {}
    void runTest() override;
};

/** Sub Guard behaviour that clicked or leaked before the plan in
    docs/SUB_GUARD_TRANSITION_REVIEW.md (section 5), each asserted since the step that
    fixed it: the clean sub (steps 4-6: its level and the products below the crossover),
    the reversal mid-fade and boundary chatter (step 6 removed the order zones), the on/off
    switches and rapid toggling (step 7's on/off weight), and the large-buffer sweeps (F6,
    which never failed). Every measurement is logged. These were the "Sub Guard Pending"
    tests, asserted only with DISTORTION_PENDING_TESTS=1 until each fix landed. */
class SubGuardBehaviourTests : public juce::UnitTest
{
public:
    SubGuardBehaviourTests() : UnitTest("Sub Guard Behaviour", TestCategories::DSP) {}
    void runTest() override;

private:
    void runCleanSubTests();
    void runOffThenOnTest(bool distorted);
    void runOnThenOffTest(bool distorted);
    void runToggleTest(bool distorted);
    void runWarmSwitchOnTest(bool distorted);
    void runReverseMidFadeTest(bool distorted);
    void runBoundaryChatterTests(bool distorted);
    void runLargeBufferSweepTest(bool distorted);
    void runLeaveBypassTest();
};

/** F8: a state load (preset or session) resets every Sub Guard bank, so the first blocks
    after it match a processor whose banks were all reset, at the old zone frequencies
    (60, 100 and 150 Hz, once the LR24, LR18 and LR12 banks; one LR48 since step 6).
    Moved out of the then pending Sub Guard tests once fixed (step 2). */
class SubGuardStateLoadTest : public juce::UnitTest
{
public:
    SubGuardStateLoadTest() : UnitTest("Sub Guard State Load", TestCategories::DSP) {}
    void runTest() override;

private:
    void runStateLoadTests(bool distorted);
};

/** Input multimode filter shapes correctly in true bypass (distortion + comp off):
    high-pass cuts lows, low-pass cuts highs, band-pass cuts both. Migrated from the
    render harness's --verify-filter. Also guards the bypass-path filter behaviour. */
class InputFilterModeTest : public juce::UnitTest
{
public:
    InputFilterModeTest() : UnitTest("Input Filter Modes", TestCategories::DSP) {}
    void runTest() override;
};

class ShapeFilterTests : public juce::UnitTest
{
public:
    ShapeFilterTests() : UnitTest("Shape Filter", TestCategories::DSP) {}
    void runTest() override;
};

class ShapeProcessorTests : public juce::UnitTest
{
public:
    ShapeProcessorTests() : UnitTest("Shape Processor", TestCategories::DSP) {}
    void runTest() override;
};

/** The Shape / Legacy switch (legacyFilter): only the chosen input-stage control
    runs, the LFO's Shape target follows it, and older states open in the mode that
    keeps them sounding the same. */
class LegacyFilterSwitchTests : public juce::UnitTest
{
public:
    LegacyFilterSwitchTests() : UnitTest("Legacy Filter Switch", TestCategories::DSP) {}
    void runTest() override;
};

//==============================================================================
// Test Runner Function
//==============================================================================

//==============================================================================
// Sanity Test (no PluginProcessor dependency)
//==============================================================================

/** Tests for CyclingComboBox::cycleSelection — wrap + excluded-ID skipping */
class CyclingComboBoxTests : public juce::UnitTest
{
public:
    CyclingComboBoxTests() : juce::UnitTest("CyclingComboBox", "UI") {}
    void runTest() override;
};

class SanityTests : public juce::UnitTest
{
public:
    SanityTests() : juce::UnitTest("Sanity Tests", "Distortion") {}

    void runTest() override
    {
        beginTest("Basic Math");
        expect(1 + 1 == 2, "Basic addition failed");
        expect(2 * 3 == 6, "Basic multiplication failed");

        beginTest("Audio Buffer Creation");
        juce::AudioBuffer<float> buffer(2, 512);
        expect(buffer.getNumChannels() == 2, "Channel count mismatch");
        expect(buffer.getNumSamples() == 512, "Sample count mismatch");
        buffer.clear();
        expect(juce::exactlyEqual(buffer.getMagnitude(0, 512), 0.0f), "Buffer not cleared");
    }
};

class MinimalProcessorTest : public juce::UnitTest
{
public:
    MinimalProcessorTest() : juce::UnitTest("Minimal Processor Test", "Distortion") {}

    void runTest() override
    {
        beginTest("Create Processor");
        {
            PluginProcessor processor;
            expect(true, "Processor created");
        }

        beginTest("Prepare To Play");
        {
            PluginProcessor processor;
            processor.prepareToPlay(44100.0, 512);
            expect(true, "PrepareToPlay completed");
        }

        beginTest("Process Block");
        {
            PluginProcessor processor;
            processor.prepareToPlay(44100.0, 512);

            juce::AudioBuffer<float> buffer(2, 512);
            buffer.clear();
            juce::MidiBuffer midi;

            processor.processBlock(buffer, midi);
            expect(true, "ProcessBlock completed");
        }
    }
};

class DiagReportJsonTest : public juce::UnitTest
{
public:
    DiagReportJsonTest() : juce::UnitTest ("Diagnostics Report JSON", "Diagnostics") {}
    void runTest() override
    {
        beginTest ("round-trips all fields");
        diag::Report r;
        r.trigger = "user"; r.installId = "abc-123"; r.pluginVersion = "v9.9";
        r.os = "Linux"; r.hostWrapper = "VST3"; r.hostName = "Reaper";
        r.sampleRate = 48000.0; r.blockSize = 512;
        r.nonFiniteBlocks = 3; r.totalBlocks = 1000;
        r.message = "it broke"; r.createdUtc = "2026-06-17T00:00:00Z";

        bool ok = false;
        auto back = diag::Report::fromJson (r.toJson(), ok);
        expect (ok, "fromJson failed to parse");
        expectEquals (back.trigger, r.trigger);
        expectEquals (back.installId, r.installId);
        expectEquals (back.sampleRate, r.sampleRate);
        expectEquals ((int) back.nonFiniteBlocks, (int) r.nonFiniteBlocks);
        expectEquals (back.message, r.message);
        expectEquals (back.schema, r.schema);
        expectEquals (back.pluginVersion, r.pluginVersion);
        expectEquals (back.os, r.os);
        expectEquals (back.hostWrapper, r.hostWrapper);
        expectEquals (back.hostName, r.hostName);
        expectEquals (back.blockSize, r.blockSize);
        expectEquals ((juce::int64) back.totalBlocks, (juce::int64) r.totalBlocks);
        expectEquals (back.createdUtc, r.createdUtc);

        beginTest ("garbage input fails cleanly");
        bool ok2 = true;
        diag::Report::fromJson ("not json {", ok2);
        expect (! ok2, "garbage should set ok=false");

        // The server refuses a body over 16,384 characters (413) and keeps only the first
        // 4,000 of the message. JUCE writes non-ASCII as \uXXXX (an emoji is two of them),
        // so a 4,000-character message can still be three times too big.
        beginTest ("the body is one line");
        expect (! r.toJson().containsAnyOf ("\r\n"),
                "a multi-line body grows when the store writes it with CRLF endings");

        beginTest ("fitMessage keeps 4000 characters of a long message");
        {
            diag::Report big = r;
            big.message = juce::String::repeatedString ("a", 9000);
            big.fitMessage();
            expectEquals (big.message.length(), diag::Report::maxMessageChars);
            expect (big.toJson().getNumBytesAsUTF8() <= (size_t) diag::Report::maxBodyBytes,
                    "body over the server's limit");
        }

        beginTest ("fitMessage keeps an emoji message under the server's limit");
        {
            diag::Report big = r;
            juce::String emoji;
            emoji << juce::String::charToString ((juce_wchar) 0x1F525);   // two \u escapes each
            big.message = juce::String::repeatedString (emoji, 4000);
            big.fitMessage();
            const auto bytes = (int) big.toJson().getNumBytesAsUTF8();
            expect (bytes <= diag::Report::maxBodyBytes, "body " + juce::String (bytes) + " bytes");
            expect (bytes > diag::Report::maxBodyBytes - 16,
                    "trimmed more than needed: " + juce::String (bytes) + " bytes");
            expect (big.message.isNotEmpty() && big.message.containsOnly (emoji),
                    "trimming split a character");
            // JUCE's parser reads each \u escape as its own character (no surrogate
            // pairing), so compare the escapes the server's JSON.parse will join.
            const auto body = big.toJson();
            bool ok3 = false;
            diag::Report::fromJson (body, ok3);
            expect (ok3, "trimmed body does not parse");
            int pairs = 0;
            for (int i = body.indexOf ("\\ud83d\\udd25"); i >= 0; i = body.indexOf (i + 1, "\\ud83d\\udd25"))
                ++pairs;
            expectEquals (pairs, big.message.length(), "an emoji lost half of its surrogate pair");
        }

        beginTest ("fitMessage leaves a short message alone");
        {
            diag::Report small = r;
            small.fitMessage();
            expectEquals (small.message, r.message);
        }

        beginTest ("compose fits the message");
        {
            auto c = diag::ReportComposer::compose ("user", juce::String::repeatedString ("b", 5000),
                                                    {}, 48000.0, 256,
                                                    juce::AudioProcessor::wrapperType_VST3, "id");
            expectEquals (c.message.length(), diag::Report::maxMessageChars);
        }
    }
};

class DiagReportStoreTest : public juce::UnitTest
{
public:
    DiagReportStoreTest() : juce::UnitTest ("Diagnostics ReportStore", "Diagnostics") {}
    void runTest() override
    {
        auto tmp = juce::File::createTempFile ("diagq");
        tmp.deleteFile();
        tmp.createDirectory();

        diag::ReportStore store (tmp);

        beginTest ("enqueue writes a pending file");
        diag::Report r; r.trigger = "auto"; r.installId = "x";
        auto f = store.enqueue (r);
        expect (f.existsAsFile(), "enqueue did not create file");
        expectEquals (store.listPending().size(), 1);

        beginTest ("claim hides file from listPending, revert restores");
        auto claimed = store.claim (f);
        expect (claimed.existsAsFile(), "claim target missing");
        expectEquals (store.listPending().size(), 0);
        store.revert (claimed);
        expectEquals (store.listPending().size(), 1);

        beginTest ("remove deletes");
        store.remove (store.listPending()[0]);
        expectEquals (store.listPending().size(), 0);

        beginTest ("prune enforces max file cap (drops oldest)");
        for (int i = 0; i < diag::ReportStore::maxFiles + 10; ++i)
            store.enqueue (r);
        expect (store.listPending().size() <= diag::ReportStore::maxFiles,
                "prune did not cap the queue");

        beginTest ("recoverStaleClaims reverts orphaned .sending files");
        for (auto& g : store.listPending()) store.remove (g);   // clear
        auto orphan = store.enqueue (r);
        store.claim (orphan);                                    // .sending with no drainer
        expectEquals (store.listPending().size(), 0);
        store.recoverStaleClaims();
        expectEquals (store.listPending().size(), 1);

        beginTest ("prune drops files older than maxAgeDays");
        for (auto& g : store.listPending()) store.remove (g);          // clear
        auto old = store.enqueue (r);
        old.setLastModificationTime (juce::Time::getCurrentTime()
                                       - juce::RelativeTime::days (diag::ReportStore::maxAgeDays + 1));
        auto fresh = store.enqueue (r);   // enqueue() runs prune(), which should drop `old`
        expect (! old.existsAsFile(),   "stale file should be pruned by age cap");
        expect (fresh.existsAsFile(),   "fresh file should survive age cap");

        beginTest ("prune drops auto reports before user reports");
        {
            for (auto& g : store.listPending()) store.remove (g);
            diag::Report user; user.trigger = "user"; user.message = "keep";
            juce::Array<juce::File> users;
            for (int i = 0; i < 3; ++i)
            {
                users.add (store.enqueue (user));
                // Oldest first, so an age-ordered prune would take these.
                users.getLast().setLastModificationTime (juce::Time::getCurrentTime()
                                                         - juce::RelativeTime::hours (10 - i));
            }
            for (int i = 0; i < diag::ReportStore::maxFiles + 5; ++i)
                store.enqueue (r);   // auto
            expectEquals (store.listPending().size(), diag::ReportStore::maxFiles);
            for (auto& u : users)
                expect (u.existsAsFile(), "a user report was pruned while auto reports remained");
        }

        beginTest ("prune drops the oldest user reports once no auto report is left");
        {
            for (auto& g : store.listPending()) store.remove (g);
            diag::Report user; user.trigger = "user";
            auto oldest = store.enqueue (user);
            oldest.setLastModificationTime (juce::Time::getCurrentTime() - juce::RelativeTime::hours (1));
            for (int i = 0; i < diag::ReportStore::maxFiles; ++i)
                store.enqueue (user);
            expectEquals (store.listPending().size(), diag::ReportStore::maxFiles);
            expect (! oldest.existsAsFile(), "the oldest user report should go first");
        }

        beginTest ("update rewrites a pending report in place");
        {
            for (auto& g : store.listPending()) store.remove (g);
            diag::Report a; a.trigger = "auto"; a.nonFiniteBlocks = 1;
            auto queued = store.enqueue (a);
            a.nonFiniteBlocks = 7;
            expect (store.update (queued, a), "update failed");
            expectEquals (store.listPending().size(), 1);
            bool ok = false;
            auto back = diag::Report::fromJson (queued.loadFileAsString(), ok);
            expect (ok, "updated file does not parse");
            expectEquals ((int) back.nonFiniteBlocks, 7);
        }

        beginTest ("update leaves a claimed report alone");
        {
            for (auto& g : store.listPending()) store.remove (g);
            diag::Report a; a.trigger = "auto";
            auto queued = store.enqueue (a);
            auto held = store.claim (queued);
            expect (! store.update (queued, a), "updated a report a drainer holds");
            expect (! queued.existsAsFile(), "update re-created a claimed report (it would send twice)");
            store.remove (held);
        }

        tmp.deleteRecursively();
    }
};

class DiagSinkComposerTest : public juce::UnitTest
{
public:
    DiagSinkComposerTest() : juce::UnitTest ("Diagnostics Sink+Composer", "Diagnostics") {}
    void runTest() override
    {
        beginTest ("noteBlock is allocation-free (RT-safe)");
        diag::DiagnosticsSink sink;
        // rt_guard:: only exists when DISTORTION_RT_GUARD is defined (test target only).
        // This header is also compiled into the plugin in JUCE_DEBUG (PluginProcessor.cpp),
        // where the guard is absent — so the allocation assertion is gated, and the #else
        // path still exercises noteBlock so the rest of the sub-test stays meaningful.
       #if defined (DISTORTION_RT_GUARD) && DISTORTION_RT_GUARD
        rt_guard::resetAllocationCounter();
        {
            rt_guard::ScopedRTAssert scope;
            for (int i = 0; i < 1000; ++i)
                sink.noteBlock (i % 100 != 0);   // 1% non-finite
        }
        expectEquals (rt_guard::getAllocationCount(), 0, "noteBlock allocated on audio thread");
       #else
        for (int i = 0; i < 1000; ++i)
            sink.noteBlock (i % 100 != 0);       // 1% non-finite
       #endif
        expect (sink.hasAnomalies(), "should have flagged anomalies");
        expectEquals ((int) sink.snapshot().nonFiniteBlocks, 10);
        expectEquals ((int) sink.snapshot().totalBlocks, 1000);

        beginTest ("reset clears counters");
        sink.reset();
        expect (! sink.hasAnomalies(), "reset failed");
        expectEquals ((int) sink.snapshot().totalBlocks, 0);

        beginTest ("composer populates report from snapshot");
        diag::DiagnosticsSink::Summary sum { 3, 500 };
        auto r = diag::ReportComposer::compose ("auto", "", sum, 48000.0, 256,
                                                juce::AudioProcessor::wrapperType_VST3, "id-1");
        expectEquals (r.trigger, juce::String ("auto"));
        expectEquals (r.installId, juce::String ("id-1"));
        expectEquals (r.sampleRate, 48000.0);
        expectEquals ((int) r.nonFiniteBlocks, 3);
        expect (r.os.isNotEmpty(), "os should be filled");
        expect (r.createdUtc.isNotEmpty(), "timestamp should be filled");
        expectEquals (r.hostWrapper, juce::String ("VST3"));

        beginTest ("loadOrCreateInstallId is stable across calls");
        auto idFile = juce::File::createTempFile ("iid");
        idFile.deleteFile();
        auto id1 = diag::ReportComposer::loadOrCreateInstallId (idFile);
        auto id2 = diag::ReportComposer::loadOrCreateInstallId (idFile);
        expect (id1.isNotEmpty(), "id should be generated");
        expectEquals (id1, id2);
        idFile.deleteFile();
    }
};

struct FakeTransport : diag::ITransport
{
    int calls = 0; bool succeed = true; int failStatus = 0; juce::StringArray bodies;
    diag::TransportResult post (const juce::String&, const juce::String& body, int) override
    {
        ++calls; bodies.add (body);
        return { succeed, succeed ? 200 : failStatus };
    }
};

class DiagSenderTest : public juce::UnitTest
{
public:
    DiagSenderTest() : juce::UnitTest ("Diagnostics ReportSender", "Diagnostics") {}
    void runTest() override
    {
        auto tmp = juce::File::createTempFile ("diagsend");
        tmp.deleteFile(); tmp.createDirectory();

        beginTest ("success deletes the report");
        {
            auto dir = tmp.getChildFile (juce::Uuid().toString()); dir.createDirectory();
            diag::ReportStore store (dir);
            diag::Report r; r.trigger = "auto";
            store.enqueue (r); store.enqueue (r);
            FakeTransport tx;
            diag::ReportSender sender (store, tx, "https://example.test/r");
            int sent = sender.drainOnce (10);
            expectEquals (sent, 2);
            expectEquals (store.listPending().size(), 0);
            expectEquals (tx.calls, 2);
        }

        beginTest ("failure keeps the report for retry");
        {
            auto dir = tmp.getChildFile (juce::Uuid().toString()); dir.createDirectory();
            diag::ReportStore store (dir);
            diag::Report r; r.trigger = "auto"; store.enqueue (r);
            FakeTransport tx; tx.succeed = false;
            diag::ReportSender sender (store, tx, "https://example.test/r");
            int sent = sender.drainOnce (10);
            expectEquals (sent, 0);
            expectEquals (store.listPending().size(), 1);  // reverted, not lost
        }

        beginTest ("per-launch send cap is honored");
        {
            auto dir = tmp.getChildFile (juce::Uuid().toString()); dir.createDirectory();
            diag::ReportStore store (dir);
            diag::Report r; r.trigger = "auto";
            for (int i = 0; i < 5; ++i) store.enqueue (r);
            FakeTransport tx;
            diag::ReportSender sender (store, tx, "https://example.test/r");
            int sent = sender.drainOnce (3);
            expectEquals (sent, 3);
            expectEquals (store.listPending().size(), 2);
        }

        beginTest ("opted-out drain purges auto reports but still sends user reports");
        {
            auto dir = tmp.getChildFile (juce::Uuid().toString()); dir.createDirectory();
            diag::ReportStore store (dir);
            diag::Report autoR; autoR.trigger = "auto";
            diag::Report userR; userR.trigger = "user"; userR.message = "keepme";
            store.enqueue (autoR);
            store.enqueue (userR);
            FakeTransport tx;
            diag::ReportSender sender (store, tx, "https://example.test/r");
            int sent = sender.drainOnce (10, /*allowAutoReports*/ false);
            expectEquals (sent, 1);                          // only the user report was sent
            expectEquals (tx.calls, 1);
            expect (tx.bodies[0].contains ("keepme"), "the sent report was not the user report");
            expectEquals (store.listPending().size(), 0);    // auto purged, user sent → queue empty
        }

        // A report the server refuses as malformed (400) or too big (413) would be refused
        // again on every launch and hold a place in the queue for 30 days.
        for (const int status : { 400, 413 })
        {
            beginTest ("a report refused " + juce::String (status) + " is dropped");
            auto dir = tmp.getChildFile (juce::Uuid().toString()); dir.createDirectory();
            diag::ReportStore store (dir);
            diag::Report r; r.trigger = "user"; store.enqueue (r);
            FakeTransport tx; tx.succeed = false; tx.failStatus = status;
            diag::ReportSender sender (store, tx, "https://example.test/r");
            expectEquals (sender.drainOnce (10), 0, "a refused report counted as sent");
            expectEquals (store.listPending().size(), 0, "refused report kept for retry");
            expectEquals (dir.findChildFiles (juce::File::findFiles, false, "*.sending").size(), 0);
        }

        for (const int status : { 429, 500, 0 })
        {
            beginTest ("a report answered " + juce::String (status) + " stays queued");
            auto dir = tmp.getChildFile (juce::Uuid().toString()); dir.createDirectory();
            diag::ReportStore store (dir);
            diag::Report r; r.trigger = "user"; store.enqueue (r);
            FakeTransport tx; tx.succeed = false; tx.failStatus = status;
            diag::ReportSender sender (store, tx, "https://example.test/r");
            sender.drainOnce (10);
            expectEquals (store.listPending().size(), 1, "a retryable report was lost");
        }

        tmp.deleteRecursively();
    }
};

class DiagPingSenderTest : public juce::UnitTest
{
public:
    DiagPingSenderTest() : juce::UnitTest ("Diagnostics PingSender", "Diagnostics") {}
    void runTest() override
    {
        auto tmp = juce::File::createTempFile ("diagping");
        tmp.deleteFile(); tmp.createDirectory();
        diag::Ping ping; ping.installId = "id-1"; ping.pluginVersion = "v9.9";

        beginTest ("first send of the day POSTs and writes the marker");
        {
            auto marker = tmp.getChildFile ("lastPing1");
            FakeTransport tx;
            diag::PingSender sender (tx, "https://example.test/ping", marker);
            bool attempted = sender.sendIfDue (ping, "2026-09-13");
            expect (attempted, "should have attempted a send");
            expectEquals (tx.calls, 1);
            expectEquals (marker.loadFileAsString(), juce::String ("2026-09-13"));
        }

        beginTest ("second send same day is skipped");
        {
            auto marker = tmp.getChildFile ("lastPing2");
            marker.replaceWithText ("2026-09-13");
            FakeTransport tx;
            diag::PingSender sender (tx, "https://example.test/ping", marker);
            bool attempted = sender.sendIfDue (ping, "2026-09-13");
            expect (! attempted, "should have skipped, same day already sent");
            expectEquals (tx.calls, 0);
        }

        beginTest ("new day resends");
        {
            auto marker = tmp.getChildFile ("lastPing3");
            marker.replaceWithText ("2026-09-12");
            FakeTransport tx;
            diag::PingSender sender (tx, "https://example.test/ping", marker);
            bool attempted = sender.sendIfDue (ping, "2026-09-13");
            expect (attempted, "should resend on a new day");
            expectEquals (tx.calls, 1);
            expectEquals (marker.loadFileAsString(), juce::String ("2026-09-13"));
        }

        beginTest ("failed POST does not write the marker, so it retries next launch");
        {
            auto marker = tmp.getChildFile ("lastPing4");
            FakeTransport tx; tx.succeed = false;
            diag::PingSender sender (tx, "https://example.test/ping", marker);
            bool attempted = sender.sendIfDue (ping, "2026-09-13");
            expect (attempted, "should still count as an attempt");
            expect (! marker.existsAsFile(), "marker must stay absent after a failed send");
        }

        beginTest ("compose populates ping from install id + wrapper type");
        {
            auto p = diag::Ping::compose (juce::AudioProcessor::wrapperType_VST3, "id-2");
            expectEquals (p.installId, juce::String ("id-2"));
            expectEquals (p.hostWrapper, juce::String ("VST3"));
            expect (p.os.isNotEmpty(), "os should be filled");
            expect (p.createdUtc.isNotEmpty(), "timestamp should be filled");
            expect (p.toJson().contains ("id-2"), "installId should round-trip into the JSON body");
        }

        tmp.deleteRecursively();
    }
};

class DiagProcessorTest : public juce::UnitTest
{
public:
    DiagProcessorTest() : juce::UnitTest ("Diagnostics Processor Integration", "Diagnostics") {}
    void runTest() override
    {
        beginTest ("consent defaults ON and is settable");
        {
            PluginProcessor p;
            expect (p.areBugReportsEnabled(), "should default ON");
            p.setBugReportsEnabled (false);
            expect (! p.areBugReportsEnabled(), "setter failed");
        }

        beginTest ("processBlock feeds the diagnostics sink");
        {
            PluginProcessor p;
            p.prepareToPlay (48000.0, 64);
            juce::AudioBuffer<float> buf (2, 64); juce::MidiBuffer midi; buf.clear();
            const auto before = (int) p.diagnosticsSink().snapshot().totalBlocks;
            p.processBlock (buf, midi);
            expectEquals ((int) p.diagnosticsSink().snapshot().totalBlocks, before + 1,
                          "probe not wired into processBlock");
            const auto nfBefore = (int) p.diagnosticsSink().snapshot().nonFiniteBlocks;
            buf.setSample (0, 0, std::numeric_limits<float>::quiet_NaN());
            p.processBlock (buf, midi);
            expectEquals ((int) p.diagnosticsSink().snapshot().nonFiniteBlocks, nfBefore + 1,
                          "non-finite input not flagged by probe");
        }

        beginTest ("submitUserReport enqueues a user report (hermetic)");
        {
            auto dir = juce::File::createTempFile ("diagproc");
            dir.deleteFile(); dir.createDirectory();
            FakeTransport tx; tx.succeed = false;   // report is never removed by a 'successful' send
            {
                PluginProcessor p;
                p.initDiagnosticsForTesting (dir, tx);
                p.setBugReportsEnabled (true);
                p.submitUserReport ("hermetic-USE53-msg");
            }   // ~PluginProcessor joins any drain thread
            diag::ReportStore store (dir);
            store.recoverStaleClaims();             // un-claim if the drain grabbed it
            auto pending = store.listPending();
            expect (pending.size() >= 1, "user report not enqueued");
            bool found = false;
            for (auto& f : pending)
                if (f.loadFileAsString().contains ("hermetic-USE53-msg")) found = true;
            expect (found, "user report body missing");
            dir.deleteRecursively();
        }

        // The sender-level purge is covered by DiagSenderTest; these two pin the
        // step before it — that an opted-out session never queues an 'auto'
        // report in the first place (RELEASE_CHECKLIST 6, "Opt-out works").
        beginTest ("consent OFF queues no auto report at teardown");
        {
            auto dir = juce::File::createTempFile ("diagoptout");
            dir.deleteFile(); dir.createDirectory();
            FakeTransport tx; tx.succeed = false;   // nothing may leave the queue by 'sending'
            {
                PluginProcessor p;
                p.initDiagnosticsForTesting (dir, tx);
                p.setBugReportsEnabled (false);
                p.prepareToPlay (48000.0, 64);
                juce::AudioBuffer<float> buf (2, 64); juce::MidiBuffer midi; buf.clear();
                buf.setSample (0, 0, std::numeric_limits<float>::quiet_NaN());
                p.processBlock (buf, midi);
                expect (p.diagnosticsSink().hasAnomalies(), "probe did not flag the NaN");
            }   // ~PluginProcessor: the auto-report flush must be skipped
            diag::ReportStore store (dir);
            store.recoverStaleClaims();
            expectEquals (store.listPending().size(), 0,
                          "an auto report was queued despite consent being off");
            expectEquals (tx.calls, 0, "an opted-out session attempted a send");
            dir.deleteRecursively();
        }

        beginTest ("consent ON queues the auto report at teardown");
        {
            auto dir = juce::File::createTempFile ("diagoptin");
            dir.deleteFile(); dir.createDirectory();
            FakeTransport tx; tx.succeed = false;
            {
                PluginProcessor p;
                p.initDiagnosticsForTesting (dir, tx);
                p.setBugReportsEnabled (true);
                p.prepareToPlay (48000.0, 64);
                juce::AudioBuffer<float> buf (2, 64); juce::MidiBuffer midi; buf.clear();
                buf.setSample (0, 0, std::numeric_limits<float>::quiet_NaN());
                p.processBlock (buf, midi);
            }
            diag::ReportStore store (dir);
            store.recoverStaleClaims();
            expect (store.listPending().size() >= 1,
                    "anomalies with consent ON should queue an auto report");
            dir.deleteRecursively();
        }

        // A host that crashes never runs the destructor, so the report waits on disk
        // from the first bad block; teardown only refreshes its counts.
        beginTest ("the auto report is queued at the first bad block and updated at teardown");
        {
            auto dir = juce::File::createTempFile ("diagfirst");
            dir.deleteFile(); dir.createDirectory();
            FakeTransport tx; tx.succeed = false;
            {
                PluginProcessor p;
                p.initDiagnosticsForTesting (dir, tx);
                p.setBugReportsEnabled (true);
                p.prepareToPlay (48000.0, 64);
                juce::AudioBuffer<float> buf (2, 64); juce::MidiBuffer midi; buf.clear();

                p.pollDiagnostics();
                expectEquals (diag::ReportStore (dir).listPending().size(), 0,
                              "queued a report with nothing wrong");

                buf.setSample (0, 0, std::numeric_limits<float>::quiet_NaN());
                p.processBlock (buf, midi);
                p.pollDiagnostics();
                auto pending = diag::ReportStore (dir).listPending();
                expectEquals (pending.size(), 1, "no report after the first bad block");

                buf.clear();
                buf.setSample (0, 0, std::numeric_limits<float>::quiet_NaN());
                p.processBlock (buf, midi);
                p.pollDiagnostics();
                expectEquals (diag::ReportStore (dir).listPending().size(), 1,
                              "a second bad block queued a second report");
            }
            diag::ReportStore store (dir);
            store.recoverStaleClaims();
            auto pending = store.listPending();
            expectEquals (pending.size(), 1, "teardown queued another report instead of updating");
            bool ok = false;
            auto r = diag::Report::fromJson (pending[0].loadFileAsString(), ok);
            expect (ok, "auto report does not parse");
            expectEquals (r.trigger, juce::String ("auto"));
            expectEquals ((int) r.nonFiniteBlocks, 2, "teardown did not refresh the counts");
            dir.deleteRecursively();
        }

        beginTest ("consent OFF: the first bad block queues nothing");
        {
            auto dir = juce::File::createTempFile ("diagfirstoff");
            dir.deleteFile(); dir.createDirectory();
            FakeTransport tx; tx.succeed = false;
            {
                PluginProcessor p;
                p.initDiagnosticsForTesting (dir, tx);
                p.setBugReportsEnabled (false);
                p.prepareToPlay (48000.0, 64);
                juce::AudioBuffer<float> buf (2, 64); juce::MidiBuffer midi; buf.clear();
                buf.setSample (0, 0, std::numeric_limits<float>::quiet_NaN());
                p.processBlock (buf, midi);
                p.pollDiagnostics();
                expectEquals (diag::ReportStore (dir).listPending().size(), 0);
            }
            dir.deleteRecursively();
        }

        beginTest ("a blank user report is not queued");
        {
            auto dir = juce::File::createTempFile ("diagblank");
            dir.deleteFile(); dir.createDirectory();
            FakeTransport tx; tx.succeed = false;
            {
                PluginProcessor p;
                p.initDiagnosticsForTesting (dir, tx);
                auto f = p.submitUserReport ("  \n\t ");
                expect (f == juce::File(), "a blank report was queued");
                expect (p.userReportStatus (f) == PluginProcessor::UserReportStatus::notSaved);
            }
            expectEquals (diag::ReportStore (dir).listPending().size(), 0);
            dir.deleteRecursively();
        }

        // What the dialog shows after Send: the drain runs on a background thread,
        // so wait for it to leave "sending".
        const auto settle = [] (PluginProcessor& p, const juce::File& f)
        {
            auto status = p.userReportStatus (f);
            for (int i = 0; i < 500 && status == PluginProcessor::UserReportStatus::sending; ++i)
            {
                juce::Thread::sleep (10);
                status = p.userReportStatus (f);
            }
            return status;
        };

        beginTest ("a user report that reaches the server reads Sent");
        {
            auto dir = juce::File::createTempFile ("diagsent");
            dir.deleteFile(); dir.createDirectory();
            FakeTransport tx;
            {
                PluginProcessor p;
                p.initDiagnosticsForTesting (dir, tx);
                auto f = p.submitUserReport ("it hums");
                expect (f != juce::File(), "report not queued");
                expect (settle (p, f) == PluginProcessor::UserReportStatus::sent);
            }
            expectEquals (diag::ReportStore (dir).listPending().size(), 0);
            dir.deleteRecursively();
        }

        beginTest ("a user report that cannot be sent reads Saved and stays queued");
        {
            auto dir = juce::File::createTempFile ("diagsaved");
            dir.deleteFile(); dir.createDirectory();
            FakeTransport tx; tx.succeed = false;
            {
                PluginProcessor p;
                p.initDiagnosticsForTesting (dir, tx);
                auto f = p.submitUserReport ("it hums");
                expect (settle (p, f) == PluginProcessor::UserReportStatus::saved);
            }
            expectEquals (diag::ReportStore (dir).listPending().size(), 1);
            dir.deleteRecursively();
        }
    }
};

// Settings persistence — the on-disk half of the bug-reporting consent contract
// (RELEASE_CHECKLIST 6). The editor writes settings.xml; the processor reads its
// `bugReports` attribute back out of the same file to seed consent, so these are
// cross-component contracts, not editor-local details.
class SettingsPersistenceTest : public juce::UnitTest
{
public:
    SettingsPersistenceTest() : juce::UnitTest ("Settings Persistence", "StateIO") {}
    void runTest() override
    {
        beginTest ("editor and processor agree on the settings path");
        // Both sides derive this from diag::productDir(); if that ever forks
        // again, consent silently stops persisting and nothing else fails.
        expect (PluginEditor::getDataRoot() == diag::productDir(),
                "editor data root diverged from diag::productDir()");
        expect (PluginEditor::getSettingsFile() == diag::settingsFile(),
                "editor settings.xml path diverged from diag::settingsFile()");

        beginTest ("consent defaults ON (opt-out)");
        SettingsState fresh;
        expect (fresh.bugReportsEnabled, "bug reporting must default ON");

        auto file = juce::File::createTempFile ("settings_xml");
        file.deleteFile();

        beginTest ("all fields round-trip through the file");
        SettingsState saved;
        saved.oscilloscopeEnabled = false;
        saved.oscilloscopeStereo  = false;
        saved.tooltipsEnabled     = true;
        saved.windowScalePercent  = 90;
        saved.oversamplingMode    = 1;
        saved.scopeLength         = 1024;
        saved.bugReportsEnabled   = false;
        saved.scopeOverlayMode    = 2;
        saved.recallLastProfile   = false;
        saved.saveToFile (file);

        SettingsState loaded;
        loaded.loadFromFile (file);
        expect (loaded.oscilloscopeEnabled == saved.oscilloscopeEnabled, "oscilloscope lost");
        expect (loaded.oscilloscopeStereo  == saved.oscilloscopeStereo,  "stereo lost");
        expect (loaded.tooltipsEnabled     == saved.tooltipsEnabled,     "tooltips lost");
        expectEquals (loaded.windowScalePercent, saved.windowScalePercent);
        expectEquals (loaded.oversamplingMode,   saved.oversamplingMode);
        expectEquals (loaded.scopeLength,        saved.scopeLength);
        expectEquals (loaded.scopeOverlayMode,   saved.scopeOverlayMode);
        expect (! loaded.bugReportsEnabled, "revoked consent did not survive a reload");
        expect (! loaded.recallLastProfile, "Recall Profile off did not survive a reload");
        expect (SettingsState().recallLastProfile, "Recall Profile defaults on");

        beginTest ("saving keeps attributes written on their own");
        // lastProfile and profileImportFolder are written as profiles load, not
        // from SettingsState; an editor saving its settings must not drop them.
        {
            auto xml = juce::parseXML (file);
            xml->setAttribute ("lastProfile", "/profiles/amp.nam");
            xml->writeTo (file);
            saved.saveToFile (file);
            auto after = juce::parseXML (file);
            expectEquals (after->getStringAttribute ("lastProfile"), juce::String ("/profiles/amp.nam"));
            expect (! after->getBoolAttribute ("recallLastProfile", true), "And the processor sees the toggle");
        }

        beginTest ("processor reads the consent attribute the editor wrote");
        // Mirrors PluginProcessor's ctor exactly (parseXML + getBoolAttribute),
        // so a rename on either side fails here instead of in the field.
        {
            auto xml = juce::parseXML (file);
            expect (xml != nullptr, "settings.xml did not parse");
            expect (! xml->getBoolAttribute ("bugReports", true),
                    "processor cannot see the consent the editor saved");
        }

        beginTest ("a missing or corrupt file leaves defaults intact");
        {
            auto absent = juce::File::createTempFile ("settings_absent");
            absent.deleteFile();
            SettingsState s;
            s.loadFromFile (absent);
            expect (s.bugReportsEnabled && s.oscilloscopeEnabled,
                    "missing file should leave defaults untouched");

            auto junk = juce::File::createTempFile ("settings_junk");
            junk.replaceWithText ("<<< not xml");
            SettingsState s2;
            s2.loadFromFile (junk);
            expect (s2.bugReportsEnabled && s2.oscilloscopeEnabled,
                    "corrupt file should leave defaults untouched");
            junk.deleteFile();
        }

        beginTest ("legacy xyMorph flag migrates to the overlay mode");
        {
            juce::XmlElement legacy ("Settings");
            legacy.setAttribute ("xyMorph", true);      // pre-selector session
            legacy.writeTo (file);
            SettingsState s;
            s.loadFromFile (file);
            expectEquals (s.scopeOverlayMode, 1, "xyMorph=true should migrate to XY Morph (1)");

            legacy.setAttribute ("xyMorph", false);
            legacy.writeTo (file);
            SettingsState s2;
            s2.loadFromFile (file);
            expectEquals (s2.scopeOverlayMode, 0, "xyMorph=false should migrate to Off (0)");

            // An explicit mode always wins over the legacy flag.
            legacy.setAttribute ("xyMorph", true);
            legacy.setAttribute ("scopeOverlay", 2);
            legacy.writeTo (file);
            SettingsState s3;
            s3.loadFromFile (file);
            expectEquals (s3.scopeOverlayMode, 2, "explicit scopeOverlay should beat legacy xyMorph");
        }

        beginTest ("out-of-range overlay mode is clamped");
        {
            juce::XmlElement bad ("Settings");
            bad.setAttribute ("scopeOverlay", 7);
            bad.writeTo (file);
            SettingsState s;
            s.loadFromFile (file);
            expectEquals (s.scopeOverlayMode, 2, "overlay mode should clamp to the 0..2 range");

            bad.setAttribute ("scopeOverlay", -3);
            bad.writeTo (file);
            SettingsState s2;
            s2.loadFromFile (file);
            expectEquals (s2.scopeOverlayMode, 0, "negative overlay mode should clamp to 0");
        }

        file.deleteFile();
    }
};

// The island that runs a NAM model at its trained rate inside any host rate:
// delay, frequency response, anti-aliasing and block independence.
class ResamplingIslandTests : public juce::UnitTest
{
public:
    ResamplingIslandTests() : UnitTest("Resampling Island", TestCategories::DSP) {}
    void runTest() override;
};

// NAM profile (prototype): loading, the 1x switch, processing, the lock-free
// swap, session recall and failure handling. Uses NAM Core's example models.
class NamProfileTests : public juce::UnitTest
{
public:
    NamProfileTests() : UnitTest("NAM Profile", TestCategories::DSP) {}
    void runTest() override;
};

class ProfileLibraryTests : public juce::UnitTest
{
public:
    ProfileLibraryTests() : UnitTest("Profile Library", TestCategories::StateIO) {}
    void runTest() override;
};

class ProfileCardAnimationTests : public juce::UnitTest
{
public:
    ProfileCardAnimationTests() : UnitTest("Profile Card Animation", TestCategories::Parameters) {}
    void runTest() override;
};

class XYPadFeedbackTests : public juce::UnitTest
{
public:
    XYPadFeedbackTests() : UnitTest("XY Pad Feedback", TestCategories::Parameters) {}
    void runTest() override;
};

// Auto-gain holds the input's level: its reference is taken before the transient tamer.
class AutoGainLevelTests : public juce::UnitTest
{
public:
    AutoGainLevelTests() : UnitTest("Auto-Gain Level", TestCategories::DSP) {}
    void runTest() override;
};

// Every clip type's wet path keeps the input's polarity, so the dry paths it is summed
// with (global Mix, Distortion Mix, Sub Guard's clean low band) add to it, not cancel it.
class ClipPolarityTests : public juce::UnitTest
{
public:
    ClipPolarityTests() : UnitTest("Clip Polarity", TestCategories::DSP) {}
    void runTest() override;
};

/** DriveTaper.h: Distortion Amount's normal-mode taper, fade-in, voicing and migration. */
class DriveTaperTests : public juce::UnitTest
{
public:
    DriveTaperTests() : UnitTest("Drive Taper", TestCategories::DSP) {}
    void runTest() override;
};

/** applyStudioDistortion's gentle voicing: Tube, Diode and Bit Crusher curves that follow the knob. */
class GentleCurveTests : public juce::UnitTest
{
public:
    GentleCurveTests() : UnitTest("Gentle Curves", TestCategories::DSP) {}
    void runTest() override;
};

/** Distortion Amount in the processor, normal mode: clean at the bottom, a gentle build-up
    to today's 100%, no cliff, and old sessions and presets keeping their drive. */
class GentleDriveTests : public juce::UnitTest
{
public:
    GentleDriveTests() : UnitTest("Gentle Drive", TestCategories::DSP) {}
    void runTest() override;
};

// DistortionMeasure's analysis (Source/Tools/Measure.h): the bin split on known signals.
class MeasureAnalysisTests : public juce::UnitTest
{
public:
    MeasureAnalysisTests() : UnitTest("Measure Analysis", TestCategories::DSP) {}
    void runTest() override;
};

// Randomize: the roll (locks, ranges, engines), EQ shapes, Mutate and the history.
class RandomizeTests : public juce::UnitTest
{
public:
    RandomizeTests() : UnitTest("Randomize", TestCategories::Parameters) {}
    void runTest() override;
};

// Force static test registration
inline void registerAllTests()
{
    static bool registered = false;
    if (registered) return;
    registered = true;

    // Start with sanity test to verify framework works
    static SanityTests sanityTests;

    // Minimal processor test to verify basic PluginProcessor functionality
    static MinimalProcessorTest minimalProcessorTest;
    static CyclingComboBoxTests cyclingComboBoxTests;

    // Working tests
    static DryWetAlignmentTests dryWetAlignmentTests;
    static DistortionDSPTests distortionDSPTests;
    static CompressionDSPTests compressionDSPTests;
    static PreCompressionTests preCompressionTests;
    static CleanBoostTests cleanBoostTests;
    static HarmonicDensityTests harmonicDensityTests;
    static OutputLimiterTests outputLimiterTests;
    static LFOTests lfoTests;
    static LFODestinationTests lfoDestinationTests;
    static LFOBpmSyncTests lfoBpmSyncTests;
    static ProcessBlockTests processBlockTests;
    static ParameterTests parameterTests;
    static SampleRateTests sampleRateTests;
    static ThreadSafetyTests threadSafetyTests;
    static RTAllocationGuardTest rtAllocationGuardTest;
    static RTBufferPreallocTest rtBufferPreallocTest;
    static RTCleanPreHighPassTest rtCleanPreHighPassTest;
    static RTCleanSubGuardTest rtCleanSubGuardTest;
    static SubGuardCrossoverFlatnessTest subGuardCrossoverFlatnessTest;
    static SubGuardSweepTest subGuardSweepTest;
    static SubGuardSplitterTest subGuardSplitterTest;
    static RTCleanOversamplingTest rtCleanOversamplingTest;
    static RTCleanToneSweepTest rtCleanToneSweepTest;
    static RTCleanSampleRateDriftTest rtCleanSampleRateDriftTest;
    static LinearPhaseDryTest linearPhaseDryTest;
    static CoefficientPropagationTest coefficientPropagationTest;
    static FastMathAccuracyTest fastMathAccuracyTest;
    static GraphicEqTests graphicEqTests;
    static ProcessBlockDecompTest processBlockDecompTest;
    static StateIOTests stateIOTests;
    static FactoryPresetTests factoryPresetTests;
    static GoldenAudioTests goldenAudioTests;
    static NormalizationTests normalizationTests;
    static StatefulDistortionTests statefulDistortionTests;
    static SubGuardFlatnessTest subGuardFlatnessTest;
    static SubGuardBehaviourTests subGuardBehaviourTests;
    static SubGuardStateLoadTest subGuardStateLoadTest;
    static InputFilterModeTest inputFilterModeTest;
    static ShapeFilterTests shapeFilterTests;
    static ShapeProcessorTests shapeProcessorTests;
    static LegacyFilterSwitchTests legacyFilterSwitchTests;
    static DiagReportJsonTest diagReportJsonTest;
    static DiagReportStoreTest diagReportStoreTest;
    static DiagSinkComposerTest diagSinkComposerTest;
    static DiagSenderTest diagSenderTest;
    static DiagPingSenderTest diagPingSenderTest;
    static DiagProcessorTest diagProcessorTest;
    static SettingsPersistenceTest settingsPersistenceTest;
    static ResamplingIslandTests resamplingIslandTests;
    static NamProfileTests namProfileTests;
    static ProfileLibraryTests profileLibraryTests;
    static ProfileCardAnimationTests profileCardAnimationTests;
    static XYPadFeedbackTests xyPadFeedbackTests;
    static RandomizeTests randomizeTests;
    static MeasureAnalysisTests measureAnalysisTests;
    static AutoGainLevelTests autoGainLevelTests;
    static ClipPolarityTests clipPolarityTests;
    static DriveTaperTests driveTaperTests;
    static GentleCurveTests gentleCurveTests;
    static GentleDriveTests gentleDriveTests;
}

#endif // JUCE_DEBUG
