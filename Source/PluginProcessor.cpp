/*
  ==============================================================================

    This file contains the basic framework code for a JUCE plugin processor.

  ==============================================================================
*/

#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "RTAllocationGuard.h"
#include "FastMath.h"
#include "FilterCoeffs.h"
#include "LegacyInputFilter.h"
#include "Diagnostics/AppPaths.h"
#include "Diagnostics/ReportComposer.h"
#include "Diagnostics/ReportEndpoint.h"
#include "Diagnostics/PingEndpoint.h"
#include <memory>

namespace
{

// Per-sample LA-2A compressor character: apply the optical-cell gain, blend in
// tube even-harmonic saturation, add makeup gain, then conditionally soft-clip.
// Shared by the base-rate (applyLA2ACompression) and oversampled-domain (applyLA2A)
// compressor loops so the two paths cannot drift. RT-safe: no allocation, all noexcept.
inline float applyCompressorCharacter(float sampleValue,
                                      const float compGain,
                                      const float makeupGain) noexcept
{
    // Optical-cell gain reduction
    sampleValue *= compGain;

    // Tube harmonic generation (subtle even-harmonic warmth)
    const float tubeInput      = sampleValue * DSPConstants::COMP_TUBE_DRIVE;
    const float tubeSaturation = FastMath::tanh(tubeInput);
    sampleValue = sampleValue * (1.0f - DSPConstants::COMP_TUBE_BLEND)
                + tubeSaturation * DSPConstants::COMP_TUBE_BLEND;

    // Makeup gain
    sampleValue *= makeupGain;

    // Conditional soft clip (transparent below threshold, prevents overs above)
    const float absSample = std::abs(sampleValue);
    if (absSample > DSPConstants::COMP_SOFT_CLIP_THRESHOLD)
    {
        const float sign   = (sampleValue > 0.0f) ? 1.0f : -1.0f;
        const float excess = absSample - DSPConstants::COMP_SOFT_CLIP_THRESHOLD;
        sampleValue = sign * (DSPConstants::COMP_SOFT_CLIP_THRESHOLD
                    + FastMath::tanh(excess * 4.0f) * DSPConstants::COMP_SOFT_CLIP_HEADROOM);
    }

    return sampleValue;
}

}

// Include test header in debug builds (tests run from separate test runner)
#if JUCE_DEBUG
#include "Tests/DistortionTests.h"
#endif

namespace
{
    // Fires once, then stops itself, then runs the action. Used for the deferred,
    // scan-safe launch drain (a separate timer from the processor's inherited juce::Timer).
    struct OneShotDrainTimer : juce::Timer
    {
        std::function<void()> action;
        void timerCallback() override { stopTimer(); if (action) action(); }
    };

    using IntegerDelay = juce::dsp::DelayLine<float, juce::dsp::DelayLineInterpolationTypes::None>;

    // Sizes a pure integer delay. Message thread: it allocates.
    void prepareDelay(IntegerDelay& line, const juce::dsp::ProcessSpec& spec, int delaySamples)
    {
        line.prepare(spec);
        line.setMaximumDelayInSamples(juce::jmax(1, delaySamples));
        line.setDelay(static_cast<float>(delaySamples));
        line.reset();
    }

    // Length of a profile crossfade (a swap, or channel 1 joining or leaving) at this rate.
    int profileCrossfadeSamples(double sampleRate) noexcept
    {
        return juce::jmax(1, static_cast<int>(std::lround(DSPConstants::PROFILE_CROSSFADE_TIME_S * sampleRate)));
    }

    // Delays each channel in place by the line's delay. Audio thread: no allocation.
    void delayInPlace(IntegerDelay& line, float* const* channels, int numChannels, int numSamples) noexcept
    {
        for (int ch = 0; ch < numChannels; ++ch)
            for (int i = 0; i < numSamples; ++i)
            {
                line.pushSample(ch, channels[ch][i]);
                channels[ch][i] = line.popSample(ch);
            }
    }
}

//==============================================================================
PluginProcessor::PluginProcessor()
    : AudioProcessor(BusesProperties()
#if ! JucePlugin_IsMidiEffect
#if ! JucePlugin_IsSynth
        .withInput("Input", juce::AudioChannelSet::stereo(), true)
#endif
        .withOutput("Output", juce::AudioChannelSet::stereo(), true)
#endif
    ), parameters(*this, nullptr, "Parameters", createParameterLayout()),
    scopeFifo(DSPConstants::SCOPE_BUFFER_SIZE)
{
    // Initialize Parameter Pointer in Constructor

    inputGainParam = parameters.getRawParameterValue("inputGain");
    outputGainParam = parameters.getRawParameterValue("outputGain");
    distortionAmountParam = parameters.getRawParameterValue("distortionAmount");
    highPassFreqParam = parameters.getRawParameterValue("highPassFreq");
    filterModeParam = parameters.getRawParameterValue("filterMode");
    legacyFilterParam = parameters.getRawParameterValue("legacyFilter");
    shapeParam = parameters.getRawParameterValue("shape");
    subGuardFreqParam = parameters.getRawParameterValue("subGuardFreq");
    clipTypeParam = parameters.getRawParameterValue("clipType");
    lfoRateParam = parameters.getRawParameterValue("lfoRate");
    lfoDepthParam = parameters.getRawParameterValue("lfoDepth");
    lfoWaveformParam = parameters.getRawParameterValue("lfoWaveform");
    lfoEnabledParam = parameters.getRawParameterValue("lfoEnabled");
    lfoDestinationParam = parameters.getRawParameterValue("lfoDestination");
    lfoBpmSyncParam = parameters.getRawParameterValue("lfoBpmSync");
    lfoBpmDivisionParam = parameters.getRawParameterValue("lfoBpmDivision");
    lfoInvertParam = parameters.getRawParameterValue("lfoInvert");
    waveshaperMixParam = parameters.getRawParameterValue("waveshaperMix");
    compPeakReductionParam = parameters.getRawParameterValue("compPeakReduction");
    compMakeupGainParam = parameters.getRawParameterValue("compMakeupGain");
    compRatioParam = parameters.getRawParameterValue("compRatio");
    compEnabledParam = parameters.getRawParameterValue("compEnabled");
    autoGainEnabledParam = parameters.getRawParameterValue("autoGainEnabled");
    extremeEnabledParam = parameters.getRawParameterValue("extremeEnabled");
    globalMixParam = parameters.getRawParameterValue("globalMix");
    distMixParam = parameters.getRawParameterValue("distMix");
    toneParam = parameters.getRawParameterValue("tone");
    waveshaperCleanParam = parameters.getRawParameterValue("waveshaperClean");
    linearPhaseDryParam = parameters.getRawParameterValue("linearPhaseDry");
    monoInputParam = parameters.getRawParameterValue("monoInput");
    cleanBoostParam = parameters.getRawParameterValue("cleanBoost");
    for (int i = 0; i < DSPConstants::EQ_NUM_BANDS; ++i)
        eqBandParam[i] = parameters.getRawParameterValue(eqBandParamId(i));
    eqEnabledParam = parameters.getRawParameterValue("eqEnabled");
    // Verify all parameters were found
    jassert(inputGainParam && outputGainParam && distortionAmountParam
        && highPassFreqParam && filterModeParam && legacyFilterParam && shapeParam && subGuardFreqParam && clipTypeParam
        && lfoRateParam && lfoDepthParam && lfoWaveformParam && lfoEnabledParam && lfoDestinationParam
        && lfoBpmSyncParam && lfoBpmDivisionParam && lfoInvertParam && waveshaperMixParam
        && compPeakReductionParam && compMakeupGainParam && compRatioParam && compEnabledParam
        && autoGainEnabledParam && extremeEnabledParam && globalMixParam
        && distMixParam && toneParam && waveshaperCleanParam && linearPhaseDryParam && cleanBoostParam);
    jassert(eqBandParam[0] && eqBandParam[DSPConstants::EQ_NUM_BANDS - 1] && eqEnabledParam);

    // Initialize SmoothedValues with default sample rate to prevent assertions
    // They will be properly re-initialized in prepareToPlay() with actual sample rate
    const double defaultSampleRate = 44100.0;
    smoothedOutputGain.reset(defaultSampleRate, DSPConstants::GAIN_SMOOTH_TIME_S);
    smoothedOutputGain.setCurrentAndTargetValue(1.0f);
    smoothedGlobalMix.reset(defaultSampleRate, 0.02);
    smoothedGlobalMix.setCurrentAndTargetValue(1.0f);
    smoothedBoostDepth.reset(defaultSampleRate, DSPConstants::CLEAN_BOOST_SMOOTH_TIME_S);
    smoothedBoostDepth.setCurrentAndTargetValue(0.0f);

    // Rebuild the oversampler whenever linearPhaseDry changes from ANY source
    // (host automation, preset load, or the UI toggle), independent of whether
    // the editor is open. Without this, the parameter is host-automatable but
    // only takes effect on a manual editor click.
    parameters.addParameterListener("linearPhaseDry", this);

    // Poll for deferred oversampler rebuilds requested from the audio thread.
    // 50 ms is imperceptible for a quality toggle and costs a near-free atomic
    // load per tick. Auto-stops on destruction; only fires when a message loop
    // is running (plugin host / standalone), so headless unit tests are unaffected.

    // Bug reporting (USE-53). Gated out of unit-test builds so construction does no
    // appdata I/O and starts no drain; tests opt in via initDiagnosticsForTesting().
   #if ! (defined (DISTORTION_UNIT_TEST) && DISTORTION_UNIT_TEST)
    profileLibraryRoot = ProfileLibrary::defaultRoot();
    profileCacheRoot = diag::profileCacheDir();

    // Copy the profiles that ship in the bundle into the library (once each, so a
    // deleted one stays deleted). Real wrappers only: the console tools have no bundle.
    if (wrapperType != wrapperType_Undefined)
        ProfileLibrary (profileLibraryRoot).seedFactory (ProfileLibrary::bundledFactoryRoot());

    bool recallLastProfile = true;
    juce::String lastProfile;
    if (auto xml = juce::parseXML (diag::settingsFile()))
    {
        bugReportsEnabled.store (xml->getBoolAttribute ("bugReports", true));
        linkedProfileFolders = ProfileLibrary::parseFolderList (xml->getStringAttribute ("profileFolders"));
        recallLastProfile = xml->getBoolAttribute ("recallLastProfile", true);
        lastProfile = xml->getStringAttribute ("lastProfile");
    }

    // The last profile chosen, or on a fresh install (no settings file, or none
    // chosen yet) the default factory profile, so a new user hears one straight
    // away. Never in the console tools (no wrapper): renders and soaks must not
    // depend on what this machine last loaded.
    if (wrapperType != wrapperType_Undefined)
        startupProfile = ProfileLibrary::startupProfile (recallLastProfile, lastProfile,
                                                         ProfileLibrary (profileLibraryRoot).defaultProfile());

    installId = diag::ReportComposer::loadOrCreateInstallId (diag::installIdFile());
    buildReportPipeline (diag::reportsDir(), defaultTransport);

    // Launch ping (USE-53 companion): anonymous install/version/OS/host, at most once
    // per install per day. Shares the bug-report consent toggle -- there is no separate
    // setting, so disabling bug reports also stops this.
    pingSender = std::make_unique<diag::PingSender> (defaultTransport, diag::pingEndpoint(), diag::lastPingFile());
    if (bugReportsEnabled.load())
        pingSender->requestSend (diag::Ping::compose (wrapperType, installId));

    // Deferred, scan-safe launch drain: a plugin-scan construct/destroy storm never
    // survives the delay, so this only fires in a real session.
    // Safety: this ctor and ~PluginProcessor both run on the message thread (JUCE
    // contract), so the lambda cannot fire concurrently with teardown's stopTimer().
    auto t = std::make_unique<OneShotDrainTimer>();
    // Pass current consent: opted-out 'auto' reports are purged (not sent) at drain;
    // queued 'user' reports always send.
    t->action = [this] { if (reportSender != nullptr) reportSender->requestDrain (bugReportsEnabled.load()); };
    t->startTimer (4000);
    drainTimer = std::move (t);
   #endif

    startTimer(DSPConstants::PROFILE_TIMER_MS);
}

PluginProcessor::~PluginProcessor()
{
    stopTimer();
    if (drainTimer != nullptr)
        drainTimer->stopTimer();
    reportSender.reset();   // joins the background thread (bounded), so no drain holds the report below
    // Refresh this session's auto report with the final counts (consent re-checked here):
    // update the one pollDiagnostics() queued, or queue it now if the timer never ran.
    // An update that fails means a drain already took it; it is not queued twice.
    if (bugReportsEnabled.load() && reportStore != nullptr && sink.hasAnomalies())
    {
        const juce::ScopedLock sl (autoReportLock);
        if (autoReportFile == juce::File())
            enqueueAndComposeReport ("auto", {});
        else
            reportStore->update (autoReportFile, composeReport ("auto", {}));
    }
    pingSender.reset();     // joins the background thread (bounded)
    parameters.removeParameterListener("linearPhaseDry", this);

    // No loader may stage once the slots below are freed.
    if (profileLoader != nullptr)
        profileLoader->removeAllJobs(true, 10000);
    delete stagedProfile.exchange(nullptr);
    delete pendingProfile.exchange(nullptr);
    delete retiredProfile.exchange(nullptr);
    delete incomingProfile;
    incomingProfile = nullptr;
    delete activeProfile;
    activeProfile = nullptr;
    delete parkedProfile;
    parkedProfile = nullptr;
}

//==============================================================================
// Bug Reporting (USE-53)
//==============================================================================

void PluginProcessor::buildReportPipeline (const juce::File& dir, diag::ITransport& transport)
{
    reportStore  = std::make_unique<diag::ReportStore> (dir);
    reportSender = std::make_unique<diag::ReportSender> (*reportStore, transport, diag::reportEndpoint());
}

diag::Report PluginProcessor::composeReport (const juce::String& trigger, const juce::String& message) const
{
    return diag::ReportComposer::compose (trigger, message, sink.snapshot(),
                                          getSampleRate(), getBlockSize(),
                                          wrapperType, installId);
}

juce::File PluginProcessor::enqueueAndComposeReport (const juce::String& trigger, const juce::String& message)
{
    if (reportStore == nullptr)
        return {};
    return reportStore->enqueue (composeReport (trigger, message));
}

juce::File PluginProcessor::submitUserReport (const juce::String& message)
{
    if (reportStore == nullptr || message.trim().isEmpty())
        return {};
    auto queued = enqueueAndComposeReport ("user", message.trim());   // user reports always send (consent at submit)
    if (queued != juce::File() && reportSender != nullptr)
        reportSender->requestDrain (bugReportsEnabled.load());   // best-effort immediate flush
    return queued;
}

PluginProcessor::UserReportStatus PluginProcessor::userReportStatus (const juce::File& report) const
{
    if (report == juce::File())
        return UserReportStatus::notSaved;
    const bool queued = report.existsAsFile() || report.withFileExtension (".sending").existsAsFile();
    if (! queued)
        return UserReportStatus::sent;
    return reportSender != nullptr && reportSender->isDraining() ? UserReportStatus::sending
                                                                 : UserReportStatus::saved;
}

void PluginProcessor::pollDiagnostics()
{
    if (! bugReportsEnabled.load() || reportStore == nullptr || ! sink.hasAnomalies())
        return;
    const juce::ScopedLock sl (autoReportLock);
    if (autoReportTried)
        return;   // once a session: a failed write is retried at teardown, not every tick
    autoReportTried = true;
    autoReportFile = enqueueAndComposeReport ("auto", {});
}

void PluginProcessor::initDiagnosticsForTesting (const juce::File& dir, diag::ITransport& transport)
{
    if (drainTimer != nullptr)
        drainTimer->stopTimer();
    installId = "test-install";
    buildReportPipeline (dir, transport);
}

//==============================================================================
// Studio Distortion DSP Helper Methods
//==============================================================================

float PluginProcessor::applyStudioDistortion(float x, float gain, float drive, int clipType, float harmonicScale, int channel,
                                             const DriveTaper::Voicing& voicing)
{
    x = x * gain;
    float y = 0.0f;

    switch (clipType)
    {
    case 0:  // BRUTAL FUZZ - Aggressive hard clipping with analog noise
    {
        // Heavy drive for maximum grit
        y = x * drive * 2.25f;

        // Hard clip with brutal threshold
        const float threshold = 0.3f;  // Very low threshold for aggressive clipping
        if (y > threshold)
            y = threshold + FastMath::atan((y - threshold) * 2.0f) * 0.2f;
        else if (y < -threshold)
            y = -threshold + FastMath::atan((y + threshold) * 2.0f) * 0.2f;

        // Add input-dependent analog noise (silent on silence, warm with signal)
        // Scaled with a drive below unity too, so the makeup after the clip
        // (DriveTaper::makeup) does not lift the noise along with the signal.
        float noiseAmount = std::min(std::abs(x) * 0.01f, 0.002f) * std::min(drive, 1.0f);
        y += distortionRandom.nextFloat() * noiseAmount - (noiseAmount * 0.5f);

        // Final saturation
        y = FastMath::tanh(y * 1.8f);
        break;
    }
    case 1:  // TUBE OVERDRIVE - Asymmetric tube saturation with harmonics
    {
        // Tube-style asymmetric clipping (positive clips harder)
        y = x * drive * 1.4f;

        // Stateful cathode bias envelope: sustained signal shifts positive clip threshold down
        // Simulates cathode capacitor charging under sustained signal
        const int tubeCh = (channel >= 0 && channel < 2) ? channel : 0;
        const float tubeInputLevel = std::abs(y);
        if (tubeInputLevel > tubeBiasEnvelope[tubeCh])
            tubeBiasEnvelope[tubeCh] = tubeBiasAttackCoeff * tubeBiasEnvelope[tubeCh]
                                     + (1.0f - tubeBiasAttackCoeff) * tubeInputLevel;
        else
            tubeBiasEnvelope[tubeCh] = tubeBiasReleaseCoeff * tubeBiasEnvelope[tubeCh]
                                     + (1.0f - tubeBiasReleaseCoeff) * tubeInputLevel;

        // Modulate positive clipping threshold: 0.85 (cold) → 0.70 (hot)
        const float biasShift = juce::jlimit(0.0f, 1.0f, tubeBiasEnvelope[tubeCh]) * DSPConstants::TUBE_BIAS_MOD_DEPTH;
        const float posClipThreshold = 0.85f - biasShift;

        // Asymmetric waveshaping (vintage tube behavior)
        if (y > 0.0f)
        {
            // Positive: harder clipping with even harmonics (threshold modulated by bias)
            y = FastMath::tanh(y * 1.6f) * posClipThreshold;
            y += (0.15f * harmonicScale) * y * y;  // 2nd harmonic (sub-linear scaled)
        }
        else
        {
            // Negative: softer clipping with odd harmonics. Gentle: the same slope at zero
            // as the positive half (1.6 x threshold), so the asymmetry, and the 2nd
            // harmonic, grows with level instead of a fixed 4.9% at any level. In between
            // (EXTREME toggling) the two blend.
            const float g = voicing.gentle;
            const float gentleHalf = g > 0.0f ? FastMath::tanh(y * 1.6f * posClipThreshold / 0.9f) * 0.9f : 0.0f;
            const float todayHalf  = g < 1.0f ? FastMath::tanh(y * 1.2f) * 0.9f : 0.0f;
            y = g >= 1.0f ? gentleHalf : g <= 0.0f ? todayHalf : todayHalf + g * (gentleHalf - todayHalf);
            y += (0.08f * harmonicScale) * y * y * y;  // 3rd harmonic (sub-linear scaled)
        }

        // Add subtle warmth (also scaled to prevent harshness at high levels)
        y = y + (0.05f * harmonicScale) * std::sin(y * juce::MathConstants<float>::pi);
        break;
    }
    case 2:  // BIT CRUSHER - Digital destruction with sample rate reduction
    {
        // Extreme bit reduction for digital grit
        // 32 steps (6-bit depth) today; in normal mode the knob sets it (DriveTaper::bitCrushSteps).
        const float maxValue = voicing.bitSteps;

        y = x * drive * 1.6f;

        // Bit crushing (truncate-toward-zero to avoid the DC offset that std::floor introduces)
        y = (float)(int)(y * maxValue) / maxValue;

        // Add aliasing character
        y = FastMath::tanh(y * 2.5f);

        // Hard clip for extra grit
        y = juce::jlimit(-0.95f, 0.95f, y);
        break;
    }
    case 3:  // TAPE SATURATION - Analog tape with hysteresis
    {
        // Tape-style soft saturation with magnetic hysteresis simulation
        y = x * drive * 1.25f;

        // Stateful magnetic hysteresis envelope: sustained signal stiffens compression
        // Simulates magnetic particle saturation under sustained signal
        const int tapeCh = (channel >= 0 && channel < 2) ? channel : 0;
        const float tapeInputLevel = std::abs(y);
        if (tapeInputLevel > tapeSaturationEnvelope[tapeCh])
            tapeSaturationEnvelope[tapeCh] = tapeHysteresisAttackCoeff * tapeSaturationEnvelope[tapeCh]
                                           + (1.0f - tapeHysteresisAttackCoeff) * tapeInputLevel;
        else
            tapeSaturationEnvelope[tapeCh] = tapeHysteresisReleaseCoeff * tapeSaturationEnvelope[tapeCh]
                                           + (1.0f - tapeHysteresisReleaseCoeff) * tapeInputLevel;

        // Modulate compression knee: 0.7 (cold/loose) → 0.5 (hot/stiff)
        const float hysteresisShift = juce::jlimit(0.0f, 1.0f, tapeSaturationEnvelope[tapeCh]) * DSPConstants::TAPE_HYSTERESIS_MOD_DEPTH;
        const float tapeKnee = 0.7f - hysteresisShift;  // Lower knee = earlier compression onset

        // Tape compression curve (progressive, with modulated knee)
        const float abs_y = std::abs(y);
        const float sign = (y > 0.0f) ? 1.0f : -1.0f;

        if (abs_y < tapeKnee * 0.57f)  // Scale quiet region proportionally
            y = y * 1.05f;  // Slight boost in quiet regions
        else if (abs_y < 1.0f)
            y = sign * (tapeKnee * 0.57f * 1.05f + (abs_y - tapeKnee * 0.57f) * tapeKnee);
        else
            y = sign * (tapeKnee * 0.57f * 1.05f + (1.0f - tapeKnee * 0.57f) * tapeKnee
                + FastMath::tanh((abs_y - 1.0f) * 2.0f) * 0.15f);

        // Add tape warmth (subtle even harmonics, sub-linear scaled)
        y += (0.12f * harmonicScale) * y * y * sign;

        // Final soft saturation
        y = FastMath::tanh(y * 1.3f) * 0.92f;
        break;
    }
    case 4:  // TRANSFORMER SATURATION - Heavy harmonic distortion
    {
        // Transformer-style saturation with rich harmonics
        y = x * drive * 1.5f;

        // Multi-stage waveshaping for complex harmonics
        y = FastMath::tanh(y * 1.5f);

        // Add rich harmonic content (all coefficients sub-linear scaled)
        const float fundamental = y;
        const float harmonic2 = (0.25f * harmonicScale) * fundamental * fundamental * (fundamental > 0.0f ? 1.0f : -1.0f);
        const float harmonic3 = (0.15f * harmonicScale) * fundamental * fundamental * fundamental;
        const float harmonic5 = (0.08f * harmonicScale) * fundamental * fundamental * fundamental * fundamental * fundamental;

        y = fundamental + harmonic2 + harmonic3 + harmonic5;

        // Final limiting
        y = FastMath::tanh(y * 1.4f) * 0.88f;
        break;
    }
    case 5:  // DIODE CLIPPER - Asymmetric diode clipping with grit
    {
        // Asymmetric diode-style clipping (forward/reverse bias difference)
        y = x * drive * 1.9f;

        // Asymmetric clipping (simulating diode forward voltage)
        if (y > 0.5f)
        {
            // Forward bias: hard clip at ~0.7V
            y = 0.5f + FastMath::atan((y - 0.5f) * 4.0f) * 0.15f;
        }
        else if (y < -0.6f)
        {
            // Reverse bias: slightly different threshold
            y = -0.6f + FastMath::atan((y + 0.6f) * 3.5f) * 0.2f;
        }

        // Add crossover distortion character. Gentle: a continuous dead zone, its depth
        // following the knob, so quiet signals no longer distort most. Today's: a step at
        // |y| = 0.05. In between (EXTREME toggling) the two blend.
        const float g = voicing.gentle;
        const float dz = DSPConstants::DIODE_DEAD_ZONE;
        const float d  = voicing.diodeDepth;
        const float gentleZone = std::abs(y) < dz ? y * (1.0f - d) : y - std::copysign(dz, y) * d;
        const float todayZone  = std::abs(y) < 0.05f ? y * 0.7f : y;
        y = g >= 1.0f ? gentleZone : g <= 0.0f ? todayZone : todayZone + g * (gentleZone - todayZone);

        // Final saturation
        y = FastMath::tanh(y * 2.2f) * 0.9f;
        break;
    }
    case 6:  // DECIMATOR - Extreme digital destruction
    {
        // Brutal digital destruction with severe aliasing
        y = x * drive * 2.5f;

        // Sample & hold for brutal aliasing
        const float foldback = 4.0f;
        y = std::fmod(y + 2.0f, 2.0f * foldback) - foldback;

        // Hard clip with fold-back (clamped to 16 iterations to prevent infinite loops)
        for (int i = 0; i < 16 && y > 1.0f; ++i) y = 2.0f - y;
        for (int i = 0; i < 16 && y < -1.0f; ++i) y = -2.0f - y;

        // Add harmonic distortion
        y = FastMath::tanh(y * 2.8f);

        // Brutal final limiting
        y = juce::jlimit(-0.9f, 0.9f, y);

        // The wrap above is offset by 2, not by the foldback, so inside the fold range
        // the curve comes out inverted (a small y maps to -y). Flip it back: on its own
        // the sign is inaudible, but the dry paths summed with the wet one (global Mix,
        // Distortion Mix, Sub Guard's clean low band) cancelled it: -16 dB at Mix 50%,
        // up to -69 dB at the Sub Guard crossover (ClipPolarityTests).
        y = -y;
        break;
    }
    default:  // Fallback: simple tanh
        y = FastMath::tanh(x * drive) * 0.95f;
        break;
    }

    // Normalize output levels across clip types (prevents volume jumps when switching)
    constexpr float normGains[] = {
        DSPConstants::CLIP_NORM_BRUTAL_FUZZ,       // 0
        DSPConstants::CLIP_NORM_TUBE_OVERDRIVE,    // 1
        DSPConstants::CLIP_NORM_BIT_CRUSHER,       // 2
        DSPConstants::CLIP_NORM_TAPE_SATURATION,   // 3
        DSPConstants::CLIP_NORM_TRANSFORMER,       // 4
        DSPConstants::CLIP_NORM_DIODE_CLIPPER,     // 5
        DSPConstants::CLIP_NORM_DECIMATOR          // 6
    };
    if (clipType >= 0 && clipType < 7)
        y *= normGains[clipType];

    return y;
}

//==============================================================================
// LFO Waveform Generator
// Generates different waveform shapes from 0-1 phase input
// Returns values in -1 to +1 range for modulation
//==============================================================================
float PluginProcessor::generateLFOWaveform(float phase, int waveformType)
{
    float value = 0.0f;

    switch (waveformType)
    {
    case 0:  // Sine wave
        value = std::sin(phase * 2.0f * juce::MathConstants<float>::pi);
        break;

    case 1:  // Triangle wave
        if (phase < 0.25f)
            value = phase * 4.0f;  // Rising 0 to 1
        else if (phase < 0.75f)
            value = 2.0f - (phase * 4.0f);  // Falling 1 to -1
        else
            value = -4.0f + (phase * 4.0f);  // Rising -1 to 0
        break;

    case 2:  // Square wave
        value = (phase < 0.5f) ? 1.0f : -1.0f;
        break;

    case 3:  // Sawtooth wave (rising)
        value = (phase * 2.0f) - 1.0f;  // Linear ramp from -1 to +1
        break;

    case 4:  // Random (sample & hold)
    {
        // Detect phase reset (when phase wraps from ~1 to ~0)
        // Using instance member variables instead of static to support multi-instance
        if (phase < lfoLastPhase)
        {
            lfoRandomValue = distortionRandom.nextFloat() * 2.0f - 1.0f;  // -1 to +1
        }
        lfoLastPhase = phase;
        value = lfoRandomValue;
        break;
    }
    default:  // Fallback to sine
        value = std::sin(phase * 2.0f * juce::MathConstants<float>::pi);
        break;
    }

    return value;
}

//==============================================================================
// Update all sample-rate-dependent coefficients
// This should be called whenever sample rate changes
// Ensures accurate time constants at any sample rate: 44.1, 48, 88.2, 96, 176.4, 192 kHz
//==============================================================================
void PluginProcessor::updateSampleRateDependentCoefficients(double sampleRate)
{
    // SAFETY: Validate sample rate to prevent NaN in coefficient calculation
    // Valid audio sample rates are typically 8kHz to 384kHz
    if (sampleRate < 1000.0 || sampleRate > 500000.0 || std::isnan(sampleRate) || std::isinf(sampleRate))
    {
        sampleRate = 44100.0;  // Safe fallback
    }

    // Calculate sample-rate-dependent compression coefficients
    // Formula: coeff = exp(-1.0 / (timeConstant * sampleRate))
    // These work at normal sample rate (after downsampling)
    compAttackCoeff = std::exp(-1.0f / (DSPConstants::COMP_ATTACK_TIME_S * static_cast<float>(sampleRate)));
    compReleaseCoeff = std::exp(-1.0f / (DSPConstants::COMP_RELEASE_TIME_S * static_cast<float>(sampleRate)));
    compRmsHistoryCoeff = std::exp(-1.0f / (DSPConstants::COMP_RMS_HISTORY_TIME_S * static_cast<float>(sampleRate)));

    // SAFETY: Validate calculated coefficients (should always be between 0 and 1)
    if (std::isnan(compAttackCoeff) || compAttackCoeff < 0.0f || compAttackCoeff > 1.0f)
    {
        compAttackCoeff = 0.9995f;
    }
    if (std::isnan(compReleaseCoeff) || compReleaseCoeff < 0.0f || compReleaseCoeff > 1.0f)
    {
        compReleaseCoeff = 0.99995f;
    }
    if (std::isnan(compRmsHistoryCoeff) || compRmsHistoryCoeff < 0.0f || compRmsHistoryCoeff > 1.0f)
    {
        compRmsHistoryCoeff = 0.99f;
    }

    // Output limiter coefficients (normal sample rate, not oversampled)
    outputLimiterAttackCoeff = std::exp(-1.0f / (DSPConstants::OUTPUT_LIMITER_ATTACK_TIME_S * static_cast<float>(sampleRate)));
    outputLimiterReleaseCoeff = std::exp(-1.0f / (DSPConstants::OUTPUT_LIMITER_RELEASE_TIME_S * static_cast<float>(sampleRate)));

    // SAFETY: Validate output limiter coefficients
    if (std::isnan(outputLimiterAttackCoeff) || outputLimiterAttackCoeff < 0.0f || outputLimiterAttackCoeff > 1.0f)
    {
        outputLimiterAttackCoeff = 0.99f;  // Safe fallback (~0.23ms at 44.1kHz)
    }
    if (std::isnan(outputLimiterReleaseCoeff) || outputLimiterReleaseCoeff < 0.0f || outputLimiterReleaseCoeff > 1.0f)
    {
        outputLimiterReleaseCoeff = 0.9995f;  // Safe fallback (~45ms at 44.1kHz)
    }

    // Manual DC blocker pole, sample-rate-compensated so the ~3.5Hz corner is
    // constant at every rate (a fixed R drifts the corner up to ~15Hz at 192kHz).
    dcBlockerR = std::exp(-2.0f * juce::MathConstants<float>::pi
                          * DSPConstants::DC_BLOCKER_CUTOFF_HZ / static_cast<float>(sampleRate));
    if (!std::isfinite(dcBlockerR) || dcBlockerR < 0.0f || dcBlockerR >= 1.0f)
        dcBlockerR = 0.9995f;

    // Store the sample rate to detect changes
    lastSampleRate = sampleRate;
}

//==============================================================================
const juce::String PluginProcessor::getName() const
{
    return JucePlugin_Name;
}

bool PluginProcessor::acceptsMidi() const
{
#if JucePlugin_WantsMidiInput
    return true;
#else
    return false;
#endif
}

bool PluginProcessor::producesMidi() const
{
#if JucePlugin_ProducesMidiOutput
    return true;
#else
    return false;
#endif
}

bool PluginProcessor::isMidiEffect() const
{
#if JucePlugin_IsMidiEffect
    return true;
#else
    return false;
#endif
}

double PluginProcessor::getTailLengthSeconds() const
{
    // LA-2A compression has 500ms release time that produces tail
    return DSPConstants::COMP_RELEASE_TIME_S;  // 0.5 seconds
}

int PluginProcessor::getNumPrograms()
{
    return 1;
}

int PluginProcessor::getCurrentProgram()
{
    return 0;
}

void PluginProcessor::setCurrentProgram(int index)
{
    juce::ignoreUnused(index);
}

const juce::String PluginProcessor::getProgramName(int index)
{
    juce::ignoreUnused(index);
    return {};
}

void PluginProcessor::changeProgramName(int index, const juce::String& newName)
{
    juce::ignoreUnused(index, newName);
}

//==============================================================================
void PluginProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    // An offline render gets its profile before its first block: the startup
    // profile starts here rather than after the prepare, and any load still in
    // flight is waited for. The AU wrapper calls this holding the callback lock
    // (VST3 doesn't), so the loader must never take that lock.
    if (isNonRealtime())
    {
        loadStartupProfileOnce();
        waitForProfileLoads(DSPConstants::PROFILE_OFFLINE_WAIT_MS);
    }

    // Held for the whole prepare: the timer installs profiles and rebuilds the
    // oversampler under the same lock, so the two never interleave.
    const juce::ScopedLock callbackLockGuard(getCallbackLock());

    // Store sample rate for LFO calculations
    currentSampleRate = static_cast<float>(sampleRate);
    lfoPhase = 0.0f;  // Reset LFO phase

    // Sized for the widest layout we can be handed, not just the input count:
    // mono-in / stereo-out gives processBlock a two-channel buffer while
    // getTotalNumInputChannels() is 1, and every internal buffer and DSP spec
    // below has to be wide enough for what actually gets processed.
    const int numChannels = std::max(1, std::max(getTotalNumInputChannels(),
                                                 getTotalNumOutputChannels()));

    // NAM profiles: bring every one we hold up to these settings and finish any
    // pending switch, so the oversampler below is built for the final mode.
    prepareProfilesForHost(sampleRate, samplesPerBlock);
    profileScratch.setSize(profileScratchChannels, samplesPerBlock, false, false, true);

    // Output gain is applied AFTER downsampling at normal sample rate
    smoothedOutputGain.reset(sampleRate, DSPConstants::GAIN_SMOOTH_TIME_S);
    smoothedOutputGain.setCurrentAndTargetValue(1.0f);  // Initialize to unity gain

    // Global mix smoothing (for wet/dry crossfade during automation)
    smoothedGlobalMix.reset(sampleRate, 0.02);
    smoothedGlobalMix.setCurrentAndTargetValue(globalMixParam ? globalMixParam->load() / 100.0f : 1.0f);

    compEnvelopeState = 1.0f;
    compRmsHistory = 0.0f;
    tubeWarmth = 0.0f;
    outputLimiterEnvelope = 1.0f;

    // Reset manual DC blocker state
    for (int ch = 0; ch < 2; ++ch)
    {
        manualDCBlockerPrevInput[ch] = 0.0f;
        manualDCBlockerPrevOutput[ch] = 0.0f;
    }

    // Initialize parameter interpolation state to current parameter values
    const auto inGainParam = inputGainParam ? inputGainParam->load() : 50.0f;
    const auto distParam = distortionAmountParam ? distortionAmountParam->load() : 0.0f;
    // Seed per-sample ramps to match what processBlock will compute on the first call.
    inputGainRamp.reset(std::pow(inGainParam / 50.0f, 1.5f));
    {
        const bool extremeOn = extremeEnabledParam && extremeEnabledParam->load() > 0.5f;
        const int clipNow = clipTypeParam ? static_cast<int>(clipTypeParam->load()) : 0;
        driveRamp.reset(extremeOn ? DriveTaper::legacyDrive(distParam) : DriveTaper::drive(distParam, clipNow));
    }
    distMixRamp.reset(distMixParam ? distMixParam->load() / 100.0f : 1.0f);
    extremePushRamp.reset(extremeEnabledParam && extremeEnabledParam->load() > 0.5f
                              ? DSPConstants::EXTREME_DRIVE_MULT : 1.0f);
    amountRamp.reset(distParam);
    extremeRamp.reset(extremeEnabledParam && extremeEnabledParam->load() > 0.5f ? 1.0f : 0.0f);

    // Update all sample-rate-dependent coefficients (DC blocking, compression, etc.)
    updateSampleRateDependentCoefficients(sampleRate);

    scopeBuffer.setSize(2, DSPConstants::SCOPE_BUFFER_SIZE);
    scopeBuffer.clear();
    scopeFifo.setTotalSize(DSPConstants::SCOPE_BUFFER_SIZE);

    rebuildOversampling(sampleRate, samplesPerBlock);

    // Prepare DSP filters with oversampled sample rate & block size
    juce::dsp::ProcessSpec spec;
    spec.sampleRate = sampleRate * oversamplingFactor;
    spec.maximumBlockSize = static_cast<juce::uint32>((size_t) samplesPerBlock * oversamplingFactor);
    spec.numChannels = static_cast<juce::uint32>(numChannels);

    const int worstCaseOversampledBlockSize = (samplesPerBlock * (int) oversamplingFactor) + 64;

    // CRITICAL: For JUCE IIR ProcessorDuplicator filters, the order MUST be:
    // 1. prepare() - creates the internal state
    // 2. set coefficients - applies to the created state
    // 3. reset() - clears the filter history

    // Pre-highpass filter runs BEFORE upsampling (at base sample rate) for efficiency
    // Prepare a normalSpec for base-rate filters
    juce::dsp::ProcessSpec baseSpec;
    baseSpec.sampleRate = sampleRate;  // Base rate, not oversampled
    baseSpec.maximumBlockSize = static_cast<juce::uint32>(samplesPerBlock);
    baseSpec.numChannels = static_cast<juce::uint32>(numChannels);

    // Input multimode filter at BASE sample rate. Default to high-pass at the
    // subsonic default; a fixed flat (Butterworth) resonance keeps every mode clean.
    inputFilter.prepare(baseSpec);
    inputFilter.setType(juce::dsp::StateVariableTPTFilterType::highpass);
    inputFilter.setResonance(juce::MathConstants<float>::sqrt2 * 0.5f);  // 0.707, no peak
    inputFilter.setCutoffFrequency(DSPConstants::DEFAULT_HIPASS_FREQ);
    inputFilter.reset();

    // Shape, pre-drive half (base rate); the post-drive half is prepared with the oversampled spec below
    const float initialShape = effectiveShape();
    shapePre.prepare(baseSpec, initialShape, DSPConstants::SHAPE_PRE_AMOUNT);

    // Force filter update on first processBlock (especially important for DAW state restoration)
    lastHighPassFreq = -1.0f;

    // Post-distortion tone filter (oversampled rate) - lowpass for darkness/brightness control
    toneFilter.prepare(spec);
    const float initialToneFreq = toneParam ? toneParam->load() : 20000.0f;
    *toneFilter.state = *juce::dsp::IIR::Coefficients<float>::makeLowPass(spec.sampleRate, initialToneFreq);
    toneFilter.reset();
    lastToneFreq = initialToneFreq;

    // Phase-match mirror of the tone LP for the Sub Guard low branch (same coeffs, own state)
    toneFilterLow.prepare(spec);
    *toneFilterLow.state = *juce::dsp::IIR::Coefficients<float>::makeLowPass(spec.sampleRate, initialToneFreq);
    toneFilterLow.reset();
    lastToneLowFreq = initialToneFreq;
    // Start the glide settled at the knob, so the first block does not sweep in.
    toneLog = std::log2(juce::jlimit(2000.0f, std::min(20000.0f, (float)(spec.sampleRate * 0.45)), initialToneFreq));
    toneWet = initialToneFreq < DSPConstants::TONE_OPEN_HZ ? 1.0f : 0.0f;

    // Clean Boost emphasis / de-emphasis high-shelves (oversampled rate).
    // Seed from the current toggle state so a restored "on" session starts settled.
    emphasisFilter.prepare(spec);
    deEmphasisFilter.prepare(spec);
    shapePost.prepare(spec, initialShape, ShapeFilter::postDriveAmount(distortionAmountParam->load()));
    const float boostOn = (cleanBoostParam && cleanBoostParam->load() > 0.5f) ? 1.0f : 0.0f;
    smoothedBoostDepth.reset(spec.sampleRate, DSPConstants::CLEAN_BOOST_SMOOTH_TIME_S);
    smoothedBoostDepth.setCurrentAndTargetValue(boostOn);
    lastBoostDepth = -1.0f;  // force first updateCleanBoostCoefficients to write
    updateCleanBoostCoefficients(boostOn, spec.sampleRate);
    emphasisFilter.reset();
    deEmphasisFilter.reset();

    // Free-draw graphic EQ — output-stage peaking bank at BASE rate.
    prepareEqBands(baseSpec);

    // Sub Guard crossover (oversampled domain): the LR48 sections and the band
    // buffers, then the per-block frequency smoother.
    const float sgFreq = subGuardFreqParam ? subGuardFreqParam->load() : DSPConstants::SUBGUARD_FREQ_DEFAULT;
    subGuardSplitter.prepare(spec, sgFreq, worstCaseOversampledBlockSize);
    toneScratch.setSize(static_cast<int>(spec.numChannels), worstCaseOversampledBlockSize, false, true, true);
    // Block rate = baseSampleRate / blockSize (the smoother advances once per block).
    const double subGuardBlockRate = sampleRate / static_cast<double>(std::max(1, samplesPerBlock));
    subGuardSplitter.startTracking(sgFreq, subGuardBlockRate);

    // Store oversampled sample rate for change detection
    lastOversampledSampleRate = spec.sampleRate;

    // Pre-distortion compression coefficients (oversampled rate)
    const float oversampledRate = static_cast<float>(spec.sampleRate);
    preCompAttackCoeff = std::exp(-1.0f / (DSPConstants::PRE_COMP_ATTACK_TIME_S * oversampledRate));
    preCompReleaseCoeff = std::exp(-1.0f / (DSPConstants::PRE_COMP_RELEASE_TIME_S * oversampledRate));
    preCompEnvelope[0] = 1.0f;
    preCompEnvelope[1] = 1.0f;

    // Sub-linear harmonic density coefficients (oversampled rate)
    harmonicDensityAttackCoeff = std::exp(-1.0f / (DSPConstants::HARMONIC_DENSITY_ATTACK_TIME_S * oversampledRate));
    harmonicDensityReleaseCoeff = std::exp(-1.0f / (DSPConstants::HARMONIC_DENSITY_RELEASE_TIME_S * oversampledRate));

    // Validate harmonic density coefficients (matching pre-compression validation pattern)
    if (!std::isfinite(harmonicDensityAttackCoeff) || harmonicDensityAttackCoeff < 0.0f || harmonicDensityAttackCoeff > 1.0f)
        harmonicDensityAttackCoeff = 0.99f;  // Safe fallback (~2ms at 44.1kHz*4)
    if (!std::isfinite(harmonicDensityReleaseCoeff) || harmonicDensityReleaseCoeff < 0.0f || harmonicDensityReleaseCoeff > 1.0f)
        harmonicDensityReleaseCoeff = 0.999f;  // Safe fallback (~30ms at 44.1kHz*4)

    harmonicDensityEnvelope[0] = 0.0f;
    harmonicDensityEnvelope[1] = 0.0f;

    // Stateful distortion envelope coefficients (oversampled rate)
    tubeBiasAttackCoeff = std::exp(-1.0f / (DSPConstants::TUBE_BIAS_ATTACK_TIME_S * oversampledRate));
    tubeBiasReleaseCoeff = std::exp(-1.0f / (DSPConstants::TUBE_BIAS_RELEASE_TIME_S * oversampledRate));
    tapeHysteresisAttackCoeff = std::exp(-1.0f / (DSPConstants::TAPE_HYSTERESIS_ATTACK_TIME_S * oversampledRate));
    tapeHysteresisReleaseCoeff = std::exp(-1.0f / (DSPConstants::TAPE_HYSTERESIS_RELEASE_TIME_S * oversampledRate));
    tubeBiasEnvelope[0] = 0.0f;
    tubeBiasEnvelope[1] = 0.0f;
    tapeSaturationEnvelope[0] = 0.0f;
    tapeSaturationEnvelope[1] = 0.0f;

    // Auto-gain compensation coefficients (calculated at oversampled rate)
    autoGainAttackCoeff = std::exp(-1.0f / (DSPConstants::AUTO_GAIN_ATTACK_TIME_S * oversampledRate));
    autoGainReleaseCoeff = std::exp(-1.0f / (DSPConstants::AUTO_GAIN_RELEASE_TIME_S * oversampledRate));
    autoGainInputEnvelope = 0.0f;
    autoGainOutputEnvelope = 0.0f;
    autoGainCompensation = 1.0f;

    // LA-2A compression coefficients for OVERSAMPLED rate
    compAttackCoeffOversampled = std::exp(-1.0f / (DSPConstants::COMP_ATTACK_TIME_S * oversampledRate));
    compReleaseCoeffOversampled = std::exp(-1.0f / (DSPConstants::COMP_RELEASE_TIME_S * oversampledRate));
    compRmsHistoryCoeffOversampled = std::exp(-1.0f / (DSPConstants::COMP_RMS_HISTORY_TIME_S * oversampledRate));

    // Prepare buffers for band-split processing (oversampled size)
    // CRITICAL: JUCE's oversampling can produce variable output sizes depending on:
    // 1. Internal filter latency compensation
    // 2. Sample rate (44.1kHz vs 48kHz have different characteristics)
    // 3. Block size alignment requirements
    // The latency reported to the host comes from rebuildOversampling above
    // (updateLatencyPlan): the reserve, not only the oversampler's figure.

    // The dry path for the global mix is phase-aligned by routing it through the matched
    // dryOversampling instance (built in rebuildOversampling), not a fractional delay.
    // In profile mode the chain runs at 1x and no oversampler is built; the dry is
    // delayed by the island delay D instead (globalDryDelayLine, updateLatencyPlan).

    dryBuffer.setSize(numChannels, samplesPerBlock + 64, false, false, true);

    sink.reset();   // start each prepared session with clean anomaly counters

    // Now the host has said how it will run: a new instance picks up the last profile.
    loadStartupProfileOnce();
}


void PluginProcessor::releaseResources()
{
    cancelPendingUpdate();
    // As in prepareToPlay: the timer rebuilds the oversampler under this lock, and in a
    // Linux VST3 it runs on the plugin's own message thread, not the host thread that
    // calls this. Freed without the lock, the oversampler went mid-reset (#44).
    const juce::ScopedLock callbackLockGuard(getCallbackLock());
    oversampling.reset();
    dryOversampling.reset();
    inputFilter.reset();
    shapePre.reset();
    shapePost.reset();
    toneFilter.reset();
    toneFilterLow.reset();

    // Reset manual DC blocker state
    for (int ch = 0; ch < 2; ++ch)
    {
        manualDCBlockerPrevInput[ch] = 0.0f;
        manualDCBlockerPrevOutput[ch] = 0.0f;
    }

    // Reset pre-compression state
    preCompEnvelope[0] = 1.0f;
    preCompEnvelope[1] = 1.0f;

    // Reset harmonic density envelope state
    harmonicDensityEnvelope[0] = 0.0f;
    harmonicDensityEnvelope[1] = 0.0f;

    // Reset stateful distortion envelopes
    tubeBiasEnvelope[0] = 0.0f;
    tubeBiasEnvelope[1] = 0.0f;
    tapeSaturationEnvelope[0] = 0.0f;
    tapeSaturationEnvelope[1] = 0.0f;
}

#ifndef JucePlugin_PreferredChannelConfigurations
bool PluginProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
#if JucePlugin_IsMidiEffect
    juce::ignoreUnused(layouts);
    return true;
#else
    // This is the place where you check if the layout is supported.
    if (layouts.getMainOutputChannelSet() != juce::AudioChannelSet::mono()
        && layouts.getMainOutputChannelSet() != juce::AudioChannelSet::stereo())
        return false;

#if ! JucePlugin_IsSynth
    // mono->mono and stereo->stereo, plus mono->stereo. A bass or guitar arrives
    // on one interface input and is a mono source, but players insert it into a
    // stereo path; refusing that layout leaves the signal on the left channel
    // only. processBlock copies the mono input across the extra output channels.
    const auto in  = layouts.getMainInputChannelSet();
    const auto out = layouts.getMainOutputChannelSet();
    const bool monoToStereo = in == juce::AudioChannelSet::mono()
                           && out == juce::AudioChannelSet::stereo();
    if (in != out && ! monoToStereo)
        return false;
#endif

    return true;
#endif
}
#endif
// LA-2A Style Optical Compressor (processes low band only)
void PluginProcessor::applyLA2ACompression(juce::AudioBuffer<float>& buffer,
    float peakReduction,
    float makeupGain,
    int ratioMode)
{
    const int numSamples = buffer.getNumSamples();
    const int numChannels = buffer.getNumChannels();

    if (numSamples == 0 || numChannels == 0)
        return;

    // Map peak reduction (0-100) to threshold in dB
    const float threshold = DSPConstants::COMP_THRESHOLD_MIN_DB +
                          (peakReduction * DSPConstants::COMP_THRESHOLD_RANGE_DB / 100.0f);

    // Ratio: Compress mode = 3:1, Limit mode = 12:1 (LA-2A style)
    const float ratio = (ratioMode == 0) ? DSPConstants::COMP_RATIO_COMPRESS : DSPConstants::COMP_RATIO_LIMIT;

    // Map makeup gain (0-100, 50=unity) to dB
    const float makeupGainDB = (makeupGain - 50.0f) * (DSPConstants::COMP_MAKEUP_RANGE_DB / 50.0f);
    const float makeupGainLinear = juce::Decibels::decibelsToGain(makeupGainDB);

    // Optical cell timing (program-dependent, sample-rate-dependent coefficients)
    const float attackCoeff = compAttackCoeff;
    const float releaseCoeff = compReleaseCoeff;

    float maxGainReductionDB = 0.0f;  // Track max gain reduction for meter display

    for (int sample = 0; sample < numSamples; ++sample)
    {
        // Calculate RMS across channels for detection
        float sumSquares = 0.0f;
        for (int channel = 0; channel < numChannels; ++channel)
        {
            const float sampleValue = buffer.getSample(channel, sample);
            sumSquares += sampleValue * sampleValue;
        }

        const float rms = std::sqrt(sumSquares / numChannels);

        // Update RMS history (program-dependent behavior, sample-rate-independent)
        compRmsHistory = compRmsHistoryCoeff * compRmsHistory +
                        (1.0f - compRmsHistoryCoeff) * rms;

        // Convert to dB
        const float inputLevelDB = juce::Decibels::gainToDecibels(rms + 0.00001f);

        // Calculate gain reduction needed
        float gainReductionDB = 0.0f;
        if (inputLevelDB > threshold)
        {
            const float overThresholdDB = inputLevelDB - threshold;

            // Soft knee for smooth LA-2A character
            const float kneeWidth = DSPConstants::COMP_KNEE_WIDTH_DB;
            if (overThresholdDB < kneeWidth)
            {
                // Soft knee curve
                const float kneeRatio = overThresholdDB / kneeWidth;
                gainReductionDB = overThresholdDB * kneeRatio * (1.0f - 1.0f / ratio);
            }
            else
            {
                // Above knee - standard compression
                gainReductionDB = kneeWidth * (1.0f - 1.0f / ratio) +
                    (overThresholdDB - kneeWidth) * (1.0f - 1.0f / ratio);
            }
        }

        // Optical cell envelope follower (T4 cell simulation)
        const float targetGainReduction = juce::Decibels::decibelsToGain(-gainReductionDB);

        if (targetGainReduction < compEnvelopeState)
        {
            // Attack - compression increasing (fast)
            compEnvelopeState = attackCoeff * compEnvelopeState + (1.0f - attackCoeff) * targetGainReduction;
        }
        else
        {
            // Release - compression decreasing (slow, optical decay)
            compEnvelopeState = releaseCoeff * compEnvelopeState + (1.0f - releaseCoeff) * targetGainReduction;
        }

        // Track maximum gain reduction for meter display
        maxGainReductionDB = juce::jmax(maxGainReductionDB, gainReductionDB);

        // Apply compression character (gain, tube harmonics, makeup, soft clip)
        // to all channels — see applyCompressorCharacter().
        for (int channel = 0; channel < numChannels; ++channel)
        {
            const float sampleValue = applyCompressorCharacter(
                buffer.getSample(channel, sample), compEnvelopeState, makeupGainLinear);
            buffer.setSample(channel, sample, sampleValue);
        }
    }

    // Store the max gain reduction for UI meter display
    currentGainReductionDB.store(maxGainReductionDB, std::memory_order_relaxed);
}

void PluginProcessor::requestOversamplingRebuild(int stages)
{
    // The editor re-sends the saved setting every time it opens; only a real change
    // rebuilds, and the rebuild is ducked so it no longer clicks.
    if (requestedOversamplingStages.exchange(stages, std::memory_order_acq_rel) != stages)
        requestDuck();
}

void PluginProcessor::parameterChanged(const juce::String& parameterID, float /*newValue*/)
{
    // linearPhaseDry switches the oversampler between IIR and linear-phase FIR
    // filters. This may be called on the audio thread (host automation), so we
    // must not post to the system message queue here — instead flip a wait-free
    // flag that the message-thread timer drains. rebuildOversampling re-reads the
    // parameter and skips the rebuild if the filter type is already correct.
    if (parameterID == "linearPhaseDry")
        oversamplingRebuildPending.store(true, std::memory_order_release);
}

void PluginProcessor::timerCallback()
{
    // Message-thread housekeeping for NAM profiles and every runtime rebuild.
    collectRetiredProfile();
    refreshStagedProfile();
    routeStagedProfile();
    if (pendingNeedsDuck.exchange(false, std::memory_order_acq_rel))
        requestDuck();
    // parameterChanged() flags a linear-phase change from any thread (often the
    // audio thread); its rebuild is ducked like every other one.
    if (oversamplingRebuildPending.exchange(false, std::memory_order_acq_rel))
        requestDuck();
    serviceDuck();
    pollDiagnostics();
}

void PluginProcessor::handleAsyncUpdate()
{
    // Performs whatever switch is requested at once, without waiting for the audio
    // thread to fade out. Tests and tools use it to apply a rebuild directly.
    performSwitch();
}

void PluginProcessor::rebuildOversampling(double sampleRate, int samplesPerBlock)
{
    // Profile mode runs the chain at 1x: the profile's island converts to the
    // model's rate itself. The user's setting returns when the profile is cleared.
    const int stages = profileMode ? 0 : requestedOversamplingStages.load(std::memory_order_acquire);
    const bool linearPhase = linearPhaseDryParam && (linearPhaseDryParam->load() > 0.5f);
    // Widest layout, matching prepareToPlay - see the note there. An oversampler
    // built for 1 channel would be handed 2 under mono-in / stereo-out.
    const int numChannels = std::max(1, std::max(getTotalNumInputChannels(),
                                                 getTotalNumOutputChannels()));
    const double sr = sampleRate;
    const int currentBlockSize = samplesPerBlock;
    const bool needsRebuild = stages != currentOversamplingStages
        || linearPhase != currentLinearPhase
        || currentNumChannels != numChannels
        || (stages > 0 && !oversampling);

    if (needsRebuild)
    {
        currentOversamplingStages = stages;
        currentLinearPhase = linearPhase;

        if (stages == 0)
        {
            oversampling.reset();
            dryOversampling.reset();
            oversamplingFactor = 1;
        }
        else
        {
            const auto filterType = linearPhase
                ? juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple
                : juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR;
            oversampling = std::make_unique<juce::dsp::Oversampling<float>>(
                numChannels, stages, filterType, false, false
            );
            oversampling->initProcessing(static_cast<size_t>(currentBlockSize));
            oversamplingFactor = oversampling->getOversamplingFactor();

            // Matched oversampler for the phase-aligned dry path (same config).
            dryOversampling = std::make_unique<juce::dsp::Oversampling<float>>(
                numChannels, stages, filterType, false, false
            );
            dryOversampling->initProcessing(static_cast<size_t>(currentBlockSize));
        }
    }
    else if (oversampling)
    {
        oversampling->reset();
        oversampling->initProcessing(static_cast<size_t>(currentBlockSize));
        if (dryOversampling)
        {
            dryOversampling->reset();
            dryOversampling->initProcessing(static_cast<size_t>(currentBlockSize));
        }
    }
    currentNumChannels = numChannels;

    // Recalculate oversampled-rate-dependent coefficients
    const float oversampledRate = static_cast<float>(sr * oversamplingFactor);
    preCompAttackCoeff = std::exp(-1.0f / (DSPConstants::PRE_COMP_ATTACK_TIME_S * oversampledRate));
    preCompReleaseCoeff = std::exp(-1.0f / (DSPConstants::PRE_COMP_RELEASE_TIME_S * oversampledRate));
    harmonicDensityAttackCoeff = std::exp(-1.0f / (DSPConstants::HARMONIC_DENSITY_ATTACK_TIME_S * oversampledRate));
    harmonicDensityReleaseCoeff = std::exp(-1.0f / (DSPConstants::HARMONIC_DENSITY_RELEASE_TIME_S * oversampledRate));
    tubeBiasAttackCoeff = std::exp(-1.0f / (DSPConstants::TUBE_BIAS_ATTACK_TIME_S * oversampledRate));
    tubeBiasReleaseCoeff = std::exp(-1.0f / (DSPConstants::TUBE_BIAS_RELEASE_TIME_S * oversampledRate));
    tapeHysteresisAttackCoeff = std::exp(-1.0f / (DSPConstants::TAPE_HYSTERESIS_ATTACK_TIME_S * oversampledRate));
    tapeHysteresisReleaseCoeff = std::exp(-1.0f / (DSPConstants::TAPE_HYSTERESIS_RELEASE_TIME_S * oversampledRate));
    autoGainAttackCoeff = std::exp(-1.0f / (DSPConstants::AUTO_GAIN_ATTACK_TIME_S * oversampledRate));
    autoGainReleaseCoeff = std::exp(-1.0f / (DSPConstants::AUTO_GAIN_RELEASE_TIME_S * oversampledRate));
    compAttackCoeffOversampled = std::exp(-1.0f / (DSPConstants::COMP_ATTACK_TIME_S * oversampledRate));
    compReleaseCoeffOversampled = std::exp(-1.0f / (DSPConstants::COMP_RELEASE_TIME_S * oversampledRate));
    compRmsHistoryCoeffOversampled = std::exp(-1.0f / (DSPConstants::COMP_RMS_HISTORY_TIME_S * oversampledRate));

    // Re-prepare filters at new oversampled spec
    juce::dsp::ProcessSpec spec;
    spec.sampleRate = sr * oversamplingFactor;
    spec.maximumBlockSize = static_cast<juce::uint32>((size_t) currentBlockSize * oversamplingFactor);
    spec.numChannels = static_cast<juce::uint32>(numChannels);

    const float toneFreq = toneParam ? toneParam->load() : 20000.0f;
    toneFilter.prepare(spec);
    *toneFilter.state = *juce::dsp::IIR::Coefficients<float>::makeLowPass(spec.sampleRate, toneFreq);
    toneFilter.reset();
    lastToneFreq = toneFreq;

    toneFilterLow.prepare(spec);
    *toneFilterLow.state = *juce::dsp::IIR::Coefficients<float>::makeLowPass(spec.sampleRate, toneFreq);
    toneFilterLow.reset();
    lastToneLowFreq = toneFreq;

    // Re-prepare Clean Boost shelves at the new oversampled rate (see prepareToPlay)
    emphasisFilter.prepare(spec);
    deEmphasisFilter.prepare(spec);
    shapePost.prepare(spec, effectiveShape(),
                      ShapeFilter::postDriveAmount(distortionAmountParam->load()));
    const float boostOn = (cleanBoostParam && cleanBoostParam->load() > 0.5f) ? 1.0f : 0.0f;
    smoothedBoostDepth.reset(spec.sampleRate, DSPConstants::CLEAN_BOOST_SMOOTH_TIME_S);
    smoothedBoostDepth.setCurrentAndTargetValue(boostOn);
    lastBoostDepth = -1.0f;  // force first updateCleanBoostCoefficients to write
    updateCleanBoostCoefficients(boostOn, spec.sampleRate);
    emphasisFilter.reset();
    deEmphasisFilter.reset();

    // Re-prepare the Sub Guard crossover and reallocate the band buffers at the new
    // oversampled rate and block size.
    const size_t expectedOversampledSize = static_cast<size_t>(currentBlockSize) * oversamplingFactor;
    const size_t latSamples = oversampling
        ? static_cast<size_t>(std::ceil(oversampling->getLatencyInSamples())) : 0;
    const int oversampledBlockSize = static_cast<int>((expectedOversampledSize + latSamples) * 2 + 128);
    const float sgFreq = subGuardFreqParam ? subGuardFreqParam->load() : DSPConstants::SUBGUARD_FREQ_DEFAULT;
    subGuardSplitter.prepare(spec, sgFreq, oversampledBlockSize);
    toneScratch.setSize(static_cast<int>(spec.numChannels), oversampledBlockSize, false, true, true);

    lastOversampledSampleRate = spec.sampleRate;

    // Latency: one reported figure, every path padded up to it (the bypass branch
    // included), and the dry paths around a profile's island delayed to match.
    updateLatencyPlan(sr, currentBlockSize);

    // Reset all DSP state
    resetDSPState();
}

int PluginProcessor::oversamplerLatencyForUserSetting() const
{
    // What the user's Oversampling setting would add, even while a profile keeps the
    // chain at 1x and that oversampler isn't built.
    const int stages = requestedOversamplingStages.load(std::memory_order_acquire);
    if (stages <= 0)
        return 0;
    const bool linearPhase = linearPhaseDryParam && linearPhaseDryParam->load() > 0.5f;
    const juce::dsp::Oversampling<float> probe(1, static_cast<size_t>(stages),
        linearPhase ? juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple
                    : juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR,
        false, false);
    return static_cast<int>(std::lround(probe.getLatencyInSamples()));
}

void PluginProcessor::updateLatencyPlan(double sampleRate, int hostBlockSize)
{
    const int numChannels = std::max(1, std::max(getTotalNumInputChannels(), getTotalNumOutputChannels()));
    const int builtInLatency = oversampling ? static_cast<int>(std::lround(oversampling->getLatencyInSamples())) : 0;
    const int userOversamplerLatency = profileMode ? oversamplerLatencyForUserSetting() : builtInLatency;
    const int reserve = juce::jmax(userOversamplerLatency,
        ResamplingIsland::latencyFor(sampleRate, DSPConstants::PROFILE_RESERVE_MODEL_RATE));

    islandDelay = profileMode ? activeProfile->getLatencySamples() : 0;
    const int pathLatency = profileMode ? islandDelay : builtInLatency;
    // A model trained at another rate can need more than the reserve; the host then
    // sees the larger figure while that profile is loaded.
    // A parked profile (the switch on CLIP) keeps its figure, so flipping the
    // switch never moves the latency the host compensates for.
    reservedLatency = juce::jmax(reserve, pathLatency, parkedIslandDelay.load(std::memory_order_acquire));
    outputPadDelay = reservedLatency - pathLatency;

    juce::dsp::ProcessSpec baseSpec;
    baseSpec.sampleRate = sampleRate;
    baseSpec.maximumBlockSize = static_cast<juce::uint32>(juce::jmax(1, hostBlockSize));
    baseSpec.numChannels = static_cast<juce::uint32>(numChannels);
    prepareDelay(outputPadLine, baseSpec, outputPadDelay);
    prepareDelay(globalDryDelayLine, baseSpec, islandDelay);
    prepareDelay(subGuardLowDelayLine, baseSpec, islandDelay);
    prepareDelay(distMixDryDelayLine, baseSpec, islandDelay);

    setLatencySamples(reservedLatency);
    // The true-bypass branch skips everything above, so it imposes the path's own
    // latency itself, then shares the same pad line the active path uses to reach
    // the full reserve — so a crossing between the two branches never replays
    // whatever either line held from the last time that path ran.
    bypassLatencySamples = pathLatency;
    prepareDelay(bypassLatencyDelay, baseSpec, bypassLatencySamples);
}

void PluginProcessor::copyMonoInputAcrossChannels(juce::AudioBuffer<float>& buffer) noexcept
{
    // See processBlock: the output-only channels hold undefined data (or, with Mono
    // Input on, the silent second interface input).
    const int firstToOverwrite = isInputMono() ? 1 : getTotalNumInputChannels();
    for (int ch = firstToOverwrite; ch < buffer.getNumChannels(); ++ch)
        buffer.copyFrom(ch, 0, buffer, 0, 0, buffer.getNumSamples());
}

bool PluginProcessor::isInputMono() const noexcept
{
    return (monoInputParam && monoInputParam->load() > 0.5f) || getTotalNumInputChannels() <= 1;
}

void PluginProcessor::applyBypassLatency(juce::AudioBuffer<float>& buffer) noexcept
{
    // ========== LATENCY COMPENSATION (Bypass path) ==========
    // The active path is delayed by its own path latency (the oversampler's, or the
    // island delay in profile mode), then padded up to the reported reserve. A
    // bypass branch skips the chain, so it imposes that same path latency here,
    // then the shared pad below: R in total, which keeps it aligned with the
    // host's PDC and avoids a timing jump when the bypass<->active threshold is
    // crossed. None interpolation -> the samples pass through unchanged, only
    // time-shifted. The branch is a bit-clean passthrough only when R is 0.
    if (bypassLatencySamples > 0)
        delayInPlace(bypassLatencyDelay, buffer.getArrayOfWritePointers(),
                     buffer.getNumChannels(), buffer.getNumSamples());

    // Shares the active path's pad line, fed every block by whichever path runs,
    // so a crossing between the two never replays a stale line's leftover tail.
    // Together with the delay above this reaches the same reserve, R, as the
    // active path.
    if (outputPadDelay > 0)
        delayInPlace(outputPadLine, buffer.getArrayOfWritePointers(),
                     buffer.getNumChannels(), buffer.getNumSamples());
}

void PluginProcessor::endBlockEarly(juce::AudioBuffer<float>& buffer) noexcept
{
    // A block processBlock gives up on still goes out through the bypass branches'
    // latency tail and then the duck: it lands at the reported latency, the pad line
    // keeps its history, and a fade under way keeps moving instead of stalling at
    // full level until the timer's timeout rebuilds unfaded.
    applyBypassLatency(buffer);
    applyDuckGain(buffer);
}

void PluginProcessor::processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    RT_ASSERT_SCOPE();
    juce::ignoreUnused(midiMessages);
    juce::ScopedNoDenormals noDenormals;

    if (buffer.getNumSamples() == 0 || buffer.getNumChannels() == 0)
        return;

    // A duck requested before the host bypassed us still has to finish, so the
    // fade runs here too; closed means silence until the rebuild, as in processBlock.
    updateDuckState();
    if (duckState == DuckState::closed)
    {
        buffer.clear();
        return;
    }

    // None of the chain runs, but the host still compensates for the reported
    // latency, so the signal takes the internal bypass branch's latency tail.
    copyMonoInputAcrossChannels(buffer);
    applyBypassLatency(buffer);
    applyDuckGain(buffer);
}

void PluginProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    RT_ASSERT_SCOPE();
    juce::ignoreUnused(midiMessages);

    // CRITICAL: Enable flush-to-zero and denormals-are-zero to prevent denormal issues at 44.1kHz
    // Denormals cause massive CPU spikes and audio dropout
    juce::ScopedNoDenormals noDenormals;

    // Early return for empty buffers
    if (buffer.getNumSamples() == 0 || buffer.getNumChannels() == 0)
        return;

    updateDuckState();
    if (duckState == DuckState::closed)
    {
        // Faded out and waiting for the rebuild: silence, and none of the chain runs.
        buffer.clear();
        return;
    }

    takePendingProfile();

    // Mono in, stereo out: the host hands us a buffer with as many channels as
    // the OUTPUT bus, but only the input ones hold audio - the rest are
    // undefined. Copy the mono input across them so a single-input source (a
    // bass or guitar on interface input 1) is centred instead of arriving on the
    // left speaker alone, and so the whole chain below sees two real channels.
    //
    // This runs before the anomaly probe: that probe reads one frame from every
    // channel, and sampling an uninitialised channel could report a non-finite
    // block and raise a false diagnostic.
    //
    // With Mono Input on, the same copy is applied across every channel: there the
    // host did write channel 1, it just holds silence because nothing is plugged
    // into the second interface input.
    copyMonoInputAcrossChannels(buffer);
    profileShareMono = isInputMono();

    // Mono-source detection. Advisory only - it lights the Mono Input control and
    // never touches the audio. Requires one channel to carry signal while the
    // other stays silent for a sustained run of blocks, so a rest in one side of a
    // stereo take does not trip it.
    if (buffer.getNumChannels() >= 2)
    {
        const int numSamples = buffer.getNumSamples();
        const float peakL = buffer.getMagnitude(0, 0, numSamples);
        const float peakR = buffer.getMagnitude(1, 0, numSamples);

        // Relative, not an absolute silence floor. An unused interface input is
        // not digital silence - it carries an analogue noise floor, typically far
        // above any "is this zero" threshold, so comparing against one meant the
        // hint only ever fired on synthetic all-zero buffers. What identifies a
        // mono source is one side sitting far below the other, whatever the noise.
        // 30 dB rather than something stricter: a quietly played instrument at
        // -30 dBFS against a -60 dBFS input noise floor is only 30 dB apart, and
        // missing that is the failure people actually notice. Erring loose is
        // cheap here - the worst a false positive does is suggest a switch.
        constexpr float kLiveThreshold = 0.003f;   // ~-50 dBFS: something is playing
        constexpr float kSideRatio     = 0.03f;    // the quiet side is ~30 dB down

        const float louder  = juce::jmax(peakL, peakR);
        const float quieter = juce::jmin(peakL, peakR);
        const bool playing  = louder > kLiveThreshold;
        const bool oneSided = playing && quieter < louder * kSideRatio;

        if (oneSided)
        {
            // ~2 seconds of audio before the hint appears, block size independent.
            const int blocksNeeded = juce::jmax(1, (int) (currentSampleRate * 2.0f
                                                          / juce::jmax(1, numSamples)));
            if (monoDetectBlocks < blocksNeeded)
                ++monoDetectBlocks;
            if (monoDetectBlocks >= blocksNeeded)
                monoSourceDetected.store(true, std::memory_order_relaxed);
        }
        else if (playing)
        {
            // Both sides carrying comparable signal: definitely not a mono source.
            // Nothing playing at all leaves the state alone, so the hint survives a
            // pause between notes rather than flickering off between phrases.
            monoDetectBlocks = 0;
            monoSourceDetected.store(false, std::memory_order_relaxed);
        }
    }

    // RT-safe anomaly probe (USE-53): sample the INPUT buffer's first frame per channel.
    // isfinite is cheap; placed before the bypass/safety early-returns so every non-empty
    // block is counted. Probes the input — does not catch finite-in -> NaN-out blow-ups
    // originating inside this plugin's own DSP (accepted v1 limitation: shallow capture).
    // No allocation, no lock — safe on the audio thread.
    {
        bool finite = true;
        for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
            finite = finite && std::isfinite (buffer.getSample (ch, 0));
        sink.noteBlock (finite);
    }

    // Thread-safe state reset (triggered by setStateInformation on GUI thread)
    if (stateNeedsReset.exchange(false, std::memory_order_acquire))
    {
        resetDSPState();
    }

    // CRITICAL: Detect sample rate changes and update coefficients
    // Belt-and-suspenders catch for non-compliant hosts that change sample rate without
    // calling prepareToPlay. Standard DAWs (Reaper, Ableton, FL, Bitwig, Cubase, Pro Tools)
    // always call prepareToPlay on SR change, so in normal operation this branch is
    // skipped. Everything below must stay allocation-free for RT safety:
    //   - updateSampleRateDependentCoefficients: only std::exp, no allocation.
    //   - SmoothedValue::reset(double, double) is noexcept and allocation-free in JUCE 7.
    // The branch does NOT rebuild the oversampler or re-prepare filters; that is deferred
    // to a proper prepareToPlay or handleAsyncUpdate on the message thread. Block-size
    // changes without prepareToPlay are NOT supported: the dryBuffer jassert below will
    // fire in debug, and release builds have undefined behaviour if the block grows beyond
    // the last prepared size. No supported DAW exhibits that pattern.
    const double currentSR = getSampleRate();
    if (currentSR > 0 && std::abs(currentSR - lastSampleRate) > 0.1)
    {
        debugHadUnexpectedSampleRateChange.store(true, std::memory_order_relaxed);
        currentSampleRate = static_cast<float>(currentSR);

        // Update time-constant coefficients (DC blocking, compression envelope)
        updateSampleRateDependentCoefficients(currentSR);

        // Update smoothed values for new sample rate (preserve current values)
        auto tempOutputGain = smoothedOutputGain.getCurrentValue();
        smoothedOutputGain.reset(currentSR, DSPConstants::GAIN_SMOOTH_TIME_S);
        smoothedOutputGain.setCurrentAndTargetValue(tempOutputGain);

        auto tempGlobalMix = smoothedGlobalMix.getCurrentValue();
        smoothedGlobalMix.reset(currentSR, 0.02);
        smoothedGlobalMix.setCurrentAndTargetValue(tempGlobalMix);

        // Force update of all dynamic filters on next use
        lastHighPassFreq = -1.0f;  // Force hi-pass filter update
        lastOversampledSampleRate = 0.0;  // Force distortion filter update
    }

    // Load parameters and scale them
    // SAFETY: Validate all parameter loads to prevent NaN propagation
    const auto inGainParam = inputGainParam->load();
    const auto outGainParam = outputGainParam->load();
    const auto distortionParam = distortionAmountParam->load();

    // Emergency NaN detection - if parameters are corrupted, use safe defaults
    if (std::isnan(inGainParam) || std::isnan(outGainParam) || std::isnan(distortionParam))
    {
        debugHadNaN.store(true, std::memory_order_relaxed);
        endBlockEarly(buffer);
        return;  // Skip this block to prevent NaN propagation
    }
    auto highPassFreq = highPassFreqParam->load();
    // The Shape / Legacy switch: only the control that has the knob runs.
    const bool legacyFilterOn = legacyFilterParam->load() > 0.5f;
    float shapeValue = effectiveShape();
    if (! std::isfinite(shapeValue)) shapeValue = 0.0f;
    const int filterMode = static_cast<int>(filterModeParam->load());
    const float subGuardFreq = subGuardFreqParam->load();
    const int clipType = static_cast<int>(clipTypeParam->load());
    auto lfoRate = lfoRateParam->load();
    auto lfoDepth = lfoDepthParam->load();
    const int lfoWaveform = static_cast<int>(lfoWaveformParam->load());
    auto compPeakReduction = compPeakReductionParam->load();
    auto compMakeupGain = compMakeupGainParam->load();
    const int compRatioMode = static_cast<int>(compRatioParam->load());
    const bool compEnabled = compEnabledParam->load() > 0.5f;
    const bool autoGainEnabled = autoGainEnabledParam->load() > 0.5f;
    const bool extremeEnabled = extremeEnabledParam->load() > 0.5f;
    auto distMix = distMixParam->load();
    auto globalMix = globalMixParam->load();

    // SAFETY: Validate all parameter values to prevent NaN propagation
    if (std::isnan(highPassFreq)) highPassFreq = DSPConstants::DEFAULT_HIPASS_FREQ;
    if (std::isnan(lfoRate)) lfoRate = 0.0f;
    if (std::isnan(lfoDepth)) lfoDepth = 0.0f;
    if (std::isnan(compPeakReduction)) compPeakReduction = 0.0f;
    if (std::isnan(compMakeupGain)) compMakeupGain = 50.0f;
    if (std::isnan(distMix)) distMix = 100.0f;
    if (std::isnan(globalMix)) globalMix = 100.0f;

    // Set targets for smoothed parameters (prevent zipper noise from automation)
    smoothedGlobalMix.setTargetValue(globalMix / 100.0f);

    // LFO modulation for dynamic distortion effects
    const bool lfoEnabled = lfoEnabledParam->load() > 0.5f;
    const int lfoDestination = static_cast<int>(lfoDestinationParam->load());
    const bool lfoBpmSync = lfoBpmSyncParam->load() > 0.5f;
    const float lfoSign = (lfoInvertParam->load() > 0.5f) ? -1.0f : 1.0f;

    // When BPM sync is ON, derive rate from host tempo + note division.
    // Division factors: cycles-per-beat for each choice index (see lfoBpmDivision param).
    // Fallback to 120 BPM if the host provides no position info.
    if (lfoBpmSync)
    {
        static constexpr float kDivisionFactors[] =
            { 0.25f, 0.5f, 1.0f, 2.0f, 4.0f, 8.0f, 1.5f, 3.0f, 6.0f }; // 1/1..1/32, T variants
        const int divIndex = juce::jlimit(0, 8,
            static_cast<int>(lfoBpmDivisionParam->load()));
        double bpm = 120.0;
        if (auto* ph = getPlayHead())
            if (auto pos = ph->getPosition())
                if (auto b = pos->getBpm())
                    bpm = *b;
        lfoRate = static_cast<float>((bpm / 60.0) * kDivisionFactors[divIndex]);
    }

    // Determine if this destination needs per-sample LFO (0=dist, 3=mix, 4=gain)
    // or block-level LFO (1=tone, 2=shape - filter coefficients can't change per-sample)
    const bool perSampleLFO = (lfoDestination == 0 || lfoDestination == 3 || lfoDestination == 4);
    const float lfoPhaseIncrement = (lfoEnabled && lfoRate > 0.0f && currentSampleRate > 0.0f)
                                   ? (lfoRate / currentSampleRate) : 0.0f;

    // For block-level destinations (1,2): compute LFO once and advance phase
    float lfoValue = 0.0f;
    if (lfoEnabled && lfoRate > 0.0f && currentSampleRate > 0.0f && !perSampleLFO)
    {
        lfoValue = generateLFOWaveform(lfoPhase, lfoWaveform);
        if (std::isnan(lfoValue) || std::isinf(lfoValue))
            lfoValue = 0.0f;
        lfoValue *= lfoSign;

        // Advance phase for the entire block
        lfoPhase += lfoPhaseIncrement * buffer.getNumSamples();
        if (lfoPhase >= 0.0f)
            lfoPhase = std::fmod(lfoPhase, 1.0f);
        else
            lfoPhase = 0.0f;

        lfoPhaseForUI.store(lfoPhase, std::memory_order_relaxed);
    }
    // For per-sample destinations (0,3,4): phase is advanced in the sample loops below

    const float lfoModulation = (lfoValue * lfoDepth / 100.0f);  // Block-level only (for dest 1,2)

    // Load tone parameter (not loaded earlier in processBlock)
    const float toneParamValue = toneParam ? toneParam->load() : 20000.0f;

    // Initialize modulated parameter copies (block-level defaults)
    float modulatedDistortionParam = distortionParam;
    float modulatedToneFreq = toneParamValue;
    float modulatedShape = shapeValue;
    float modulatedLegacyFreq = highPassFreq;
    float modulatedDistMix = distMix;
    float modulatedOutputGain = outGainParam;

    // Apply block-level modulation for filter destinations only
    if (!std::isnan(lfoModulation) && !std::isinf(lfoModulation))
    {
        switch (lfoDestination)
        {
        case 1:  // Tone Filter (2000-20000 Hz) - Logarithmic for musical sweep
            {
                const float centerFreqLog = std::log2(juce::jmax(2000.0f, toneParamValue));
                const float modulatedFreqLog = juce::jlimit(10.96f, 14.29f,
                    centerFreqLog + (lfoModulation * 2.0f));  // ±2 octaves, pre-clamped
                modulatedToneFreq = std::pow(2.0f, modulatedFreqLog);
            }
            break;

        case 2:  // Whatever has the knob, block-level
            if (legacyFilterOn)   // the legacy cutoff, as v2.3 swept it
                modulatedLegacyFreq = LegacyInputFilter::modulatedCutoff(highPassFreq, lfoModulation);
            else                  // Shape (-100..100), by up to ±SHAPE_LFO_RANGE
                modulatedShape = ShapeFilter::modulated(shapeValue, lfoModulation);
            break;

        default:
            break;  // Per-sample destinations handled in sample loops
        }
    }

    // Publish preamble parameters to block-scope members for stage helpers (PR-8)
    // In Shape mode the legacy filter sits at its transparent default, whatever its
    // parameters hold, so a Shape session sounds as it did before the switch existed.
    pb_legacyFilterFreq         = legacyFilterOn ? modulatedLegacyFreq : DSPConstants::DEFAULT_HIPASS_FREQ;
    pb_filterMode               = legacyFilterOn ? filterMode : 0;
    shapePre.setTarget(modulatedShape);
    shapePost.setTarget(modulatedShape);
    shapePost.setAmount(ShapeFilter::postDriveAmount(modulatedDistortionParam));
    pb_modulatedDistortionParam = modulatedDistortionParam;
    pb_modulatedToneFreq        = modulatedToneFreq;
    pb_distortionParam          = distortionParam;
    pb_distMix                  = distMix;
    pb_extremeEnabled           = extremeEnabled;
    pb_autoGainEnabled          = autoGainEnabled;
    pb_compEnabled              = compEnabled;
    pb_compPeakReduction        = compPeakReduction;
    pb_compMakeupGain           = compMakeupGain;
    pb_compRatioMode            = compRatioMode;
    pb_lfoPhaseIncrement        = lfoPhaseIncrement;
    pb_perSampleLFO             = perSampleLFO;
    pb_lfoEnabled               = lfoEnabled;
    pb_lfoWaveform              = lfoWaveform;
    pb_lfoDepth                 = lfoDepth;
    pb_lfoSign                  = lfoSign;
    pb_lfoDestination           = lfoDestination;
    pb_clipType                 = clipType;
    pb_subGuardFreq             = subGuardFreq;
    pb_outGainParam             = outGainParam;

    // Clean Boost engages only when distortion is active (it sits in front of the
    // clipper); with distortion bypassed the path stays truly clean. The smoothed
    // depth morphs the toggle click-free.
    const bool cleanBoostRequested = (cleanBoostParam && cleanBoostParam->load() > 0.5f);
    pb_cleanBoostOn = cleanBoostRequested && (modulatedDistortionParam >= 0.5f);
    smoothedBoostDepth.setTargetValue(pb_cleanBoostOn ? 1.0f : 0.0f);

    // Calculate distortion drive from modulated parameter
    // Normal mode: the per-clip dB taper (below unity at the bottom of the knob);
    // EXTREME: today's 1x..4x, pushed below.
    float distortionDrive = extremeEnabled ? DriveTaper::legacyDrive(modulatedDistortionParam)
                                           : DriveTaper::drive(modulatedDistortionParam, clipType);

    // Validate distortion drive
    if (! std::isfinite(distortionDrive) || distortionDrive <= 0.0f)
        distortionDrive = 1.0f;

    if (extremeEnabled)
        distortionDrive *= DSPConstants::EXTREME_DRIVE_MULT;

    // Convert modulated gain parameters to processing values
    const float inputGain = std::pow(inGainParam / 50.0f, 1.5f);
    const auto modulatedOutGainDB = (modulatedOutputGain - 50.0f) * 0.18f;
    const auto outGain = juce::Decibels::decibelsToGain(modulatedOutGainDB);

    // Set target value for output gain (consumed at normal rate)
    smoothedOutputGain.setTargetValue(outGain);

    // ========== SAVE DRY BUFFER FOR GLOBAL MIX ==========
    const float globalMixAmount = smoothedGlobalMix.getCurrentValue();
    // Capture dry buffer if mix is not 100% wet OR if it is currently transitioning (to avoid a one-block glitch)
    const bool needsGlobalMix = globalMixAmount < 0.999f || smoothedGlobalMix.isSmoothing();
    // The dry round-trip reads/writes dryBuffer (sized to the prepared block + 64).
    // A host block never exceeds the prepared size, so this holds in production; the
    // guard only stops best-effort warming from running past the buffer on tests that
    // push an over-large block through the oversampling-bypassing true-bypass path.
    const bool dryFits = buffer.getNumSamples() <= dryBuffer.getNumSamples();
    jassert(!needsGlobalMix || dryFits);   // an actual dry blend needs a big-enough dryBuffer
    // Snapshot the dry signal whenever the matched dry oversampler exists — even at
    // 100% wet, when the blend is skipped — so the active path can keep its dry
    // allpass/FIR history phase-locked to the wet path (see GLOBAL MIX below); that
    // round-trip needs the current dry block captured here.
    // At 1x a profile's island is the wet path's whole latency and no dry
    // oversampler exists; the dry is then delayed in step every active block.
    const bool profileDryDelay = profileMode && islandDelay > 0;
    if ((needsGlobalMix || dryOversampling || profileDryDelay) && dryFits)
    {
        for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
            dryBuffer.copyFrom(ch, 0, buffer, ch, 0, buffer.getNumSamples());
    }

    // Bypass state detection
    const bool bypassed = (modulatedDistortionParam < 0.5f && !compEnabled);

    // TRUE BYPASS MODE: Pass through with output gain only.
    if (bypassed)
    {
        // The input filter still runs here (at base rate) when it's doing something,
        // so it works as a standalone HP/LP/BP even with distortion and comp off.
        // A filter at its transparent default leaves bypass bit-clean as before.
        if (isInputFilterActive())
        {
            juce::dsp::AudioBlock<float> filterBlock(buffer);
            applyInputFilter(filterBlock);
        }

        // Pre-drive Shape also runs here, so it works as a tone control with the
        // drive and compressor off. At Flat it is skipped and bypass stays bit-clean.
        {
            juce::dsp::AudioBlock<float> shapeBlock(buffer);
            shapePre.process(shapeBlock);
        }
        // Everything recursive the active path runs and this branch does not is idle
        // here; clear it so leaving bypass does not replay filter memory from before it.
        clearFiltersSkippedByBypass();

        feedProfileWhileBypassed(buffer);   // profile mode only; the output is untouched

        // The graphic EQ is a tone control too: it plays with the drive and
        // compressor off, at the same place relative to the output gain as on the
        // active path, so moving between the two paths does not jump it. While the
        // curve is flat the bank is bypassed and bypass stays bit-clean.
        processGraphicEq(buffer);

        for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
        {
            const float currentOutputGain = smoothedOutputGain.getNextValue();
            for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
            {
                // Simple pass-through with output gain
                float sample_value = buffer.getSample(channel, sample);
                buffer.setSample(channel, sample, sample_value * currentOutputGain);
            }
        }

        // ========== GLOBAL MIX (Bypass path) ==========
        // Blend dry BEFORE the final limiter so the safety ceiling applies to the
        // blended output, not just the wet path.
        if (needsGlobalMix)
        {
            for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
            {
                const float currentMix = smoothedGlobalMix.getNextValue();
                for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
                {
                    auto* channelData = buffer.getWritePointer(channel);
                    const float drySample = dryBuffer.getSample(channel, sample);
                    channelData[sample] = drySample * (1.0f - currentMix) + channelData[sample] * currentMix;
                }
            }
        }
        else
        {
            // Consume smoothed values to keep state in sync
            for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
                smoothedGlobalMix.getNextValue();
        }

        // Final safety limiter — the genuinely last gain stage, even in bypass.
        applyFinalLimiter(buffer);

        // Update oscilloscope even in bypass mode
        for (int sample = 0; sample < buffer.getNumSamples(); sample += DSPConstants::SCOPE_UPDATE_DECIMATION)
        {
            if (scopeFifo.getFreeSpace() > 0)
            {
                const int next = juce::jmin(sample + 1, buffer.getNumSamples() - 1);
                const float leftSample = (buffer.getSample(0, sample) + buffer.getSample(0, next)) * 0.5f;
                const float rightSample = buffer.getNumChannels() > 1 ?
                    (buffer.getSample(1, sample) + buffer.getSample(1, next)) * 0.5f : leftSample;
                pushSampleToScope(leftSample, rightSample);
            }
        }

        applyBypassLatency(buffer);
        applyDuckGain(buffer);   // last, as on the active path
        return;  // Skip all DSP processing
    }

    applyPreHighpass(buffer);

    // Check actual oversampled size and validate buffer allocation (always enabled)
    const size_t actualOversampledSamples = pb_oversampledBlock.getNumSamples();

    // CRITICAL: Check for zero samples (would cause division by zero)
    if (actualOversampledSamples == 0)
    {
        endBlockEarly(buffer);
        return;
    }

    // Configure per-sample ramps for the oversampled domain. Each ramp interpolates
    // from the previous block's final value to this block's target across N samples.
    const float targetMixAmount = modulatedDistMix / 100.0f;
    inputGainRamp.rampTo(inputGain,       actualOversampledSamples);
    driveRamp    .rampTo(distortionDrive, actualOversampledSamples);
    distMixRamp  .rampTo(targetMixAmount, actualOversampledSamples);
    extremePushRamp.rampTo(extremeEnabled ? DSPConstants::EXTREME_DRIVE_MULT : 1.0f, actualOversampledSamples);
    amountRamp   .rampTo(modulatedDistortionParam, actualOversampledSamples);
    // Lands exactly on 0 or 1 once the glide is over, so a settled EXTREME (or normal
    // mode) takes the plain path in applyDistortionStage, with no blend left running.
    {
        const float extremeTarget = extremeEnabled ? 1.0f : 0.0f;
        if (std::abs(extremeRamp.peek() - extremeTarget) < 1.0e-3f)
            extremeRamp.reset(extremeTarget);
        else
            extremeRamp.rampTo(extremeTarget, actualOversampledSamples);
    }

    if (actualOversampledSamples > static_cast<size_t>(subGuardSplitter.getLowBand().getNumSamples()))
    {
        debugHadBufferOverflow.store(true, std::memory_order_relaxed);
    }
    jassert(actualOversampledSamples <= static_cast<size_t>(subGuardSplitter.getLowBand().getNumSamples()));
    jassert(actualOversampledSamples <= static_cast<size_t>(subGuardSplitter.getHighBand().getNumSamples()));

    // Get the actual oversampled sample rate
    const double oversampledSR = getSampleRate() * oversamplingFactor;

    // Publish oversampled-domain context to block-scope members for stage helpers.
    // Per-sample interpolated params are owned by inputGainRamp/driveRamp/distMixRamp
    // and advanced inside applySubGuardSplit; no snapshot needed.
    pb_numSamples       = actualOversampledSamples;
    pb_numChannels      = pb_oversampledBlock.getNumChannels();
    pb_oversampledSR    = oversampledSR;

    // Sub Guard filter coefficients are updated dynamically in the processing block below
    // No need for static sample rate change detection

    // NOTE: Pre-highpass filter is now applied BEFORE upsampling (see above)

    // Sub Guard split, then the drive input's chain (auto-gain reference, tamer, Clean
    // Boost, drive): full range with Sub Guard off, the high band with it on.
    if (!applySubGuardSplit())
    {
        endBlockEarly(buffer);
        return;  // band-split safety check failed — bail entire processBlock
    }

    // Post-drive Shape: shapes the harmonics the drive created (the audible half on
    // near-sine 808s). The block holds no clean low band (it is added back after the
    // soft clipper), so the low band stays untouched; before auto-gain, compression and
    // the soft clipper.
    applyShapePostDrive();

    applyAutoGainAndISP(buffer);

    // ========== GLOBAL MIX (Active path) ==========
    // Phase-align the dry path with the wet by routing it through the matched
    // dryOversampling instance (up then down, no processing). The wet path went
    // through the same oversampler, so both now share the identical allpass phase
    // and latency — the blend is comb-free at every frequency for both the IIR and
    // FIR oversampling modes. A plain delay only matches the bulk group delay and
    // leaves the IIR's frequency-dependent phase uncompensated.
    //
    // Run the identity round-trip every active block — not only while blending — so
    // the dry instance's allpass/FIR history tracks the wet path continuously. If it
    // only ran while mixing, it would idle at 100% wet and its state would freeze
    // while the wet oversampler kept advancing; the first block after the mix dropped
    // would then blend a steady-state wet path against a cold dry round-trip, leaving
    // a warm-up transient / transient combing until the phases realign. At 100% wet
    // the round-trip only rewrites dryBuffer (discarded), so the output is untouched.
    if (dryOversampling && dryFits)
    {
        auto dryBlock = juce::dsp::AudioBlock<float>(dryBuffer).getSubBlock(0, static_cast<size_t>(buffer.getNumSamples()));
        dryOversampling->processSamplesUp(dryBlock);     // fills the internal oversampled buffer
        dryOversampling->processSamplesDown(dryBlock);   // identity round-trip: matched phase + latency
    }
    else if (profileDryDelay && dryFits)
    {
        // Delay the dry by the island's D every active block, so the line's history
        // tracks the wet path the way the dry oversampler's does.
        delayInPlace(globalDryDelayLine, dryBuffer.getArrayOfWritePointers(),
                     buffer.getNumChannels(), buffer.getNumSamples());
    }

    if (needsGlobalMix)
    {
        const int numSamp = buffer.getNumSamples();
        const int numCh = buffer.getNumChannels();

        for (int sample = 0; sample < numSamp; ++sample)
        {
            const float currentMix = smoothedGlobalMix.getNextValue();
            for (int channel = 0; channel < numCh; ++channel)
            {
                auto* channelData = buffer.getWritePointer(channel);
                const float drySample = dryBuffer.getSample(channel, sample);
                channelData[sample] = drySample * (1.0f - currentMix) + channelData[sample] * currentMix;
            }
        }
    }
    else
    {
        // Consume smoothed values to keep state in sync
        for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
            smoothedGlobalMix.getNextValue();
    }

    // Final safety limiter — runs after the dry/wet blend so the -0.5dBFS ceiling
    // bounds the blended output, not just the wet path.
    applyFinalLimiter(buffer);

    // Calculate phase correlation for UI meter
    {
        float sumLR = 0.0f, sumLL = 0.0f, sumRR = 0.0f;
        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            float pcL = buffer.getSample(0, i);
            float pcR = buffer.getNumChannels() > 1 ? buffer.getSample(1, i) : pcL;
            sumLR += pcL * pcR;
            sumLL += pcL * pcL;
            sumRR += pcR * pcR;
        }
        float denom = std::sqrt(sumLL * sumRR);
        phaseCorrelation.store(
            denom > 1e-8f ? juce::jlimit(-1.0f, 1.0f, sumLR / denom) : 1.0f,
            std::memory_order_relaxed);
    }

    // Push samples to oscilloscope (after all processing)
    for (int sample = 0; sample < buffer.getNumSamples(); sample += DSPConstants::SCOPE_UPDATE_DECIMATION)
    {
        // Check if there's space in the FIFO before writing
        if (scopeFifo.getFreeSpace() > 0)
        {
            const int next = juce::jmin(sample + 1, buffer.getNumSamples() - 1);
            const float leftSample = (buffer.getSample(0, sample) + buffer.getSample(0, next)) * 0.5f;
            const float rightSample = buffer.getNumChannels() > 1 ?
                (buffer.getSample(1, sample) + buffer.getSample(1, next)) * 0.5f : leftSample;
            pushSampleToScope(leftSample, rightSample);
        }
    }

    // Pad the active path out to the reported latency: zero at 48 kHz with a
    // built-in clip type, where the oversampler's own latency is the whole figure.
    if (outputPadDelay > 0)
        delayInPlace(outputPadLine, buffer.getArrayOfWritePointers(),
                     buffer.getNumChannels(), buffer.getNumSamples());

    // Last: the fade around a rebuild (see updateDuckState).
    applyDuckGain(buffer);
}

void PluginProcessor::applyFinalLimiter(juce::AudioBuffer<float>& buffer)
{
    // ========== OUTPUT LIMITER (Final Safety) ==========
    // Stereo-linked soft limiter at -0.5dBFS to prevent clipping.
    // Always-on safety net for DAC protection. Runs after the global dry/wet blend
    // so a hot dry input cannot push the blended output past the ceiling.
    const float thresholdLinear = juce::Decibels::decibelsToGain(DSPConstants::OUTPUT_LIMITER_THRESHOLD_DB);
    const float threshDB = DSPConstants::OUTPUT_LIMITER_THRESHOLD_DB;
    const float kneeDB = DSPConstants::OUTPUT_LIMITER_KNEE_DB;
    // Precomputed loop-invariants for the per-sample hard-backstop soft clamp
    // (depend only on thresholdLinear and a compile-time constant).
    const float clampSoftPoint = thresholdLinear
        * juce::Decibels::decibelsToGain(-DSPConstants::OUTPUT_LIMITER_CLAMP_SOFTNESS_DB);
    const float clampRange = thresholdLinear - clampSoftPoint; // > 0 (softness > 0)

    for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
    {
        // Stereo-linked peak detection (max of both channels)
        float peakLevel = 0.0f;
        for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
        {
            const float absValue = std::abs(buffer.getSample(channel, sample));
            if (absValue > peakLevel)
                peakLevel = absValue;
        }

        // Calculate target gain reduction with soft knee
        float targetGain = 1.0f;
        if (peakLevel > thresholdLinear)
        {
            const float peakDB = juce::Decibels::gainToDecibels(peakLevel + 1e-6f);
            const float overDB = peakDB - threshDB;

            // Soft knee limiting (1dB transition zone)
            float grDB = 0.0f;
            if (overDB < kneeDB)
            {
                // Inside knee: quadratic curve for smooth onset
                const float t = overDB / kneeDB;
                grDB = overDB * t;
            }
            else
            {
                // Above knee: brick-wall limiting
                grDB = kneeDB + (overDB - kneeDB);
            }

            targetGain = juce::Decibels::decibelsToGain(-grDB);
        }

        // Envelope follower with asymmetric attack/release
        if (targetGain < outputLimiterEnvelope)
        {
            // Attack phase (reducing gain to catch transients)
            outputLimiterEnvelope = outputLimiterAttackCoeff * outputLimiterEnvelope
                                  + (1.0f - outputLimiterAttackCoeff) * targetGain;
        }
        else
        {
            // Release phase (returning to unity gain)
            outputLimiterEnvelope = outputLimiterReleaseCoeff * outputLimiterEnvelope
                                  + (1.0f - outputLimiterReleaseCoeff) * targetGain;
        }

        // Apply gain reduction to all channels (stereo-linked)
        for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
        {
            auto* channelData = buffer.getWritePointer(channel);
            channelData[sample] *= outputLimiterEnvelope;
        }

        // Hard backstop: the envelope has a finite attack, so the first samples
        // of a transient can still exceed the ceiling before gain reduction
        // catches up. Re-measure the post-envelope stereo-linked peak and apply
        // a memoryless soft clamp that is transparent below the soft point and
        // asymptotes to the ceiling — guaranteeing |out| <= ceiling on every
        // sample, including sample 0.
        float postPeak = 0.0f;
        for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
        {
            const float absValue = std::abs(buffer.getSample(channel, sample));
            if (absValue > postPeak)
                postPeak = absValue;
        }

        if (postPeak > clampSoftPoint)
        {
            const float softened = clampSoftPoint
                + clampRange * std::tanh((postPeak - clampSoftPoint) / clampRange);
            const float clampFactor = softened / postPeak; // <= 1, stereo-linked

            for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
            {
                auto* channelData = buffer.getWritePointer(channel);
                channelData[sample] *= clampFactor;
            }
        }
    }
}

void PluginProcessor::pushSampleToScope(float left, float right)
{
    int start1, size1, start2, size2;
    scopeFifo.prepareToWrite(1, start1, size1, start2, size2);

    if (size1 > 0) {
        scopeBuffer.setSample(0, start1, left);
        scopeBuffer.setSample(1, start1, right);
    }
    if (size2 > 0) {
        scopeBuffer.setSample(0, start2, left);
        scopeBuffer.setSample(1, start2, right);
    }

    scopeFifo.finishedWrite(size1 + size2);
}
void PluginProcessor::fillScopeBuffer(juce::AudioBuffer<float>& destBuffer)
{
    // Sliding-window scope: destBuffer is a persistent rolling buffer owned
    // by the Oscilloscope. Each frame we shift existing samples left and
    // append newly-arrived FIFO samples on the right. This guarantees the
    // buffer always holds a contiguous stream of the most recent audio at
    // any sample rate / block size / oversampling combo, with no seams or
    // padding artifacts on the right edge.

    const int bufferSize = destBuffer.getNumSamples();
    const int numChannels = destBuffer.getNumChannels();
    const int available = scopeFifo.getNumReady();

    if (available <= 0 || bufferSize <= 0)
        return;

    // Drain any samples beyond what we can display in one frame so the
    // FIFO doesn't lag behind real time.
    if (available > bufferSize)
    {
        const int excess = available - bufferSize;
        int s1, sz1, s2, sz2;
        scopeFifo.prepareToRead(excess, s1, sz1, s2, sz2);
        scopeFifo.finishedRead(sz1 + sz2);
    }

    const int toRead = juce::jmin(bufferSize, scopeFifo.getNumReady());
    if (toRead <= 0)
        return;

    // Shift existing samples left by `toRead` so new samples land flush
    // against the right edge.
    const int keep = bufferSize - toRead;
    if (keep > 0)
    {
        for (int ch = 0; ch < numChannels; ++ch)
        {
            float* data = destBuffer.getWritePointer(ch);
            std::memmove(data, data + toRead, (size_t) keep * sizeof(float));
        }
    }

    int start1, size1, start2, size2;
    scopeFifo.prepareToRead(toRead, start1, size1, start2, size2);

    const int writeOffset = keep;
    if (size1 > 0)
    {
        for (int ch = 0; ch < numChannels; ++ch)
            destBuffer.copyFrom(ch, writeOffset, scopeBuffer, ch, start1, size1);
    }
    if (size2 > 0)
    {
        for (int ch = 0; ch < numChannels; ++ch)
            destBuffer.copyFrom(ch, writeOffset + size1, scopeBuffer, ch, start2, size2);
    }

    scopeFifo.finishedRead(toRead);
}
//==============================================================================
bool PluginProcessor::hasEditor() const
{
    return true; // (change this to false if you choose to not supply an editor)
}

juce::AudioProcessorEditor* PluginProcessor::createEditor()
{
    return new PluginEditor(*this);
}

//==============================================================================
void PluginProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    auto state = parameters.copyState();
    // Stamp the schema version so future loads can migrate deterministically
    // instead of sniffing for the presence of individual attributes.
    state.setProperty(stateVersionAttribute, currentStateVersion, nullptr);
    // The profile is remembered by path. A session opened where the file is
    // missing keeps the path and falls back to the built-in clip type.
    // The fingerprint lets a session whose file has moved find the library's copy.
    const auto status = getProfileStatus();
    state.setProperty(profilePathAttribute, status.path, nullptr);
    if (status.path.isNotEmpty() && status.fingerprint.isNotEmpty())
        state.setProperty(profileFingerprintAttribute, status.fingerprint, nullptr);
    // Written only when off, so a session that never touched the switch is unchanged.
    if (status.path.isNotEmpty() && ! isProfileEnabled())
        state.setProperty(profileEnabledAttribute, false, nullptr);
    std::unique_ptr<juce::XmlElement> xml(state.createXml());
    copyXmlToBinary(*xml, destData);
}

void PluginProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xmlState(getXmlFromBinary(data, sizeInBytes));
    if (xmlState != nullptr)
    {
        parameters.replaceState(juce::ValueTree::fromXml(*xmlState));

        migrateState(*xmlState);

        profileIntentKnown.store(true);   // the session decides, not the startup profile
        const juce::String profilePath = xmlState->getStringAttribute(profilePathAttribute);
        const juce::String fingerprint = xmlState->getStringAttribute(profileFingerprintAttribute);
        const bool profileShouldPlay = xmlState->getBoolAttribute(profileEnabledAttribute, true);
        // The path belongs to the session, not the parameters: left in the tree, it
        // would be copied into every user preset saved from here on.
        parameters.state.removeProperty(profilePathAttribute, nullptr);
        parameters.state.removeProperty(profileFingerprintAttribute, nullptr);
        parameters.state.removeProperty(profileEnabledAttribute, nullptr);
        const auto current = getProfileStatus();
        // Loaded or on its way: a host restoring the same state twice keeps it. A
        // path whose last load failed is tried again, since the file may be back.
        // The fingerprint matches too when the library's copy stood in for the file.
        const bool sameProfile = profilePath == current.path
                              || (fingerprint.isNotEmpty() && fingerprint == current.fingerprint);
        const bool alreadyHeld = sameProfile && (current.loading || current.name.isNotEmpty());
        if (profilePath.isEmpty())
        {
            if (current.name.isNotEmpty() || current.path.isNotEmpty())
                clearProfile();
        }
        else if (juce::File::isAbsolutePath(profilePath) && ! alreadyHeld)
        {
            // Drop the current profile first, so a session whose file is missing
            // falls back to the built-in clip type rather than keeping this one.
            if (isProfileLoaded())
                clearProfile();
            loadProfileAsync(juce::File(profilePath), fingerprint);
        }
        // After the load above, which turns the switch on: the session decides.
        setProfileEnabled(profileShouldPlay);

        // Signal audio thread to reset state (thread-safe handoff)
        stateNeedsReset.store(true, std::memory_order_release);
    }
}

void PluginProcessor::migrateState(const juce::XmlElement& xmlState)
{
    // No attribute ⇒ pre-versioning "bare" format ⇒ version 0.
    const int loadedVersion = xmlState.getIntAttribute(stateVersionAttribute, 0);

    // --- v0 → v1 -------------------------------------------------------------
    // Old bandSplitEnabled (bool) became subGuardFreq (float, 0=OFF / 50-200Hz).
    //   false (OFF) → 0.0 Hz   (no band-split, full-range distortion)
    //   true  (ON)  → 150.0 Hz (AGGRESSIVE - old 808-Safe behaviour)
    if (loadedVersion < 1 && xmlState.hasAttribute("bandSplitEnabled"))
    {
        const bool oldBandSplitEnabled = xmlState.getBoolAttribute("bandSplitEnabled", false);
        const float migratedFreq = oldBandSplitEnabled ? 150.0f : 0.0f;

        if (auto* param = parameters.getParameter("subGuardFreq"))
            param->setValueNotifyingHost(param->convertTo0to1(migratedFreq));
    }

    // --- v1 -> v2 -------------------------------------------------------------
    // Shape replaced the visible input filter. A state from before it has no shape
    // value, and APVTS would keep whatever the instance had: force the default.
    if (loadedVersion < 2)
        if (auto* param = parameters.getParameter("shape"))
            param->setValueNotifyingHost(param->getDefaultValue());

    // --- v2 -> v3 -------------------------------------------------------------
    // The knob became switchable between Shape and the legacy filter. A state from
    // before the switch opens in Legacy mode exactly when its legacy filter is doing
    // something, so v2.3 sessions sound the same. APVTS would otherwise keep
    // whatever the instance had.
    if (loadedVersion < 3)
        if (auto* param = parameters.getParameter("legacyFilter"))
        {
            const bool active = LegacyInputFilter::isActive(
                juce::roundToInt(filterModeParam->load()), highPassFreqParam->load());
            param->setValueNotifyingHost(active ? 1.0f : 0.0f);
        }

    // --- v3 -> v4 -------------------------------------------------------------
    // The graphic EQ went from 12 bands (eqBand0..11, Q 1.4) to 31 on the 1/3-octave
    // centres (eqThird0..30), which hold the drawing rather than band gains. Draw
    // the old curve's response at the new centres, so a v2.3 session sounds the
    // same, and drop the old params from the tree.
    // A state without them is flat; set every band anyway, since APVTS would keep
    // whatever the instance had.
    if (loadedVersion < 4)
    {
        float legacy[DSPConstants::EQ_LEGACY_NUM_BANDS] = {};
        for (int i = 0; i < DSPConstants::EQ_LEGACY_NUM_BANDS; ++i)
        {
            const juce::String id = "eqBand" + juce::String(i);
            for (auto* node : xmlState.getChildWithTagNameIterator("PARAM"))
                if (node->getStringAttribute("id") == id)
                    legacy[i] = juce::jlimit(-12.0f, 12.0f, (float) node->getDoubleAttribute("value"));
            auto old = parameters.state.getChildWithProperty("id", id);
            if (old.isValid())
                parameters.state.removeChild(old, nullptr);
        }

        // A drawing, not gains, so it does not depend on the rate: the processor fits
        // it at whatever rate the session runs at.
        const auto drawn = GraphicEqCurve::legacyDrawing(legacy);
        for (int i = 0; i < DSPConstants::EQ_NUM_BANDS; ++i)
            if (auto* param = parameters.getParameter(eqBandParamId(i)))
                param->setValueNotifyingHost(param->convertTo0to1(drawn[(size_t) i]));
    }

    // --- v4 -> v5 -------------------------------------------------------------
    // Distortion Amount went from 1x..4x drive to a per-clip dB taper with a fade-in
    // (DriveTaper.h). Move the knob to where it gives the old drive, so a session
    // sounds as loud and as driven as it did. EXTREME kept the old mapping, and a NAM
    // profile has its own curve: both keep their value. A profile parked by the CLIP /
    // NAM switch does not play, the clip type does, so that session moves like one
    // without a profile.
    const bool profilePlays = xmlState.getStringAttribute(profilePathAttribute).isNotEmpty()
                           && xmlState.getBoolAttribute(profileEnabledAttribute, true);
    if (loadedVersion < 5 && ! profilePlays && extremeEnabledParam->load() <= 0.5f)
        if (auto* param = parameters.getParameter("distortionAmount"))
        {
            const int clip = static_cast<int>(clipTypeParam->load());
            const float migrated = DriveTaper::migrateAmount(distortionAmountParam->load(), clip);
            param->setValueNotifyingHost(param->convertTo0to1(migrated));
        }

    // --- future migrations go here -------------------------------------------
    // if (loadedVersion < 6) { ... }

    // Upgrade the live tree to the current version so the next save is written
    // in the latest format regardless of where this state originated.
    parameters.state.setProperty(stateVersionAttribute, currentStateVersion, nullptr);
}

// =============================================================================
// NAM profile (prototype)
// =============================================================================

void PluginProcessor::loadStartupProfileOnce()
{
    if (profileIntentKnown.exchange(true))
        return;
    // A last profile that has gone is skipped quietly: a new instance should not
    // open with an error about a file nobody asked for this time.
    if (startupProfile.existsAsFile())
        loadProfileAsync(startupProfile);
}

bool PluginProcessor::waitForProfileLoads(int timeoutMs)
{
    // A finished load is staged, and prepareProfilesForHost installs whatever is
    // staged, so the prepare that follows this puts it in without the timer.
    const auto deadline = juce::Time::getMillisecondCounterHiRes() + timeoutMs;
    while (getProfileStatus().loading || stagedRefreshesInFlight.load() > 0)
    {
        if (juce::Time::getMillisecondCounterHiRes() >= deadline)
            return false;
        juce::Thread::sleep(1);
    }
    return true;
}

int PluginProcessor::beginProfileRequest(const juce::File& file, const juce::String& fingerprint)
{
    profileIntentKnown.store(true);
    const juce::ScopedLock sl(profileStatusLock);
    profileStatus.path = file.getFullPathName();
    profileStatus.fingerprint = fingerprint;   // kept for the next save if the load fails
    profileStatus.error = {};
    profileStatus.loading = true;
    // Choosing a profile means hearing it: the switch goes to NAM, and a parked
    // one is superseded.
    profileEnabled.store(true);
    delete parkedProfile;
    parkedProfile = nullptr;
    return ++profileRequestId;
}

void PluginProcessor::loadProfileAsync(const juce::File& file, const juce::String& fingerprint)
{
    const int requestId = beginProfileRequest(file, fingerprint);
    getProfileLoader().addJob([this, file, fingerprint, requestId] { loadProfileNow(file, fingerprint, requestId); });
}

juce::ThreadPool& PluginProcessor::getProfileLoader()
{
    // Created on first use, so an instance that never loads a profile has no
    // thread. Under the lock: the editor, a host restoring state and the timer can
    // all get here.
    const juce::ScopedLock sl(profileStatusLock);
    if (profileLoader == nullptr)
        profileLoader = std::make_unique<juce::ThreadPool>(1);
    return *profileLoader;
}

bool PluginProcessor::loadProfileBlocking(const juce::File& file, const juce::String& fingerprint)
{
    return loadProfileNow(file, fingerprint, beginProfileRequest(file, fingerprint));
}

ProfileLibrary PluginProcessor::getProfileLibrary() const
{
    const juce::ScopedLock sl(profileStatusLock);
    return ProfileLibrary(profileLibraryRoot, linkedProfileFolders, profileCacheRoot);
}

void PluginProcessor::setLinkedProfileFolders(const juce::Array<juce::File>& folders)
{
    const juce::ScopedLock sl(profileStatusLock);
    linkedProfileFolders = folders;
}

juce::Array<juce::File> PluginProcessor::getLinkedProfileFolders() const
{
    const juce::ScopedLock sl(profileStatusLock);
    return linkedProfileFolders;
}

void PluginProcessor::setProfileCacheRoot(const juce::File& cacheRoot)
{
    const juce::ScopedLock sl(profileStatusLock);
    profileCacheRoot = cacheRoot;
}

void PluginProcessor::setProfileLibraryRoot(const juce::File& root)
{
    const juce::ScopedLock sl(profileStatusLock);
    profileLibraryRoot = root;
}

bool PluginProcessor::loadProfileNow(const juce::File& requested, const juce::String& sessionFingerprint, int requestId)
{
    // Superseded while it waited in the queue: skip it before reading anything.
    // Stepping through the library queues one load per click, and only the last
    // click's profile is wanted.
    if (requestId != profileRequestId.load())
        return false;
    ++profileFilesRead;

    // A session's file that has moved or gone: the library's copy of the same
    // content stands in, and the session points at it from the next save on.
    juce::File file = requested;
    if (! file.existsAsFile() && sessionFingerprint.isNotEmpty())
    {
        const auto copy = getProfileLibrary().findByFingerprint(sessionFingerprint, requested.getFileName());
        if (copy.existsAsFile())
            file = copy;
    }

    // One model per channel of the widest layout the plugin accepts (stereo), so
    // a later mono -> stereo change never leaves a channel without a model.
    constexpr int numChannels = 2;

    // Prepared for what the host last asked for; before the first prepareToPlay,
    // for NAM's native 48 kHz. The timer re-prepares it if the host moves on.
    const double hostRate = profileHostSampleRate.load();
    const int hostBlock = profileHostBlockSize.load();
    const double sampleRate = hostRate > 0.0 ? hostRate : 48000.0;
    const int maxBlockSize = hostBlock > 0 ? hostBlock : 512;

    juce::String error;
    auto profile = NamProfile::load(file, numChannels, sampleRate, maxBlockSize, error);
    const auto fingerprint = profile != nullptr ? ProfileLibrary::fingerprint(file) : juce::String();
    // A profile from a linked folder: keep a copy, so a session that uses it
    // still opens after the file is moved (no-op for library files, or once cached).
    if (profile != nullptr)
        getProfileLibrary().rememberInCache(file, fingerprint);

    const juce::ScopedLock sl(profileStatusLock);
    if (requestId != profileRequestId.load())
        return false;   // superseded by a newer load or a clear while this one ran

    profileStatus.loading = false;
    if (profile == nullptr)
    {
        profileStatus.error = error;
        return false;
    }

    profileStatus.name = profile->getName();
    profileStatus.path = file.getFullPathName();
    profileStatus.loadedPath = profileStatus.path;
    profileStatus.fingerprint = fingerprint;
    profileStatus.expectedSampleRate = profile->getExpectedSampleRate();
    profileStatus.error = {};

    // The timer decides how it goes in: a crossfade, or a duck and a rebuild. It
    // supersedes an older load still waiting here, and any clear before it.
    clearRequested.store(false, std::memory_order_release);
    profile->setRequestId(requestId);
    delete stagedProfile.exchange(profile.release(), std::memory_order_acq_rel);
    return true;
}

void PluginProcessor::clearProfile()
{
    profileIntentKnown.store(true);
    const juce::ScopedLock sl(profileStatusLock);
    ++profileRequestId;   // an in-flight load must not stage after this
    if (profileStatus.path.isNotEmpty())
        lastClearedProfilePath = profileStatus.path;   // the switch can bring it back
    profileStatus = {};
    delete stagedProfile.exchange(nullptr, std::memory_order_acq_rel);
    delete pendingProfile.exchange(nullptr, std::memory_order_acq_rel);
    // Nothing loaded: the switch rests on NAM, so the next load plays.
    profileEnabled.store(true);
    const bool hadParked = parkedProfile != nullptr;
    delete parkedProfile;
    parkedProfile = nullptr;

    // Leaving profile mode rebuilds the oversampler, so it goes through a duck.
    // A parked profile needs the rebuild too, to drop its share of the latency.
    // With no profile installed or parked there is nothing left to undo.
    if (profileModeInstalled.load(std::memory_order_acquire) || hadParked)
    {
        clearRequested.store(true, std::memory_order_release);
        requestDuck();
    }
}

juce::String PluginProcessor::getLastClearedProfile() const
{
    const juce::ScopedLock sl(profileStatusLock);
    return lastClearedProfilePath;
}

void PluginProcessor::setProfileEnabled(bool shouldPlay)
{
    std::unique_ptr<NamProfile> wake;
    {
        const juce::ScopedLock sl(profileStatusLock);
        if (profileEnabled.exchange(shouldPlay) == shouldPlay)
            return;
        if (shouldPlay)
        {
            wake.reset(parkedProfile);
            parkedProfile = nullptr;
        }
    }

    if (! shouldPlay)
    {
        // The next rebuild parks it. A load still on its way is parked when it lands.
        if (profileModeInstalled.load(std::memory_order_acquire))
            requestDuck();
        return;
    }

    // Nothing parked: a load on its way, or none at all, plays as it lands.
    if (wake == nullptr)
        return;
    // prepare() resets and prewarms the models, so what they held when the profile
    // was parked is never heard. That is too long for the message thread, so it
    // runs on the loader, as refreshStagedProfile does; restageProfile then drops
    // it if a load or a clear came in meanwhile. parkedIslandDelay keeps its value
    // until the rebuild installs it, so the reported latency never dips between.
    const double rate = profileHostSampleRate.load();
    const int block = profileHostBlockSize.load();
    if (rate <= 0.0 || block <= 0)
    {
        // Not prepared yet: prepareToPlay brings it up with the rest.
        restageProfile(wake.release(), rate, true);
        return;
    }
    ++stagedRefreshesInFlight;
    auto owned = std::make_shared<std::unique_ptr<NamProfile>>(std::move(wake));
    getProfileLoader().addJob([this, owned, rate, block]
    {
        const bool usable = (*owned)->prepare(rate, block);
        restageProfile(owned->release(), rate, usable);
        --stagedRefreshesInFlight;
    });
}

PluginProcessor::ProfileStatus PluginProcessor::getProfileStatus() const
{
    const juce::ScopedLock sl(profileStatusLock);
    return profileStatus;
}

bool PluginProcessor::isProfileLoaded() const
{
    const juce::ScopedLock sl(profileStatusLock);
    return profileStatus.name.isNotEmpty();
}

bool PluginProcessor::isProfileSwitchIdle() const
{
    return stagedProfile.load() == nullptr && pendingProfile.load() == nullptr
        && stagedRefreshesInFlight.load() == 0
        && incomingProfile == nullptr && ! duckRequested.load() && duckState == DuckState::open;
}

bool PluginProcessor::isPreparedForHost(const NamProfile& profile) const
{
    return juce::exactlyEqual(profile.getPreparedSampleRate(), profileHostSampleRate.load())
        && profile.getPreparedBlockSize() >= profileHostBlockSize.load();
}

bool PluginProcessor::canCrossfadeTo(const NamProfile& next) const noexcept
{
    return profileMode && activeProfile != nullptr && next.isPrepared()
        && next.getLatencySamples() == activeProfile->getLatencySamples()
        && juce::exactlyEqual(next.getPreparedSampleRate(), profilePreparedRate)
        && next.getPreparedBlockSize() >= profilePreparedBlock;
}

void PluginProcessor::takePendingProfile() noexcept
{
    // One swap at a time, never during a duck, and only with somewhere to park the
    // profile it replaces.
    if (incomingProfile != nullptr || duckState != DuckState::open
        || duckRequested.load(std::memory_order_acquire)
        || retiredProfile.load(std::memory_order_acquire) != nullptr)
        return;

    auto* next = pendingProfile.exchange(nullptr, std::memory_order_acq_rel);
    if (next == nullptr)
        return;

    if (! canCrossfadeTo(*next))
    {
        // The mode or the host settings changed after the timer routed it: hand it
        // back, and the timer installs it with a duck instead.
        NamProfile* expected = nullptr;
        if (! pendingProfile.compare_exchange_strong(expected, next, std::memory_order_acq_rel))
            retiredProfile.store(next, std::memory_order_release);   // a newer one replaced it
        pendingNeedsDuck.store(true, std::memory_order_release);
        return;
    }

    // The new profile runs beside the current one: silently until it has settled
    // on the real input, then blended in by applyProfileStage.
    incomingProfile = next;
    swapWarmupRemaining = static_cast<int>(std::ceil(
        juce::jmin(next->getSettleSeconds(), DSPConstants::PROFILE_WARMUP_MAX_S) * profilePreparedRate));
    swapFadeLength = profileCrossfadeSamples(profilePreparedRate);
    swapFadePosition = 0;
}

void PluginProcessor::collectRetiredProfile()
{
    delete retiredProfile.exchange(nullptr, std::memory_order_acq_rel);
}

void PluginProcessor::refreshStagedProfile()
{
    const double rate = profileHostSampleRate.load();
    const int block = profileHostBlockSize.load();
    if (rate <= 0.0 || block <= 0)
        return;

    auto* staged = stagedProfile.exchange(nullptr, std::memory_order_acq_rel);
    if (staged == nullptr)
        return;
    if (isPreparedForHost(*staged))
    {
        restageProfile(staged, rate, true);
        return;
    }

    // A load that read the host settings before prepareToPlay changed them. It is
    // brought up to date on the loader thread: prepare() prewarms the model, too
    // long to hold up the message thread. If the host moves on again meanwhile,
    // the next tick finds it out of date and sends it back. Held by the job, so a
    // job dropped unrun (the destructor) frees it.
    ++stagedRefreshesInFlight;
    auto owned = std::make_shared<std::unique_ptr<NamProfile>>(staged);
    getProfileLoader().addJob([this, owned, rate, block]
    {
        const bool usable = (*owned)->prepare(rate, block);
        restageProfile(owned->release(), rate, usable);
        --stagedRefreshesInFlight;
    });
}

void PluginProcessor::restageProfile(NamProfile* staged, double rate, bool usable)
{
    {
        // A clear or a newer load while it was out of the slot supersedes it. Both
        // bump the request id under this lock, so an empty slot alone can't tell.
        const juce::ScopedLock sl(profileStatusLock);
        if (staged->getRequestId() == profileRequestId.load())
        {
            if (! usable)
            {
                profileStatus.name = {};   // the path stays, so the session remembers it
                profileStatus.loadedPath = {};
                profileStatus.error = NamProfile::unsupportedRateMessage(rate);
            }
            else
            {
                NamProfile* expected = nullptr;
                if (stagedProfile.compare_exchange_strong(expected, staged, std::memory_order_acq_rel))
                    return;
            }
        }
    }
    delete staged;
}

void PluginProcessor::routeStagedProfile()
{
    // A duck already on its way installs whatever is staged.
    if (duckRequested.load(std::memory_order_acquire))
        return;

    // Held while the profile is out of the slot, so a clear can't run in between
    // and then see it come back.
    const juce::ScopedLock sl(profileStatusLock);

    auto* staged = stagedProfile.exchange(nullptr, std::memory_order_acq_rel);
    if (staged == nullptr)
        return;

    const bool ready = isPreparedForHost(*staged);
    if (ready && profileModeInstalled.load(std::memory_order_acquire) && profileEnabled.load()
        && staged->getLatencySamples() == installedIslandDelay.load(std::memory_order_acquire))
    {
        // Same island delay: the audio thread blends into it. A target it hasn't
        // taken yet is superseded.
        delete pendingProfile.exchange(staged, std::memory_order_acq_rel);
        return;
    }

    // Entering profile mode, or a different delay: it goes in with a rebuild.
    NamProfile* expected = nullptr;
    if (! stagedProfile.compare_exchange_strong(expected, staged, std::memory_order_acq_rel))
    {
        delete staged;   // a newer load was staged meanwhile; the next tick routes it
        return;
    }
    if (ready)
        requestDuck();
}

void PluginProcessor::requestDuck()
{
    // The timestamp goes in before the flag is raised, so serviceDuck on another
    // thread can never pair the new flag with an old time and time out at once.
    if (! duckRequested.load(std::memory_order_acquire))
    {
        duckRequestedAtMs.store(juce::Time::getMillisecondCounterHiRes(), std::memory_order_release);
        duckRequested.store(true, std::memory_order_release);
    }
    // Poll quickly while the audio thread fades out. Timer calls belong on the
    // message thread; from anywhere else the next regular tick picks this up.
    if (juce::MessageManager::existsAndIsCurrentThread())
        startTimer(DSPConstants::DUCK_POLL_MS);
}

void PluginProcessor::serviceDuck()
{
    if (! duckRequested.load(std::memory_order_acquire))
        return;

    // An offline render doesn't duck (see updateDuckState): rebuild straight away,
    // as every rebuild did before the duck existed.
    if (isNonRealtime())
    {
        performSwitch();
        return;
    }

    // The audio thread normally reports silence within a block or two. If it
    // doesn't (transport stopped, plugin suspended), nothing is playing, so the
    // rebuild goes ahead anyway.
    const double sampleRate = getSampleRate();
    const double blockMs = sampleRate > 0.0 ? 1000.0 * getBlockSize() / sampleRate : 0.0;
    const double timeoutMs = juce::jmax(static_cast<double>(DSPConstants::DUCK_TIMEOUT_MS), 3.0 * blockMs);
    const bool timedOut = juce::Time::getMillisecondCounterHiRes()
                        - duckRequestedAtMs.load(std::memory_order_acquire) >= timeoutMs;
    if (duckReady.load(std::memory_order_acquire) || timedOut)
        performSwitch();
}

void PluginProcessor::performSwitch()
{
    std::vector<NamProfile*> toFree;
    {
        const juce::ScopedLock callbackLockGuard(getCallbackLock());
        // Lowered before the requests are read, so a clear arriving from another
        // thread after that finds no duck pending and asks for its own; lowered
        // afterwards, it would wipe that clear's duck and leave it unserved.
        duckRequested.store(false, std::memory_order_release);
        duckReady.store(false, std::memory_order_release);
        installRequestedProfile(toFree);
        const double sampleRate = getSampleRate();
        const int hostBlockSize = getBlockSize();
        if (sampleRate > 0.0 && hostBlockSize > 0)
            rebuildOversampling(sampleRate, hostBlockSize);
        rebuildGeneration.fetch_add(1, std::memory_order_acq_rel);
    }

    // Freed outside the lock, so the audio thread waits only for the rebuild itself.
    for (auto* profile : toFree)
        delete profile;
    if (juce::MessageManager::existsAndIsCurrentThread())
        startTimer(DSPConstants::PROFILE_TIMER_MS);
}

void PluginProcessor::installRequestedProfile(std::vector<NamProfile*>& toFree)
{
    // Callers hold the callback lock. This lock, taken after it, makes a clear from
    // another thread land wholly before or after: it either empties the slots read
    // below, or sees the profileModeInstalled written at the end.
    const juce::ScopedLock sl(profileStatusLock);

    // Newest intent wins: a finished load, then a clear, then a blend target the
    // audio thread hasn't taken, then the profile it was fading in.
    NamProfile* next = nullptr;
    bool change = false;

    if (auto* staged = stagedProfile.exchange(nullptr, std::memory_order_acq_rel))
    {
        if (isPreparedForHost(*staged))
        {
            next = staged;
            change = true;
        }
        else
        {
            // Prepared for settings the host has since left: the timer has the
            // loader re-prepare it and routes it again.
            NamProfile* expected = nullptr;
            if (! stagedProfile.compare_exchange_strong(expected, staged, std::memory_order_acq_rel))
                toFree.push_back(staged);   // a newer load arrived meanwhile
        }
    }
    if (clearRequested.exchange(false, std::memory_order_acq_rel))
        change = true;   // with nothing newer staged, next stays nullptr: no profile
    if (auto* pending = pendingProfile.exchange(nullptr, std::memory_order_acq_rel))
    {
        if (change)
        {
            // A newer load or a clear has already decided. Staging this one again
            // would bring it back over that on the next tick.
            toFree.push_back(pending);
        }
        else if (! isPreparedForHost(*pending))
        {
            // Prepared for settings the host has since left: the timer has the
            // loader re-prepare it and routes it again.
            NamProfile* expected = nullptr;
            if (! stagedProfile.compare_exchange_strong(expected, pending, std::memory_order_acq_rel))
                toFree.push_back(pending);   // a newer load arrived meanwhile
        }
        else
        {
            next = pending;
            change = true;
        }
    }
    if (incomingProfile != nullptr)
    {
        if (change)
        {
            toFree.push_back(incomingProfile);
        }
        else
        {
            next = incomingProfile;
            change = true;
        }
        incomingProfile = nullptr;
    }
    if (auto* retired = retiredProfile.exchange(nullptr, std::memory_order_acq_rel))
        toFree.push_back(retired);

    if (change)
    {
        if (activeProfile != nullptr)
            toFree.push_back(activeProfile);
        activeProfile = next;
    }

    // The switch on CLIP: the profile is parked, out of the audio thread's reach,
    // and the chain goes back to the clip type.
    if (! profileEnabled.load() && activeProfile != nullptr)
    {
        if (parkedProfile != nullptr)
            toFree.push_back(parkedProfile);
        parkedProfile = activeProfile;
        activeProfile = nullptr;
    }
    parkedIslandDelay.store(parkedProfile != nullptr && parkedProfile->isPrepared()
                                ? parkedProfile->getLatencySamples() : 0,
                            std::memory_order_release);

    profileMode = activeProfile != nullptr && activeProfile->isPrepared()
               && activeProfile->getNumChannels() > 0;
    profileModeInstalled.store(profileMode, std::memory_order_release);
    installedIslandDelay.store(profileMode ? activeProfile->getLatencySamples() : 0,
                               std::memory_order_release);
    swapWarmupRemaining = 0;
    swapFadePosition = 0;
}

void PluginProcessor::prepareProfilesForHost(double sampleRate, int samplesPerBlock)
{
    // Called from prepareToPlay under the callback lock, with processing stopped:
    // audio-thread state may be touched and a model may be prewarmed here.
    profileHostSampleRate.store(sampleRate);
    profileHostBlockSize.store(samplesPerBlock);
    profilePreparedRate = sampleRate;
    profilePreparedBlock = samplesPerBlock;
    profileRightStep = 1.0f / static_cast<float>(profileCrossfadeSamples(sampleRate));

    std::vector<NamProfile*> toFree;
    bool unsupported = false;
    const auto bringUp = [&](NamProfile* profile) -> NamProfile*
    {
        if (profile == nullptr || isPreparedForHost(*profile) || profile->prepare(sampleRate, samplesPerBlock))
            return profile;
        unsupported = true;   // the host moved to a rate this profile can't run at
        toFree.push_back(profile);
        return nullptr;
    };
    const auto bringUpSlot = [&](std::atomic<NamProfile*>& slot)
    {
        if (auto* profile = bringUp(slot.exchange(nullptr, std::memory_order_acq_rel)))
        {
            NamProfile* expected = nullptr;
            if (! slot.compare_exchange_strong(expected, profile, std::memory_order_acq_rel))
                toFree.push_back(profile);   // a newer one arrived meanwhile
        }
    };
    bringUpSlot(stagedProfile);
    bringUpSlot(pendingProfile);
    incomingProfile = bringUp(incomingProfile);
    activeProfile = bringUp(activeProfile);
    if (unsupported)
    {
        const juce::ScopedLock sl(profileStatusLock);
        profileStatus.name = {};   // the path stays, so the session remembers it
        profileStatus.loadedPath = {};
        profileStatus.error = NamProfile::unsupportedRateMessage(sampleRate);
    }

    // Finish any pending switch the way the timer would, except that nothing fades.
    // prepareToPlay rebuilds with the current settings next, so a flag still asking
    // for a rebuild is stale and must not duck on the next tick. The flags drop
    // first, as in performSwitch, so a clear arriving meanwhile keeps its duck.
    duckRequested.store(false, std::memory_order_release);
    duckReady.store(false, std::memory_order_release);
    pendingNeedsDuck.store(false, std::memory_order_release);
    oversamplingRebuildPending.store(false, std::memory_order_release);
    installRequestedProfile(toFree);
    // No duck is pending now, so the timer can drop back from its quick poll.
    // Timer calls belong on the message thread (see requestDuck).
    if (juce::MessageManager::existsAndIsCurrentThread()
        && getTimerInterval() == DSPConstants::DUCK_POLL_MS)
        startTimer(DSPConstants::PROFILE_TIMER_MS);
    duckState = DuckState::open;
    duckGain = 1.0f;
    seenRebuildGeneration = rebuildGeneration.load(std::memory_order_acquire);
    duckStep = static_cast<float>(1.0 / (DSPConstants::DUCK_FADE_TIME_S * sampleRate));

    for (auto* profile : toFree)
        delete profile;
}

void PluginProcessor::updateDuckState() noexcept
{
    const int generation = rebuildGeneration.load(std::memory_order_acquire);
    if (generation != seenRebuildGeneration)
    {
        seenRebuildGeneration = generation;
        // A rebuild finished. Fade back in only if this thread had started fading
        // out; one that ran while audio wasn't flowing leaves the level alone.
        if (duckState == DuckState::closing || duckState == DuckState::closed)
        {
            duckState = DuckState::opening;
            duckGain = 0.0f;
        }
    }
    if (isNonRealtime())
    {
        // An offline render runs faster than the timer that performs the rebuild,
        // so waiting for it in silence would print that silence into the file many
        // times over. Never duck while bouncing: serviceDuck rebuilds at once
        // instead, and a duck already under way is abandoned at full level.
        if (duckState == DuckState::closing || duckState == DuckState::closed)
        {
            duckState = DuckState::open;
            duckGain = 1.0f;
        }
        return;
    }
    if (duckState == DuckState::open && duckRequested.load(std::memory_order_acquire))
        duckState = DuckState::closing;
}

void PluginProcessor::applyDuckGain(juce::AudioBuffer<float>& buffer) noexcept
{
    if (duckState == DuckState::open)
        return;   // unity: the output stays bit-exact

    const bool closing = duckState == DuckState::closing;
    const int numSamples = buffer.getNumSamples();
    float gain = duckGain;
    for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
    {
        gain = duckGain;
        auto* data = buffer.getWritePointer(ch);
        for (int i = 0; i < numSamples; ++i)
        {
            gain = closing ? juce::jmax(0.0f, gain - duckStep) : juce::jmin(1.0f, gain + duckStep);
            data[i] *= gain;
        }
    }
    duckGain = gain;

    if (closing && duckGain <= 0.0f)
    {
        duckState = DuckState::closed;
        duckReady.store(true, std::memory_order_release);
    }
    else if (! closing && duckGain >= 1.0f)
    {
        duckState = DuckState::open;
    }
}

// =============================================================================
// PR-8: processBlock stage helpers
// =============================================================================

// Whether the legacy input filter (hidden params) is actually shaping the signal (vs. effectively flat).
// High-pass near the subsonic floor and low-pass near Nyquist are treated as
// transparent so a "default" filter still allows true bypass; band-pass always cuts.
bool PluginProcessor::isInputFilterActive() const
{
    return LegacyInputFilter::isActive(pb_filterMode, pb_legacyFilterFreq);
}

float PluginProcessor::effectiveShape() const noexcept
{
    if (legacyFilterParam != nullptr && legacyFilterParam->load() > 0.5f)
        return 0.0f;
    return shapeParam != nullptr ? shapeParam->load() : 0.0f;
}

// Apply the multimode filter at BASE sample rate. setType/setCutoffFrequency are
// RT-safe (no allocation); the SVF recomputes its internal coefficients in place.
void PluginProcessor::applyInputFilter(juce::dsp::AudioBlock<float>& block)
{
    const double baseSampleRate = getSampleRate();

    switch (pb_filterMode)
    {
        case 1:  inputFilter.setType(juce::dsp::StateVariableTPTFilterType::lowpass);  break;
        case 2:  inputFilter.setType(juce::dsp::StateVariableTPTFilterType::bandpass); break;
        default: inputFilter.setType(juce::dsp::StateVariableTPTFilterType::highpass); break;
    }

    if (std::abs(pb_legacyFilterFreq - lastHighPassFreq) > 0.5f &&
        baseSampleRate >= 1000.0 && baseSampleRate <= 500000.0 &&
        pb_legacyFilterFreq >= 1.0f &&
        pb_legacyFilterFreq <= (baseSampleRate * 0.5))
    {
        inputFilter.setCutoffFrequency(pb_legacyFilterFreq);
        lastHighPassFreq = pb_legacyFilterFreq;
    }

    juce::dsp::ProcessContextReplacing<float> ctx(block);
    inputFilter.process(ctx);
}

void PluginProcessor::applyPreHighpass(juce::AudioBuffer<float>& buffer)
{
    pb_inputBlock = juce::dsp::AudioBlock<float>(buffer);
    applyInputFilter(pb_inputBlock);
    shapePre.process(pb_inputBlock);

    pb_oversampledBlock = oversampling
        ? oversampling->processSamplesUp(pb_inputBlock)
        : pb_inputBlock;
}

void PluginProcessor::applyPreCompression(juce::dsp::AudioBlock<float> block)
{
    // Light compression to even out dynamics before distortion.
    // The tamer fades in with the clip (DriveTaper::wet): the clip's dry share is this
    // block, so at 0.5% it has to be the untouched input, or a signal over the threshold
    // drops (3.2 dB at -6 dBFS) the moment the drive engages. EXTREME has no tamer. The
    // share glides across the block from where the amount and EXTREME ramps start to
    // where they end, so automating the knob or toggling EXTREME does not step it.
    // A NAM profile has no clip fade, so its tamer stays at full strength from 0.5%, as
    // it always was.
    const bool profile = profileMode;
    const auto shareAt = [profile](float amount, float extreme)
    {
        const float on = profile ? (amount < DSPConstants::DRIVE_BYPASS_BELOW ? 0.0f : 1.0f)
                                 : DriveTaper::wet(amount);
        return on * (1.0f - extreme);
    };
    const float n = static_cast<float>(pb_numSamples);
    const float shareStart = shareAt(amountRamp.peek(), extremeRamp.peek());
    const float shareEnd   = shareAt(amountRamp.peek() + amountRamp.delta * n,
                                     extremeRamp.peek() + extremeRamp.delta * n);
    if (shareStart <= 0.0f && shareEnd <= 0.0f)
        return;
    const float shareStep = pb_numSamples > 0 ? (shareEnd - shareStart) / n : 0.0f;

    const float thresholdLinear = juce::Decibels::decibelsToGain(DSPConstants::PRE_COMP_THRESHOLD_DB);
    const float ratio = DSPConstants::PRE_COMP_RATIO;
    const float kneeDB = DSPConstants::PRE_COMP_KNEE_DB;
    const float threshDB = DSPConstants::PRE_COMP_THRESHOLD_DB;

    for (size_t sample = 0; sample < pb_numSamples; ++sample)
    {
        const float share = shareStart + shareStep * static_cast<float>(sample);
        for (size_t channel = 0; channel < pb_numChannels && channel < 2; ++channel)
        {
            float* data = block.getChannelPointer(channel);
            const float input = data[sample];
            const float level = std::abs(input);

            float targetGain = 1.0f;
            if (level > thresholdLinear)
            {
                const float inputDB = juce::Decibels::gainToDecibels(level + 1e-6f);
                const float overDB = inputDB - threshDB;

                float grDB = 0.0f;
                if (overDB < kneeDB)
                    grDB = overDB * (overDB / kneeDB) * (1.0f - 1.0f / ratio);
                else
                    grDB = kneeDB * (1.0f - 1.0f / ratio) + (overDB - kneeDB) * (1.0f - 1.0f / ratio);

                targetGain = juce::Decibels::decibelsToGain(-grDB);
            }

            const int ch = static_cast<int>(channel);
            if (targetGain < preCompEnvelope[ch])
                preCompEnvelope[ch] = preCompAttackCoeff * preCompEnvelope[ch] + (1.0f - preCompAttackCoeff) * targetGain;
            else
                preCompEnvelope[ch] = preCompReleaseCoeff * preCompEnvelope[ch] + (1.0f - preCompReleaseCoeff) * targetGain;

            data[sample] = input * (1.0f + share * (preCompEnvelope[ch] - 1.0f));
        }
    }
}

void PluginProcessor::runToneFilter(ToneFilter& filter, float& lastHz, juce::dsp::AudioBlock<float> block)
{
    // A sub-block at a time while the cutoff glides (log2 Hz, pb_toneLogStart by
    // pb_toneLogStep per sample). It always runs (into toneScratch while open), so
    // swinging into range never replays stale memory, and the output crossfades
    // dry -> filtered across the block in which Tone leaves or reaches open.
    if (filter.state == nullptr)
        return;
    // In-place write into the Coefficients object. ProcessorDuplicator's per-channel
    // IIR::Filter holds its own CoefficientsPtr that was initialised from .state in
    // prepare() and aliases the same object — so writing through .state updates the
    // coefficients read by every channel's Filter on the next process() call. No
    // standby-swap is used for the tone filter: the swap exchanges only .state's pointer,
    // which the per-channel Filter does not track. Audio thread is the sole writer and
    // reader, sequenced, so no torn reads are possible.
    // Butterworth Q matches JUCE's default inverseRootTwo used by makeLowPass(sr, freq).
    constexpr double butterworthQ = 0.7071067811865476;
    const size_t numSamples = block.getNumSamples();
    const bool gliding = pb_toneLogStep != 0.0f;
    const float wetStart = pb_toneWetStart, wetEnd = pb_toneWetEnd;
    const bool inPlace = wetStart >= 1.0f && wetEnd >= 1.0f;
    const size_t chans = std::min(block.getNumChannels(), static_cast<size_t>(toneScratch.getNumChannels()));
    const float n = static_cast<float>(numSamples);
    for (size_t s0 = 0; s0 < numSamples; s0 += DSPConstants::TONE_SUBBLOCK)
    {
        const size_t len = std::min(DSPConstants::TONE_SUBBLOCK, numSamples - s0);
        const float mid = static_cast<float>(s0) + 0.5f * static_cast<float>(len);
        const float hz = gliding ? std::exp2(pb_toneLogStart + pb_toneLogStep * mid) : pb_toneTargetHz;
        if (hz != lastHz)
        {
            writeSecondOrderLowPassCoeffs(*filter.state, pb_toneSampleRate, hz, butterworthQ);
            lastHz = hz;
        }

        auto sub = block.getSubBlock(s0, len);
        if (inPlace)
        {
            filter.process(juce::dsp::ProcessContextReplacing<float>(sub));
            continue;
        }
        auto scratch = juce::dsp::AudioBlock<float>(toneScratch).getSubsetChannelBlock(0, chans).getSubBlock(0, len);
        scratch.copyFrom(sub.getSubsetChannelBlock(0, chans));
        filter.process(juce::dsp::ProcessContextReplacing<float>(scratch));
        if (wetStart <= 0.0f && wetEnd <= 0.0f)
            continue;   // open: the filter only stays warm
        for (size_t ch = 0; ch < chans; ++ch)
        {
            float* y = sub.getChannelPointer(ch);
            const float* f = scratch.getChannelPointer(ch);
            for (size_t i = 0; i < len; ++i)
                y[i] += (wetStart + (wetEnd - wetStart) * static_cast<float>(s0 + i) / n) * (f[i] - y[i]);
        }
    }
}

float PluginProcessor::applyDistortionStage(float inputSample, int channel,
                                            float currentGain, float sampleDrive,
                                            float sampleMixAmount, float sampleDistortionParam,
                                            float sampleExtreme)
{
    // Bypass when distortion amount is negligible (< 0.5%)
    if (sampleDistortionParam < DSPConstants::DRIVE_BYPASS_BELOW)
        return inputSample;

    // Update harmonic-density envelope (sub-linear scaling: louder input → fewer harmonics).
    // Clamp the channel index to the envelope array bounds, mirroring the tube-bias guard
    // above and the pre-comp loop — callers iterate to pb_numChannels, which can exceed 2.
    const int densCh = (channel >= 0 && channel < 2) ? channel : 0;
    const float inputLevel = std::abs(inputSample);
    if (inputLevel > harmonicDensityEnvelope[densCh])
        harmonicDensityEnvelope[densCh] = harmonicDensityAttackCoeff * harmonicDensityEnvelope[densCh]
                                         + (1.0f - harmonicDensityAttackCoeff) * inputLevel;
    else
        harmonicDensityEnvelope[densCh] = harmonicDensityReleaseCoeff * harmonicDensityEnvelope[densCh]
                                         + (1.0f - harmonicDensityReleaseCoeff) * inputLevel;

    const float clampedEnv = std::max(0.0f, harmonicDensityEnvelope[densCh]);
    const float harmonicScale = juce::jlimit(DSPConstants::HARMONIC_DENSITY_MIN_SCALE, 1.0f,
                                             1.0f / (1.0f + std::sqrt(clampedEnv)));

    // Normal mode: the curves follow the knob (DriveTaper::voicing, filled for this clip
    // type only); EXTREME keeps today's. sampleExtreme (0 normal .. 1 EXTREME) glides
    // across the block EXTREME toggles in, and everything that differs between the two
    // blends with it, so the switch does not land in one sample.
    const float e = sampleExtreme;
    DriveTaper::Voicing voicing;
    if (e < 1.0f)
    {
        voicing.gentle = 1.0f - e;
        voicing.diodeDepth = DriveTaper::diodeDepth(sampleDistortionParam);
        if (pb_clipType == 2)
        {
            // Exact (a table moves the quantiser's edges), but an exp2 only when the
            // amount has moved since the last sample, never at rest.
            if (sampleDistortionParam != bitStepsAmount)
            {
                bitStepsAmount = sampleDistortionParam;
                bitStepsValue  = DriveTaper::bitCrushSteps(sampleDistortionParam);
            }
            voicing.bitSteps = bitStepsValue + e * (DSPConstants::BIT_CRUSH_STEPS - bitStepsValue);
        }
    }

    // Below unity drive (the bottom of the normal-mode taper) the makeup lifts the
    // output back, so turning down cleans the sound without making it quieter.
    const float distorted = applyStudioDistortion(inputSample, currentGain, sampleDrive,
        pb_clipType, e >= 1.0f ? 1.0f : harmonicScale + e * (1.0f - harmonicScale), channel, voicing)
        * DriveTaper::makeup(sampleDrive);

    // Wet/dry mix (per-sample interpolated to prevent zipper noise). In normal mode the
    // clip fades in over the first 10% of the knob, so 0.5% is the dry signal.
    const float w = DriveTaper::wet(sampleDistortionParam);
    const float wetMix = sampleMixAmount * (e >= 1.0f ? 1.0f : w + e * (1.0f - w));
    return inputSample * (1.0f - wetMix) + distorted * wetMix;
}

PluginProcessor::SampleControls PluginProcessor::advanceSampleControls(float lfoPhaseIncrement) noexcept
{
    SampleControls c;
    c.gain            = inputGainRamp.advance();
    c.drive           = driveRamp.advance();
    c.mix             = distMixRamp.advance();
    c.distortionParam = amountRamp.advance();
    c.push            = extremePushRamp.advance();
    c.extreme         = extremeRamp.advance();

    // Only destinations 0 (distortion) and 3 (mix) are modulated here. Destination 4
    // (output gain) is handled in the output-gain stage; advancing lfoPhase here too
    // would double-advance it and run the tremolo at ~2x rate.
    if (pb_lfoEnabled && pb_lfoPhaseIncrement > 0.0f
        && (pb_lfoDestination == 0 || pb_lfoDestination == 3))
    {
        float sampleLfoValue = generateLFOWaveform(lfoPhase, pb_lfoWaveform);
        if (std::isnan(sampleLfoValue) || std::isinf(sampleLfoValue))
            sampleLfoValue = 0.0f;
        const float sampleLfoMod = sampleLfoValue * pb_lfoSign * pb_lfoDepth / 100.0f;

        if (pb_lfoDestination == 0)
        {
            c.distortionParam = juce::jlimit(0.0f, 100.0f,
                pb_distortionParam + sampleLfoMod * 50.0f);
            c.drive = pb_extremeEnabled ? DriveTaper::legacyDrive(c.distortionParam) * DSPConstants::EXTREME_DRIVE_MULT
                                        : driveTable.drive(c.distortionParam, pb_clipType);
        }
        else if (pb_lfoDestination == 3)
        {
            const float modMix = juce::jlimit(0.0f, 100.0f,
                pb_distMix + sampleLfoMod * 50.0f);
            c.mix = modMix / 100.0f;
        }

        lfoPhase += lfoPhaseIncrement;
        if (lfoPhase >= 1.0f)
            lfoPhase -= 1.0f;
    }
    return c;
}

namespace
{
    // Distortion Amount drives a profile through its input level, the way
    // pushing a pedal harder does: 0% -> -24 dB, 50% -> -6 dB, 100% -> +12 dB.
    // Mix-level material is far hotter than the instrument level most captures
    // expect, so the range sits mostly below unity.
    float profileInputGainDb(float distortionParam) noexcept
    {
        return -24.0f + distortionParam * 0.36f;
    }
}

bool PluginProcessor::canRunProfileStage(int numChannels) const noexcept
{
    // Profile mode is only on once the rebuild to 1x has run, so the island sees
    // the host rate it was prepared for. Block length is no bar: callers run a
    // block longer than the scratch in pieces.
    const auto* profile = activeProfile;
    return profileMode && profile != nullptr && profile->isPrepared() && oversamplingFactor == 1
        && numChannels >= 1 && numChannels <= 2 && numChannels <= profile->getNumChannels()
        && profileScratch.getNumSamples() > 0
        && profileScratch.getNumChannels() >= profileScratchChannels;
}

void PluginProcessor::retireOutgoingProfileIfFaded() noexcept
{
    if (incomingProfile == nullptr || swapWarmupRemaining > 0 || swapFadePosition < swapFadeLength)
        return;
    // Fully faded in: the outgoing profile goes to the timer to be freed.
    retiredProfile.store(activeProfile, std::memory_order_release);
    activeProfile = incomingProfile;
    incomingProfile = nullptr;
}

void PluginProcessor::feedProfileWhileBypassed(const juce::AudioBuffer<float>& buffer) noexcept
{
    // True bypass skips the chain, so without this the island, the model and the
    // dry delays would freeze and, once the amount comes back up, replay whatever
    // they held when bypass began. They run on the real input instead, their
    // outputs discarded, as applyProfileStage's own sub-threshold stretch does.
    const int numSamples = buffer.getNumSamples();
    const int numChannels = buffer.getNumChannels();
    if (! canRunProfileStage(numChannels))
        return;

    // Below the bypass threshold the model hears the input at the bottom of its
    // input-gain curve, as it would on the active path.
    const float inputGain = inputGainRamp.peek() * extremePushRamp.peek()
        * juce::Decibels::decibelsToGain(profileInputGainDb(0.0f));
    // The global dry line takes the captured dry, which exists only when it fits.
    const bool feedGlobalDry = numSamples <= dryBuffer.getNumSamples()
                            && numChannels <= dryBuffer.getNumChannels();
    const int chunk = profileScratch.getNumSamples();
    for (int done = 0; done < numSamples; done += chunk)
    {
        const int n = juce::jmin(chunk, numSamples - done);
        auto* incoming = incomingProfile;
        const bool rightRuns = beginRightChannelChunk();
        for (int i = 0; i < n; ++i)
            nextRightChannelWeight();
        for (int ch = 0; ch < numChannels; ++ch)
        {
            if (ch == 1 && ! rightRuns)
                continue;
            float* modelIn = profileScratch.getWritePointer(scratchModelIn + ch);
            float* out = profileScratch.getWritePointer(scratchActiveOut + ch);
            const float* in = buffer.getReadPointer(ch) + done;
            for (int i = 0; i < n; ++i)
                modelIn[i] = in[i] * inputGain;
            activeProfile->process(ch, modelIn, out, n);
            if (incoming != nullptr)
                incoming->process(ch, modelIn, out, n);
        }

        // A swap under way keeps its clock, so it can't stall until bypass ends.
        if (incoming != nullptr)
        {
            const int warm = juce::jmin(swapWarmupRemaining, n);
            swapWarmupRemaining -= warm;
            swapFadePosition = juce::jmin(swapFadeLength, swapFadePosition + n - warm);
            retireOutgoingProfileIfFaded();
        }

        if (islandDelay <= 0)
            continue;

        // The Distortion Mix dry line takes the stage input and the global dry line
        // the captured dry, both through a scratch copy so the bypass output is untouched.
        std::array<float*, 2> dry {};
        for (int ch = 0; ch < numChannels; ++ch)
        {
            dry[static_cast<size_t>(ch)] = profileScratch.getWritePointer(scratchDry + ch);
            std::copy_n(buffer.getReadPointer(ch) + done, n, dry[static_cast<size_t>(ch)]);
        }
        delayInPlace(distMixDryDelayLine, dry.data(), numChannels, n);
        if (feedGlobalDry)
        {
            for (int ch = 0; ch < numChannels; ++ch)
                std::copy_n(dryBuffer.getReadPointer(ch) + done, n, dry[static_cast<size_t>(ch)]);
            delayInPlace(globalDryDelayLine, dry.data(), numChannels, n);
        }
    }

    // No low band is split off while bypassed, so its line restarts from silence.
    // (Switching Sub Guard on no longer resets it: the line runs warm with the splitter.)
    if (islandDelay > 0)
        subGuardLowDelayLine.reset();
}

bool PluginProcessor::beginRightChannelChunk() noexcept
{
    if (! profileShareMono && profileRightIdle)
    {
        // Back from a rest: channel 1's models run unheard until they have settled
        // on their own input, as an incoming profile does before its crossfade.
        double settle = activeProfile->getSettleSeconds();
        if (incomingProfile != nullptr)
            settle = juce::jmax(settle, incomingProfile->getSettleSeconds());
        profileRightWarmup = static_cast<int>(std::ceil(
            juce::jmin(settle, DSPConstants::PROFILE_WARMUP_MAX_S) * profilePreparedRate));
        profileRightIdle = false;
    }
    else if (profileShareMono && profileRightWeight <= 0.0f)
    {
        profileRightIdle = true;
    }
    return ! profileRightIdle;
}

float PluginProcessor::nextRightChannelWeight() noexcept
{
    if (profileShareMono)
        profileRightWeight = juce::jmax(0.0f, profileRightWeight - profileRightStep);
    else if (profileRightWarmup > 0)
        --profileRightWarmup;
    else
        profileRightWeight = juce::jmin(1.0f, profileRightWeight + profileRightStep);
    return profileRightWeight;
}

bool PluginProcessor::applyProfileStage(float* const* channels) noexcept
{
    const int numSamples = static_cast<int>(pb_numSamples);
    const int numChannels = static_cast<int>(pb_numChannels);
    if (! canRunProfileStage(numChannels))
        return false;

    // A host can hand over a block longer than it prepared for. The profile runs
    // on it in pieces the scratch holds, rather than dropping to the built-in clip
    // type, whose zero latency would put the wet path D ahead of the dry and low
    // band that still wait the island's D.
    const int chunk = profileScratch.getNumSamples();
    for (int done = 0; done < numSamples; done += chunk)
    {
        std::array<float*, 2> piece {};
        for (int ch = 0; ch < numChannels; ++ch)
            piece[static_cast<size_t>(ch)] = channels[ch] + done;
        applyProfileChunk(piece.data(), numChannels, juce::jmin(chunk, numSamples - done));
    }
    return true;
}

void PluginProcessor::applyProfileChunk(float* const* channels, int numChannels, int numSamples) noexcept
{
    auto* profile = activeProfile;

    std::array<float*, 2> modelIn {};
    std::array<float*, 2> activeOut {};
    std::array<float*, 2> incomingOut {};
    for (int ch = 0; ch < numChannels; ++ch)
    {
        const auto idx = static_cast<size_t>(ch);
        modelIn[idx]     = profileScratch.getWritePointer(scratchModelIn + ch);
        activeOut[idx]   = profileScratch.getWritePointer(scratchActiveOut + ch);
        incomingOut[idx] = profileScratch.getWritePointer(scratchIncomingOut + ch);
    }
    float* mix = profileScratch.getWritePointer(scratchMix);
    const float lfoPhaseIncrement = pb_lfoPhaseIncrement / static_cast<float>(oversamplingFactor);

    for (int i = 0; i < numSamples; ++i)
    {
        const auto c = advanceSampleControls(lfoPhaseIncrement);
        // Same bypass threshold as applyDistortionStage. The model keeps running
        // below it so its state stays continuous when the amount comes back up.
        mix[i] = c.distortionParam < 0.5f ? 0.0f : c.mix;
        // EXTREME pushes the profile as it pushes a clip type: the same EXTREME_DRIVE_MULT (+9 dB).
        const float inputGain = c.gain * c.push
            * juce::Decibels::decibelsToGain(profileInputGainDb(c.distortionParam));
        for (size_t ch = 0; ch < static_cast<size_t>(numChannels); ++ch)
            modelIn[ch][i] = channels[ch][i] * inputGain;
    }

    // The dry half of the Distortion Mix blend waits the island's D, so the blend
    // never comb-filters (D is 0 when the host runs at the trained rate).
    std::array<float*, 2> dry {};
    for (int ch = 0; ch < numChannels; ++ch)
    {
        dry[static_cast<size_t>(ch)] = profileScratch.getWritePointer(scratchDry + ch);
        std::copy(channels[ch], channels[ch] + numSamples, dry[static_cast<size_t>(ch)]);
    }
    if (islandDelay > 0)
        delayInPlace(distMixDryDelayLine, dry.data(), numChannels, numSamples);

    // A profile on its way in runs on the same input: silently until it has settled,
    // then blended in linearly. The two outputs are correlated, so a linear blend
    // keeps the level where an equal-power one would bump it.
    auto* incoming = incomingProfile;
    const bool rightRuns = beginRightChannelChunk();
    for (int ch = 0; ch < numChannels; ++ch)
    {
        if (ch == 1 && ! rightRuns)
            continue;
        const auto idx = static_cast<size_t>(ch);
        profile->process(ch, modelIn[idx], activeOut[idx], numSamples);
        if (incoming != nullptr)
            incoming->process(ch, modelIn[idx], incomingOut[idx], numSamples);
    }

    const float activeGain = profile->getOutputGain();
    const float incomingGain = incoming != nullptr ? incoming->getOutputGain() : 0.0f;
    int warmup = swapWarmupRemaining;
    int fadePosition = swapFadePosition;
    for (int i = 0; i < numSamples; ++i)
    {
        float weight = 0.0f;   // the incoming profile's share
        if (incoming != nullptr)
        {
            if (warmup > 0)
            {
                --warmup;
            }
            else
            {
                if (fadePosition < swapFadeLength)
                    ++fadePosition;
                weight = static_cast<float>(fadePosition) / static_cast<float>(swapFadeLength);
            }
        }
        const auto wetOf = [&](size_t ch)
        {
            float wet = activeOut[ch][i] * activeGain * (1.0f - weight);
            if (incoming != nullptr)
                wet += incomingOut[ch][i] * incomingGain * weight;
            return wet;
        };
        const float wet0 = wetOf(0);
        channels[0][i] = dry[0][i] * (1.0f - mix[i]) + wet0 * mix[i];
        if (numChannels > 1)
        {
            // A resting channel 1 has no output of its own, so it is only read
            // while it has a share.
            const float right = nextRightChannelWeight();
            const float wet1 = right > 0.0f ? right * wetOf(1) + (1.0f - right) * wet0 : wet0;
            channels[1][i] = dry[1][i] * (1.0f - mix[i]) + wet1 * mix[i];
        }
    }

    if (incoming != nullptr)
    {
        swapWarmupRemaining = warmup;
        swapFadePosition = fadePosition;
        retireOutgoingProfileIfFaded();
    }
}

bool PluginProcessor::applySubGuardSplit()
{
    // The splitter runs on every active block, Sub Guard on or off, so switching on never
    // starts a cold crossover (an LR48 at 60 Hz rings for tens of ms, longer than the
    // ramp). Its per-sample weight g (0 off, 1 on) decides how much of the split is heard:
    // the drive input is (1 - g) x + g high, the post-drive half and the low band's
    // add-back are scaled by g (applyAutoGainAndISP). g = 0 is the full-range path, g = 1
    // clean low + distorted high, continuous between, with one drive pass per block.
    subGuardSplitter.setTargetFrequency(pb_subGuardFreq);
    pb_subGuardSplitRan = subGuardSplitter.process(pb_oversampledBlock, pb_numChannels, pb_numSamples);
    pb_subGuardActive   = pb_subGuardSplitRan && subGuardSplitter.isEngaged();

    if (!pb_subGuardSplitRan)
    {
        debugHadBufferOverflow.store(true, std::memory_order_relaxed);
        if (subGuardSplitter.isEngaged())
            return false;   // the split is audible but could not run: bail the block
    }
    else if (profileMode && islandDelay > 0)
    {
        // A profile's island delays the drive output by its D; the clean low band waits
        // the same D (warm, like the splitter), so the add-back lines up.
        auto& lowBandBuffer = subGuardSplitter.getLowBand();
        delayInPlace(subGuardLowDelayLine, lowBandBuffer.getArrayOfWritePointers(),
                     static_cast<int>(pb_numChannels), static_cast<int>(pb_numSamples));
    }

    // Drive input: (1 - g) x + g high. Exactly x while off (left untouched) and exactly
    // the high band while fully on.
    if (pb_subGuardActive)
    {
        const float* g = subGuardSplitter.getWeights();
        const auto& highBandBuffer = subGuardSplitter.getHighBand();
        for (size_t channel = 0; channel < pb_numChannels; ++channel)
        {
            auto* x = pb_oversampledBlock.getChannelPointer(channel);
            const auto* high = highBandBuffer.getReadPointer(static_cast<int>(channel));
            for (size_t sample = 0; sample < pb_numSamples; ++sample)
                x[sample] = (1.0f - g[sample]) * x[sample] + g[sample] * high[sample];
        }
    }

    // The drive input's own chain: auto-gain reference, tamer, Clean Boost emphasis,
    // drive, de-emphasis. With Sub Guard on it is the high band, so none of it touches the
    // clean low band, which leaves at its input level.

    // ========== AUTO-GAIN: Measure the drive input's RMS ==========
    // The same band the output RMS is measured on in applyAutoGainAndISP (before the
    // low band is added back): full range with Sub Guard off, the high band with it on,
    // blended by g between. Keeping both envelopes on the same band stops auto-gain from
    // over-boosting the distorted highs — the cause of harshness with Sub Guard engaged.
    // Measured before the tamer, so auto-gain matches the level that came in. Measured
    // after it, auto-gain matched the tamed level, and an input over the tamer's -12 dB
    // threshold came out 3-5 dB quieter as soon as the drive engaged
    // (docs/MEASUREMENTS.md, "Auto-gain on").
    if (pb_autoGainEnabled)
    {
        float inputSumSquares = 0.0f;
        for (size_t ch = 0; ch < pb_numChannels; ++ch)
        {
            const float* data = pb_oversampledBlock.getChannelPointer(ch);
            for (size_t i = 0; i < pb_numSamples; ++i)
                inputSumSquares += data[i] * data[i];
        }
        const float inputRms = std::sqrt(inputSumSquares / (pb_numSamples * pb_numChannels));

        // One-pole follower with asymmetric attack/release.
        if (inputRms > autoGainInputEnvelope)
            autoGainInputEnvelope = autoGainAttackCoeff * autoGainInputEnvelope + (1.0f - autoGainAttackCoeff) * inputRms;
        else
            autoGainInputEnvelope = autoGainReleaseCoeff * autoGainInputEnvelope + (1.0f - autoGainReleaseCoeff) * inputRms;
    }

    applyPreCompression(pb_oversampledBlock);   // the transient tamer

    // Clean Boost pre-emphasis: lift + high-shelf into the distortion (reduces IMD).
    applyCleanBoostEmphasis(pb_oversampledBlock);

    // Per-sample LFO phase increment (oversampled rate: divide by oversamplingFactor)
    const float lfoOversampledPhaseInc = pb_lfoPhaseIncrement / static_cast<float>(oversamplingFactor);

    std::array<float*, 2> channels {};
    for (size_t channel = 0; channel < juce::jmin(pb_numChannels, channels.size()); ++channel)
        channels[channel] = pb_oversampledBlock.getChannelPointer(channel);

    if (! applyProfileStage(channels.data()))
    {
        for (size_t sample = 0; sample < pb_numSamples; ++sample)
        {
            const auto c = advanceSampleControls(lfoOversampledPhaseInc);

            for (size_t channel = 0; channel < pb_numChannels; ++channel)
            {
                auto* channelData = pb_oversampledBlock.getChannelPointer(channel);
                channelData[sample] = applyDistortionStage(channelData[sample],
                    static_cast<int>(channel), c.gain, c.drive, c.mix, c.distortionParam, c.extreme);
            }
        }
    }

    // Clean Boost de-emphasis: complementary high-shelf cut restoring spectral balance.
    applyCleanBoostDeEmphasis(pb_oversampledBlock);
    return true;
}

// Helper method called from audio thread to safely reset DSP state

void PluginProcessor::applyLA2A()
{
    // LA-2A full-band compression (oversampled domain) — simple full-band,
    // no crossover, no wet/dry blend. Called from applyAutoGainAndISP.
    if (!pb_compEnabled || pb_compPeakReduction <= 0.0f)
        return;

    const size_t oversampledNumSamples = pb_oversampledBlock.getNumSamples();
    const int compNumChannels = static_cast<int>(pb_oversampledBlock.getNumChannels());
    const int compNumSamples = static_cast<int>(oversampledNumSamples);

    const float threshold = DSPConstants::COMP_THRESHOLD_MIN_DB +
                          (pb_compPeakReduction * DSPConstants::COMP_THRESHOLD_RANGE_DB / 100.0f);

    const float ratio = (pb_compRatioMode == 0) ? DSPConstants::COMP_RATIO_COMPRESS : DSPConstants::COMP_RATIO_LIMIT;

    const float makeupGainDB = (pb_compMakeupGain - 50.0f) * (DSPConstants::COMP_MAKEUP_RANGE_DB / 50.0f);
    const float makeupGainLinear = juce::Decibels::decibelsToGain(makeupGainDB);

    const float attackCoeff = compAttackCoeffOversampled;
    const float releaseCoeff = compReleaseCoeffOversampled;

    float maxGainReductionDB = 0.0f;

    for (int sampleIdx = 0; sampleIdx < compNumSamples; ++sampleIdx)
    {
        // RMS detection across channels
        float sumSquares = 0.0f;
        for (int ch = 0; ch < compNumChannels; ++ch)
        {
            const float sampleValue = pb_oversampledBlock.getChannelPointer(static_cast<size_t>(ch))[sampleIdx];
            sumSquares += sampleValue * sampleValue;
        }

        const float rms = std::sqrt(sumSquares / compNumChannels);

        compRmsHistory = compRmsHistoryCoeffOversampled * compRmsHistory +
                        (1.0f - compRmsHistoryCoeffOversampled) * rms;

        const float inputLevelDB = juce::Decibels::gainToDecibels(rms + 0.00001f);

        float gainReductionDB = 0.0f;
        if (inputLevelDB > threshold)
        {
            const float overThresholdDB = inputLevelDB - threshold;
            const float kneeWidth = DSPConstants::COMP_KNEE_WIDTH_DB;
            if (overThresholdDB < kneeWidth)
            {
                const float kneeRatio = overThresholdDB / kneeWidth;
                gainReductionDB = overThresholdDB * kneeRatio * (1.0f - 1.0f / ratio);
            }
            else
            {
                gainReductionDB = kneeWidth * (1.0f - 1.0f / ratio) +
                    (overThresholdDB - kneeWidth) * (1.0f - 1.0f / ratio);
            }
        }

        // Optical-cell envelope follower
        const float targetGainReduction = juce::Decibels::decibelsToGain(-gainReductionDB);
        if (targetGainReduction < compEnvelopeState)
            compEnvelopeState = attackCoeff * compEnvelopeState + (1.0f - attackCoeff) * targetGainReduction;
        else
            compEnvelopeState = releaseCoeff * compEnvelopeState + (1.0f - releaseCoeff) * targetGainReduction;

        maxGainReductionDB = juce::jmax(maxGainReductionDB, gainReductionDB);

        // Apply compression character (gain, tube harmonics, makeup, soft clip)
        // per channel — see applyCompressorCharacter().
        for (int ch = 0; ch < compNumChannels; ++ch)
        {
            auto* channelData = pb_oversampledBlock.getChannelPointer(static_cast<size_t>(ch));
            channelData[sampleIdx] = applyCompressorCharacter(
                channelData[sampleIdx], compEnvelopeState, makeupGainLinear);
        }
    }

    currentGainReductionDB.store(maxGainReductionDB, std::memory_order_relaxed);
}

void PluginProcessor::applyAutoGainAndISP(juce::AudioBuffer<float>& buffer)
{
    // ========== AUTO-GAIN COMPENSATION: Measure output RMS and apply compensation ==========
    if (pb_autoGainEnabled)
    {
        // Calculate output RMS for auto-gain compensation (after distortion)
        // Measured before the Sub Guard post-drive high-pass, so it still holds the
        // drive's products below the crossover that the high-pass later removes.
        float outputSumSquares = 0.0f;
        for (size_t ch = 0; ch < pb_numChannels; ++ch)
        {
            const float* data = pb_oversampledBlock.getChannelPointer(ch);
            for (size_t i = 0; i < pb_numSamples; ++i)
                outputSumSquares += data[i] * data[i];
        }
        const float outputRms = std::sqrt(outputSumSquares / (pb_numSamples * pb_numChannels));

        // Update output envelope (one-pole filter with asymmetric attack/release)
        if (outputRms > autoGainOutputEnvelope)
            autoGainOutputEnvelope = autoGainAttackCoeff * autoGainOutputEnvelope + (1.0f - autoGainAttackCoeff) * outputRms;
        else
            autoGainOutputEnvelope = autoGainReleaseCoeff * autoGainOutputEnvelope + (1.0f - autoGainReleaseCoeff) * outputRms;

        // Calculate compensation gain (input/output ratio with safety limits)
        if (autoGainOutputEnvelope > 0.0001f)  // Avoid division by near-zero
        {
            const float rawCompensation = autoGainInputEnvelope / autoGainOutputEnvelope;
            autoGainCompensation = juce::jlimit(DSPConstants::AUTO_GAIN_MIN, DSPConstants::AUTO_GAIN_MAX, rawCompensation);
        }
        else
        {
            autoGainCompensation = 1.0f;  // No signal = no compensation
        }

        // Apply auto-gain compensation to oversampled block
        for (size_t ch = 0; ch < pb_numChannels; ++ch)
        {
            float* data = pb_oversampledBlock.getChannelPointer(ch);
            for (size_t i = 0; i < pb_numSamples; ++i)
                data[i] *= autoGainCompensation;
        }
    }
    else
    {
        // Reset state so re-enabling doesn't cause jumps
        autoGainCompensation = 1.0f;
    }

    // Store final parameter values for next block's interpolation
    // (Ramps retain their final values automatically — no manual writeback needed.)

    // Check for corruption after distortion processing, before downsampling
    bool hasNaN = false;
    bool hasInf = false;
    float maxSample = 0.0f;
    const size_t numSamplesCheck = pb_oversampledBlock.getNumSamples();
    const size_t numChannelsCheck = pb_oversampledBlock.getNumChannels();
    for (size_t ch = 0; ch < numChannelsCheck && !hasNaN && !hasInf; ++ch)
    {
        const float* channelData = pb_oversampledBlock.getChannelPointer(ch);
        for (size_t i = 0; i < numSamplesCheck; ++i)
        {
            const float sample = channelData[i];
            if (std::isnan(sample)) hasNaN = true;
            if (std::isinf(sample)) hasInf = true;
            maxSample = std::max(maxSample, std::abs(sample));
        }
    }

    if (hasNaN || hasInf || maxSample > 10.0f)
    {
        debugHadDistortionCorruption.store(true, std::memory_order_relaxed);
    }

    // REMOVED: DC blocking before downsampling causes instability at 44.1kHz
    // The DC blocking filter at 5Hz with 176.4kHz oversampled rate creates
    // extremely resonant poles that interact badly with the downsampler
    // DC blocking is applied AFTER downsampling via manual one-pole DC blocker

    // ========== TONE FILTER & WAVESHAPER (oversampled domain) ==========
    // Order controlled by Clean Mode toggle to optimize aliasing vs character
    const bool cleanMode = waveshaperCleanParam ? (waveshaperCleanParam->load() > 0.5f) : false;
    // Use modulated frequency for LFO-controlled tone sweeps
    const float toneFreq = pb_modulatedToneFreq;
    const float waveshaperMix = *waveshaperMixParam;

    // The cutoff this block heads for, clamped well below Nyquist, and whether Tone is
    // open (at or above TONE_OPEN_HZ the output takes the unfiltered signal, as before).
    pb_toneSampleRate = currentSampleRate * oversamplingFactor;
    pb_toneTargetHz = juce::jlimit(2000.0f, std::min(20000.0f, (float)(pb_toneSampleRate * 0.45)), toneFreq);
    const float toneTargetLog = std::log2(pb_toneTargetHz);
    pb_toneWetEnd = toneFreq < DSPConstants::TONE_OPEN_HZ ? 1.0f : 0.0f;
    if (lastToneFreq < 0.0f)   // after a reset: start settled, no glide in
    {
        toneLog = toneTargetLog;
        toneWet = pb_toneWetEnd;
    }
    pb_toneWetStart = toneWet;
    pb_toneLogStart = toneLog;
    pb_toneLogStep  = std::abs(toneLog - toneTargetLog) < 1.0e-4f || pb_numSamples == 0
                    ? 0.0f : (toneTargetLog - toneLog) / static_cast<float>(pb_numSamples);
    toneLog = toneTargetLog;
    toneWet = pb_toneWetEnd;

    auto applyToneFilter = [&]() { runToneFilter(toneFilter, lastToneFreq, pb_oversampledBlock); };

    // Lambda for waveshaper processing
    auto applyWaveshaper = [&]() {
        if (waveshaperMix > 0.0f)
    {
        const float wetAmountWS = waveshaperMix / 100.0f;  // 0.0 to 1.0
        const float dryAmountWS = 1.0f - wetAmountWS;

        const size_t wsNumChannels = pb_oversampledBlock.getNumChannels();
        const size_t wsNumSamples = pb_oversampledBlock.getNumSamples();

        for (size_t channel = 0; channel < wsNumChannels; ++channel)
        {
            auto* channelData = pb_oversampledBlock.getChannelPointer(channel);
            for (size_t sample = 0; sample < wsNumSamples; ++sample)
            {
                const float dry = channelData[sample];
                float wet = dry;

                // Stage 1: Gentle pre-emphasis for detail (3x instead of 8x)
                wet *= 3.0f;

                // Stage 2: Smooth tube-like saturation with even harmonics
                const float x2 = wet * wet;  // 2nd harmonic
                wet = wet + (x2 * 0.15f * juce::dsp::FastMathApproximations::tanh(wet));

                // Stage 3: Buttery soft-knee saturation
                const float absWet = std::abs(wet);
                if (absWet > 0.4f)
                {
                    const float excess = absWet - 0.4f;
                    const float compressed = 0.4f + FastMath::tanh(excess * 1.2f) * 0.4f;
                    wet = (wet > 0.0f ? compressed : -compressed);
                }

                // Stage 4: Add smooth 3rd harmonic for richness
                wet = wet + std::sin(wet * 3.0f) * 0.08f;

                // Stage 5: Pleasant tape-like hiss (subtle high-frequency enhancement)
                const float hiss = waveshaperRandom.nextFloat() * 0.003f - 0.0015f;
                wet += hiss * absWet;

                // Stage 6: Gentle wave folding for silky harmonics
                wet = wet + std::sin(wet * 1.5f) * 0.12f;

                // Stage 7: Final smooth saturation
                wet = FastMath::tanh(wet * 0.85f);

                // Stage 8: Subtle asymmetry for analog character
                if (wet > 0.0f)
                    wet *= 0.98f;

                // Blend dry and wet signals
                channelData[sample] = dryAmountWS * dry + wetAmountWS * wet;
            }
        }
        }
    };

    // Apply processing in order based on Clean Mode toggle
    if (cleanMode)
    {
        // CLEAN MODE: Waveshaper → Tone Filter
        // Reduces aliasing by generating harmonics before filtering
        applyWaveshaper();
        applyToneFilter();
    }
    else
    {
        // GRITTY MODE: Tone Filter → Waveshaper (original order)
        // Creates edgier character by adding harmonics after darkening
        applyToneFilter();
        applyWaveshaper();
    }

    applyLA2A();

    // ========== SOFT CLIPPER (ISP Protection) ==========
    // Gentle ceiling at -0.3 dBFS to prevent inter-sample overs from oversampling collapse
    {
        const float thresholdLinear = juce::Decibels::decibelsToGain(DSPConstants::SOFT_CLIP_THRESHOLD_DB);
        const size_t scNumChannels = pb_oversampledBlock.getNumChannels();
        const size_t scNumSamples = pb_oversampledBlock.getNumSamples();

        for (size_t channel = 0; channel < scNumChannels; ++channel)
        {
            auto* data = pb_oversampledBlock.getChannelPointer(channel);
            for (size_t sample = 0; sample < scNumSamples; ++sample)
            {
                const float input = data[sample];
                const float absInput = std::abs(input);

                if (absInput > thresholdLinear)
                {
                    // Soft saturation above threshold
                    const float sign = (input > 0.0f) ? 1.0f : -1.0f;
                    const float excess = absInput - thresholdLinear;
                    const float compressed = thresholdLinear + FastMath::tanh(excess * 2.0f) * (1.0f - thresholdLinear);
                    data[sample] = sign * compressed;
                }
            }
        }
    }

    // ========== SUB GUARD: second half of the crossover on the high band ==========
    // The high band's second high-pass half, after all its nonlinear stages (drive,
    // waveshaper, LA-2A, soft clipper), so the drive's products below the crossover are
    // cut and low + high still sums to an LR48 crossover. The LA-2A therefore sees sub
    // products this then removes; putting it earlier would let the later stages create
    // new ones. The high-pass can lift peaks back over the soft clipper's ceiling; the
    // output limiter still bounds the output. In profile mode this runs on the island's
    // output, the domain the low band (delayed by the same D) is added back in.
    // It runs warm on a copy every block the split ran, and is blended in by g:
    // (1 - g) y + g HP(y), so off is exactly the full-range path.
    if (pb_subGuardSplitRan)
    {
        auto& hpBuffer = subGuardSplitter.getHighBand();   // free since the drive input was built
        for (size_t channel = 0; channel < pb_numChannels; ++channel)
            hpBuffer.copyFrom(static_cast<int>(channel), 0, pb_oversampledBlock.getChannelPointer(channel),
                              static_cast<int>(pb_numSamples));
        subGuardSplitter.processPostDrive(juce::dsp::AudioBlock<float>(hpBuffer)
                                              .getSubBlock(0, pb_numSamples)
                                              .getSubsetChannelBlock(0, pb_numChannels));

        if (pb_subGuardActive)
        {
            // In profile mode the drive input was blended with g(t) but the island
            // delays it by D, so during the 15 ms ramp this blend (and the low add-back
            // below) uses a g D samples ahead of the one that built its input. The
            // crossfade is uneven but continuous, with no click; left as is.
            const float* g = subGuardSplitter.getWeights();
            for (size_t channel = 0; channel < pb_numChannels; ++channel)
            {
                auto* y = pb_oversampledBlock.getChannelPointer(channel);
                const auto* hp = hpBuffer.getReadPointer(static_cast<int>(channel));
                for (size_t sample = 0; sample < pb_numSamples; ++sample)
                    y[sample] = (1.0f - g[sample]) * y[sample] + g[sample] * hp[sample];
            }
        }
    }

    // ========== SUB GUARD: Phase-match low branch to the high branch's tone filter ==========
    // Apply an identical tone LP (with its own state) to the clean low band so both
    // bands share the same magnitude/phase response at the recombine sum. Gated on the
    // same open point as the high-branch tone filter, crossfading with the same weights.
    // Warm and gliding exactly like the high branch's (runToneFilter): an abrupt
    // coefficient change glitches even a bass-only band, since the filter's memory holds
    // values at the signal's level.
    if (pb_subGuardSplitRan && toneFilterLow.state != nullptr)
    {
        auto lowBlockTone = juce::dsp::AudioBlock<float>(subGuardSplitter.getLowBand()).getSubBlock(0, pb_numSamples);
        runToneFilter(toneFilterLow, lastToneLowFreq, lowBlockTone);
    }

    // ========== SUB GUARD: Add clean low band back after all nonlinear processing ==========
    // The clean sub bypasses: auto-gain, waveshaper, compressor, and soft clipper
    // (tone filter is mirrored above for phase coherence at recombine). An LR48 sums
    // flat with both bands in phase, so the recombine is low + high; at DC HP->0 so the
    // sum reduces to the clean low band, keeping absolute bass polarity with the input.
    // Scaled by g, so it fades with the on/off weight. In profile mode this g is D samples
    // ahead of the one that built the drive input (see the post-drive blend above).
    if (pb_subGuardActive)
    {
        const float* g = subGuardSplitter.getWeights();
        for (size_t channel = 0; channel < pb_numChannels; ++channel)
        {
            auto* outputData = pb_oversampledBlock.getChannelPointer(channel);
            const auto* lowData = subGuardSplitter.getLowBand().getReadPointer(static_cast<int>(channel));

            for (size_t sample = 0; sample < pb_numSamples; ++sample)
                outputData[sample] += g[sample] * lowData[sample];
        }
    }

    // Downsample back into original buffer (skip when oversampling is off)
    if (oversampling)
        oversampling->processSamplesDown(pb_inputBlock);

    // NOTE: Waveshaper and LA-2A compression are now in the oversampled domain (before downsampling)
    // This eliminates aliasing from harmonic generation

    // Manual DC blocker - simple one-pole filter that's extremely stable
    // y[n] = x[n] - x[n-1] + R * y[n-1]; R is sample-rate-compensated (see
    // updateSampleRateDependentCoefficients) so the ~3.5Hz corner holds at every
    // rate. Previous fixed 0.9995 drifted the corner up to ~15Hz at 192kHz.
    const float R = dcBlockerR;  // ~3.5Hz cutoff: removes DC without touching sub
    // CRITICAL: Clamp to 2 channels max to prevent array out-of-bounds access
    // (manualDCBlockerPrevInput/Output arrays are fixed size [2])
    const int dcBlockerChannels = juce::jmin(buffer.getNumChannels(), 2);
    for (int ch = 0; ch < dcBlockerChannels; ++ch)
    {
        auto* data = buffer.getWritePointer(ch);
        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            const float input = data[i];
            const float output = input - manualDCBlockerPrevInput[ch] + R * manualDCBlockerPrevOutput[ch];

            // Safety check for NaN/Inf (should never happen with this simple filter)
            if (std::isnan(output) || std::isinf(output))
            {
                data[i] = 0.0f;
                manualDCBlockerPrevOutput[ch] = 0.0f;
            }
            else
            {
                data[i] = output;
                manualDCBlockerPrevOutput[ch] = output;
            }
            manualDCBlockerPrevInput[ch] = input;
        }
    }

    // Free-draw graphic EQ — output-stage tone shaping at base rate. Runs after
    // DC blocking, before the final output-gain stage. Bypassed when flat.
    processGraphicEq(buffer);

    // Apply output gain to the final downsampled result
    // Per-sample LFO for destination 4 (output gain / tremolo) at base sample rate
    for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
    {
        float currentOutputGain = smoothedOutputGain.getNextValue();

        // Per-sample LFO modulation of output gain (destination 4)
        if (pb_perSampleLFO && pb_lfoEnabled && pb_lfoPhaseIncrement > 0.0f && pb_lfoDestination == 4)
        {
            float sampleLfoValue = generateLFOWaveform(lfoPhase, pb_lfoWaveform);
            if (std::isnan(sampleLfoValue) || std::isinf(sampleLfoValue))
                sampleLfoValue = 0.0f;
            const float sampleLfoMod = sampleLfoValue * pb_lfoSign * pb_lfoDepth / 100.0f;

            // Modulate output gain: ±25% swing (±4.5dB tremolo)
            const float modOutGainParam = juce::jlimit(0.0f, 100.0f,
                pb_outGainParam + sampleLfoMod * 25.0f);
            const float modOutGainDB = (modOutGainParam - 50.0f) * 0.18f;
            currentOutputGain = juce::Decibels::decibelsToGain(modOutGainDB);

            // Advance LFO phase at base sample rate
            lfoPhase += pb_lfoPhaseIncrement;
            if (lfoPhase >= 1.0f)
                lfoPhase -= 1.0f;
        }

        for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
        {
            auto* channelData = buffer.getWritePointer(channel);
            channelData[sample] *= currentOutputGain;
        }
    }

    // Update LFO phase for UI display (per-sample destinations update phase in loops above)
    if (pb_perSampleLFO && pb_lfoEnabled)
        lfoPhaseForUI.store(lfoPhase, std::memory_order_relaxed);
}

//==============================================================================
// Free-draw graphic EQ (output-stage peaking bank, base rate)

void PluginProcessor::EqBand::setGainDb(float db) noexcept
{
    // RBJ peaking biquad with the rate's w0 and Q cached; only A changes. Same
    // formula as writePeakFilterCoeffs, in double.
    const double A = std::pow(10.0, (double) db / 40.0);
    const double a0inv = 1.0 / (1.0 + alpha / A);
    b0 = (1.0 + alpha * A) * a0inv;
    b1 = c2 * a0inv;
    b2 = (1.0 - alpha * A) * a0inv;
    a1 = b1;
    a2 = (1.0 - alpha / A) * a0inv;
    appliedDb = db;
}

GraphicEqCurve::Bands PluginProcessor::eqDrawing() const noexcept
{
    GraphicEqCurve::Bands drawn {};
    const bool enabled = eqEnabledParam == nullptr || eqEnabledParam->load() > 0.5f;
    if (enabled)
        for (int i = 0; i < DSPConstants::EQ_NUM_BANDS; ++i)
            drawn[(size_t) i] = eqBandParam[i] ? eqBandParam[i]->load() : 0.0f;
    return drawn;
}

void PluginProcessor::prepareEqBands(const juce::dsp::ProcessSpec& baseSpec)
{
    eqSampleRate = baseSpec.sampleRate;
    eqIdleHoldSamples = (int) std::ceil(DSPConstants::EQ_IDLE_HOLD_S * eqSampleRate);
    eqFitter.prepare(eqSampleRate);

    // Start settled on the current drawing, refitted for this rate, so a session
    // restored before prepare (or a rate change) plays its curve from the first
    // sample without a ramp.
    eqFittedFor = eqDrawing();
    eqFittedGains = eqFitter.fit(eqFittedFor);

    constexpr double twoPi = 6.283185307179586;
    for (int i = 0; i < DSPConstants::EQ_NUM_PEAKS; ++i)
    {
        auto& band = eqBand[i];
        // A peaking band at/above Nyquist is unstable (negative alpha puts the poles
        // on or outside the unit circle), so drop those bands at low base rates
        // rather than writing coefficients that would make the filter diverge.
        band.usable = GraphicEqCurve::peakUsable(i, eqSampleRate);
        const double w0 = twoPi * GraphicEqCurve::peakFreq(i) / eqSampleRate;
        band.alpha = band.usable
                   ? std::sin(w0) / (2.0 * GraphicEqCurve::bandQ(GraphicEqCurve::peakFreq(i), eqSampleRate))
                   : 0.0;
        band.c2 = -2.0 * std::cos(w0);
        band.clear();

        const float g = eqFittedGains[(size_t) i];
        eqGainSmoothed[i].reset(eqSampleRate, DSPConstants::EQ_GAIN_SMOOTH_TIME_S);
        eqGainSmoothed[i].setCurrentAndTargetValue(g);
        band.setGainDb(g);
        band.running = band.usable && std::abs(g) > DSPConstants::EQ_FLAT_EPS_DB;
        band.idleSamples = 0;
    }

    for (auto& edge : eqEdge)
    {
        edge.log2Hz.reset(eqSampleRate, DSPConstants::EQ_GAIN_SMOOTH_TIME_S);
        edge.weight.reset(eqSampleRate, DSPConstants::EQ_GAIN_SMOOTH_TIME_S);
        edge.running = false;
        edge.appliedHz = 0.0;
        edge.clear();
    }
    updateEqEdgeTargets(eqFittedFor, true);
}

void PluginProcessor::updateEqEdgeTargets(const GraphicEqCurve::Bands& drawn, bool snap) noexcept
{
    using namespace DSPConstants;
    for (int k = 0; k < 2; ++k)
    {
        const bool hp = k == 0;
        auto& edge = eqEdge[k];
        const float dot = drawn[(size_t) (hp ? EQ_HP_BAND : EQ_LP_BAND)];
        if (GraphicEqCurve::edgeOn(hp, dot, eqSampleRate))
        {
            const double target = std::log2(GraphicEqCurve::edgeCutoffHz(hp, dot, eqSampleRate));
            if (! edge.running || snap)
            {
                // Starts from silence at its cutoff and fades in (snap: settled).
                edge.clear();
                edge.log2Hz.setCurrentAndTargetValue(target);
                edge.weight.setCurrentAndTargetValue(snap ? 1.0f : 0.0f);
                edge.running = true;
            }
            else
            {
                edge.log2Hz.setTargetValue(target);
            }
            edge.weight.setTargetValue(1.0f);
        }
        else if (snap)
        {
            edge.weight.setCurrentAndTargetValue(0.0f);
            edge.running = false;
            edge.clear();
        }
        else
        {
            edge.weight.setTargetValue(0.0f);   // fades out at its last cutoff, then stops
        }
    }
}

void PluginProcessor::processGraphicEq(juce::AudioBuffer<float>& buffer)
{
    using namespace DSPConstants;
    const int numSamples = buffer.getNumSamples();
    const int numChannels = juce::jmin(buffer.getNumChannels(), 2);
    if (numSamples <= 0 || numChannels <= 0)
        return;

    // Refit when the drawing changed (a drag, automation, a preset, the master
    // bypass). The master bypass fits a flat drawing, so the gains ramp to flat
    // (click-free) while the drawn curve (eqThird params) is left intact.
    const auto drawn = eqDrawing();
    if (drawn != eqFittedFor)
    {
        eqFittedFor = drawn;
        eqFittedGains = eqFitter.fit(drawn);
        updateEqEdgeTargets(drawn, false);
    }

    // Which bands run this block. A band runs while its target or ramp is off 0 dB,
    // then for EQ_IDLE_HOLD_S more so its ringing decays, and is then cleared and
    // stops; a band that starts again therefore starts from silence, not from
    // memory left over from its last use.
    bool anyRunning = false;
    for (int i = 0; i < EQ_NUM_PEAKS; ++i)
    {
        auto& band = eqBand[i];
        const float target = eqFittedGains[(size_t) i];
        eqGainSmoothed[i].setTargetValue(target);
        if (! band.usable)
            continue;

        const bool flat = std::abs(target) <= EQ_FLAT_EPS_DB
                       && std::abs(eqGainSmoothed[i].getCurrentValue()) <= EQ_FLAT_EPS_DB;
        if (! flat)
        {
            band.running = true;
            band.idleSamples = 0;
        }
        else if (band.running && band.idleSamples >= eqIdleHoldSamples)
        {
            band.running = false;
            band.clear();
            eqGainSmoothed[i].setCurrentAndTargetValue(target);
            band.setGainDb(target);
        }
        anyRunning = anyRunning || band.running;
    }
    for (const auto& edge : eqEdge)
        anyRunning = anyRunning || edge.running;

    // Whole-bank bypass while flat — zero CPU and bit-transparent for a fresh
    // instance or a flattened curve.
    if (! anyRunning)
        return;

    float* data[2] = { buffer.getWritePointer(0), numChannels > 1 ? buffer.getWritePointer(1) : nullptr };

    // Coefficients follow the smoothed gains every EQ_SUBBLOCK samples, so a drag
    // or automation moves the curve without zipper steps at the block size.
    for (int start = 0; start < numSamples; start += EQ_SUBBLOCK)
    {
        const int len = juce::jmin(EQ_SUBBLOCK, numSamples - start);
        for (int i = 0; i < EQ_NUM_PEAKS; ++i)
        {
            auto& band = eqBand[i];
            if (! band.running)
                continue;

            const float g = eqGainSmoothed[i].isSmoothing() ? eqGainSmoothed[i].skip(len)
                                                            : eqGainSmoothed[i].getTargetValue();
            if (g != band.appliedDb)
                band.setGainDb(g);
            if (std::abs(g) <= EQ_FLAT_EPS_DB && std::abs(eqGainSmoothed[i].getTargetValue()) <= EQ_FLAT_EPS_DB)
                band.idleSamples += len;

            const double b0 = band.b0, b1 = band.b1, b2 = band.b2, a1 = band.a1, a2 = band.a2;
            for (int ch = 0; ch < numChannels; ++ch)
            {
                float* x = data[ch] + start;
                double s1 = band.s1[ch], s2 = band.s2[ch];
                for (int n = 0; n < len; ++n)
                {
                    const double in = x[n];
                    const double out = b0 * in + s1;
                    s1 = b1 * in - a1 * out + s2;
                    s2 = b2 * in - a2 * out;
                    x[n] = (float) out;
                }
                band.s1[ch] = s1;
                band.s2[ch] = s2;
            }
        }

        for (int k = 0; k < 2; ++k)
        {
            auto& edge = eqEdge[k];
            if (! edge.running)
                continue;

            const double l2 = edge.log2Hz.isSmoothing() ? edge.log2Hz.skip(len) : edge.log2Hz.getTargetValue();
            const double hz = std::exp2(l2);
            if (hz != edge.appliedHz)
            {
                GraphicEqCurve::edgeCoeffs(k == 0, hz, eqSampleRate, edge.c);
                edge.appliedHz = hz;
            }

            float w[EQ_SUBBLOCK];
            for (int n = 0; n < len; ++n)
                w[n] = edge.weight.getNextValue();

            const double b0 = edge.c[0], b1 = edge.c[1], b2 = edge.c[2], a1 = edge.c[3], a2 = edge.c[4];
            for (int ch = 0; ch < numChannels; ++ch)
            {
                float* x = data[ch] + start;
                double s1 = edge.s1[ch], s2 = edge.s2[ch];
                for (int n = 0; n < len; ++n)
                {
                    const double in = x[n];
                    const double out = b0 * in + s1;
                    s1 = b1 * in - a1 * out + s2;
                    s2 = b2 * in - a2 * out;
                    x[n] = (float) (in + (double) w[n] * (out - in));
                }
                edge.s1[ch] = s1;
                edge.s2[ch] = s2;
            }

            // Faded fully out: the output is the input, so it stops without a step.
            if (edge.weight.getTargetValue() == 0.0f && ! edge.weight.isSmoothing())
            {
                edge.running = false;
                edge.clear();
            }
        }
    }
}

void PluginProcessor::clearFiltersSkippedByBypass() noexcept
{
    // True bypass never oversamples, so none of these can be kept warm through it. Left
    // as they were, they ring out what they held on the first active block: a loud sub
    // came back at about -4 dB on silence after a long bypass, from the input filter, the
    // DC blocker, the oversamplers and Sub Guard's crossover together (clearing only some
    // of them made the rest stand out more). The input filter stays warm when bypass
    // runs it, as do pre-drive Shape and the graphic EQ.
    if (! isInputFilterActive())
        inputFilter.reset();
    shapePost.reset();
    subGuardSplitter.reset();
    if (toneFilter.state)
        toneFilter.reset();
    if (toneFilterLow.state)
        toneFilterLow.reset();
    emphasisFilter.reset();
    deEmphasisFilter.reset();
    for (int ch = 0; ch < 2; ++ch)
    {
        manualDCBlockerPrevInput[ch] = 0.0f;
        manualDCBlockerPrevOutput[ch] = 0.0f;
    }
    // In lock-step, as in resetDSPState: the dry instance is phase-locked to the wet one.
    if (oversampling)
        oversampling->reset();
    if (dryOversampling)
        dryOversampling->reset();
}

void PluginProcessor::resetDSPState()
{
    // Reset all filters when loading state to prevent stale coefficients/state
    inputFilter.reset();
    shapePre.reset();
    shapePost.reset();
    // Every Sub Guard section (both halves of both bands) and the coefficient cache, and
    // the on/off weight straight to its target: a load is a discontinuity anyway.
    subGuardSplitter.reset();
    if (subGuardFreqParam != nullptr)
        subGuardSplitter.setTargetFrequency(subGuardFreqParam->load());
    subGuardSplitter.snapWeight();
    if (toneFilter.state)
        toneFilter.reset();
    if (toneFilterLow.state)
        toneFilterLow.reset();
    for (auto& band : eqBand)
        band.clear();

    // Reset envelope states
    preCompEnvelope[0] = 1.0f;
    preCompEnvelope[1] = 1.0f;
    harmonicDensityEnvelope[0] = 0.0f;
    harmonicDensityEnvelope[1] = 0.0f;
    tubeBiasEnvelope[0] = 0.0f;
    tubeBiasEnvelope[1] = 0.0f;
    tapeSaturationEnvelope[0] = 0.0f;
    tapeSaturationEnvelope[1] = 0.0f;
    compEnvelopeState = 1.0f;
    compRmsHistory = 0.0f;
    tubeWarmth = 0.0f;

    // Reset auto-gain compensation state
    autoGainInputEnvelope = 0.0f;
    autoGainOutputEnvelope = 0.0f;
    autoGainCompensation = 1.0f;

    // Reset output limiter state
    outputLimiterEnvelope = 1.0f;  // 1.0 = no gain reduction

    // Reset manual DC blocker
    for (int ch = 0; ch < 2; ++ch)
    {
        manualDCBlockerPrevInput[ch] = 0.0f;
        manualDCBlockerPrevOutput[ch] = 0.0f;
    }

    // Clear both oversamplers in lock-step so the global mix doesn't replay stale tails
    // and the dry path stays phase-matched to the wet. The dry instance is a matched
    // identity round-trip phase-locked to the wet oversampler (see the GLOBAL MIX block
    // in processBlock); resetting only one restarts that path cold against a still-warm
    // counterpart, combing the blend through the warm-up transient. This matters on the
    // live state-restore path (processBlock -> stateNeedsReset), where rebuildOversampling
    // has not just reset both. reset() is allocation-free, so this stays RT-safe.
    if (oversampling)
        oversampling->reset();
    if (dryOversampling)
        dryOversampling->reset();

    // Clear the bypass latency-compensation delay so it doesn't replay stale tails
    bypassLatencyDelay.reset();
    outputPadLine.reset();
    globalDryDelayLine.reset();
    subGuardLowDelayLine.reset();
    distMixDryDelayLine.reset();
    // The profiles' islands restart with the dry lines above, so the wet and dry
    // halves come back in step instead of the island replaying pre-reset audio.
    // prepareProfilesForHost skips a profile already prepared for these settings,
    // so this is the only reset that one gets.
    if (activeProfile != nullptr)
        activeProfile->reset();
    if (incomingProfile != nullptr)
        incomingProfile->reset();

    // Force filter coefficient update on next processBlock by invalidating cache
    lastHighPassFreq = -1.0f;
    lastToneFreq = -1.0f;
    lastToneLowFreq = -1.0f;
}

void PluginProcessor::updateCleanBoostCoefficients(float depth, double sampleRate)
{
    // RT-safe in-place shelf update (same .state contract as SubGuardSplitter::updateCoefficients).
    // depth 0 → flat shelves (transparent); depth 1 → full pre-emphasis boost / de-emphasis cut.
    const double shelfDb = static_cast<double>(depth) * DSPConstants::CLEAN_BOOST_EMPH_DB;
    const double freq = DSPConstants::CLEAN_BOOST_EMPH_FREQ;
    const double q = DSPConstants::CLEAN_BOOST_Q;

    if (emphasisFilter.state != nullptr)
        writeHighShelfCoeffs(*emphasisFilter.state, sampleRate, freq, q, shelfDb);
    if (deEmphasisFilter.state != nullptr)
        writeHighShelfCoeffs(*deEmphasisFilter.state, sampleRate, freq, q, -shelfDb);
}

void PluginProcessor::applyCleanBoostEmphasis(juce::dsp::AudioBlock<float> block)
{
    // Process while engaged OR still fading out; once settled at 0, true-bypass.
    pb_boostProcessedThisBlock =
        pb_cleanBoostOn || smoothedBoostDepth.getCurrentValue() > 0.0f;

    if (!pb_boostProcessedThisBlock)
        return;

    // Block-paced morph (one value per block, like the Sub Guard frequency smoother).
    const float depth = smoothedBoostDepth.skip(static_cast<int>(pb_numSamples));
    if (std::abs(depth - lastBoostDepth) > 1.0e-4f)
    {
        updateCleanBoostCoefficients(depth, pb_oversampledSR);
        lastBoostDepth = depth;
    }

    // Broadband level lift (allowed to get louder — not undone by de-emphasis),
    // scaled by depth so the toggle morphs in click-free.
    const float boostGain = juce::Decibels::decibelsToGain(depth * DSPConstants::CLEAN_BOOST_DB);
    block.multiplyBy(boostGain);

    if (emphasisFilter.state != nullptr)
        emphasisFilter.process(juce::dsp::ProcessContextReplacing<float>(block));
}

void PluginProcessor::applyShapePostDrive()
{
    shapePost.process(pb_oversampledBlock);
}

void PluginProcessor::applyCleanBoostDeEmphasis(juce::dsp::AudioBlock<float> block)
{
    if (!pb_boostProcessedThisBlock)
        return;  // mirrors the emphasis gate so the shelves stay paired

    if (deEmphasisFilter.state != nullptr)
        deEmphasisFilter.process(juce::dsp::ProcessContextReplacing<float>(block));
}

//Add Parameter Definition Here
juce::AudioProcessorValueTreeState::ParameterLayout PluginProcessor::createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;


    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ "inputGain", 1 },
        "Input Gain",
        juce::NormalisableRange<float>(0.0f, 100.0f),
        50.0f));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ "outputGain", 1 },
        "Output Gain",
        juce::NormalisableRange<float>(0.0f, 100.0f),
        50.0f));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ "distortionAmount", 1 },
        "Drive",
        juce::NormalisableRange<float>(0.0f, 100.0f),
        20.0f));  // Default 20 = audible out of the box; 0 is a true bypass (see
                  // applyDistortionStage), so a fresh instance previously did nothing.

    // Legacy param: cutoff/centre of the old multimode input filter, so sessions saved
    // before Shape still sound the same (see LegacyInputFilter.h). It has the knob, and
    // LFO destination 2, only while legacyFilter is on. The ID stays "highPassFreq".
    {
        juce::NormalisableRange<float> filterFreqRange(20.0f, 20000.0f, 1.0f);
        filterFreqRange.setSkewForCentre(1000.0f);
        params.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{ "highPassFreq", 1 },
            "Legacy Filter Freq",
            filterFreqRange,
            DSPConstants::DEFAULT_HIPASS_FREQ));
    }

    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID{ "filterMode", 1 },
        "Legacy Filter Mode",
        juce::StringArray{ "High Pass", "Low Pass", "Band Pass" },
        0));  // Default High Pass (preserves prior behaviour)

    // Shape: bipolar Orange-style voicing (Bark <-> Scoop). Replaces the visible
    // input filter; filterMode/highPassFreq above stay registered for old sessions.
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ "shape", 2 },
        "Shape",
        juce::NormalisableRange<float>(DSPConstants::SHAPE_MIN, DSPConstants::SHAPE_MAX),
        0.0f,
        juce::AudioParameterFloatAttributes()
            .withStringFromValueFunction([](float v, int) { return ShapeFilter::toText(v); })
            .withValueFromStringFunction([](const juce::String& t) { return ShapeFilter::fromText(t); })));

    // The Shape / Legacy switch (Settings > Legacy Filter). Off: the knob is Shape and
    // the legacy filter sits at its transparent default. On: the knob is the v2.3
    // input filter and Shape is Flat. Saved with the session, since it changes the
    // sound; older states choose by whether their legacy filter was doing anything.
    params.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID{ "legacyFilter", 2 },
        "Legacy Filter",
        false));

    // Sub Guard continuous crossover frequency (replaces 808-Safe toggle)
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ "subGuardFreq", 1 },
        "Sub Guard Frequency",
        juce::NormalisableRange<float>(
            0.0f,                                // 0 Hz = OFF (no band-split)
            DSPConstants::SUBGUARD_FREQ_MAX,
            0.1f,  // 0.1 Hz step
            0.5f   // Logarithmic skew for better low-end control
        ),
        DSPConstants::SUBGUARD_FREQ_DEFAULT));  // Default 60 Hz (sub-preserving)

    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID{ "clipType", 1 },
        "Clip Type",
        juce::StringArray{
            "Brutal Fuzz",            // 0: Aggressive hard clipping with analog noise
            "Tube Overdrive",         // 1: Asymmetric tube saturation with harmonics
            "Bit Crusher",            // 2: Digital destruction with sample rate reduction
            "Tape Saturation",        // 3: Analog tape with hysteresis
            "Transformer Saturation", // 4: Heavy harmonic distortion
            "Diode Clipper",          // 5: Asymmetric diode clipping with grit
            "Decimator"               // 6: Extreme digital destruction
        },
        0));

    // LFO parameters
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ "lfoRate", 1 },
        "LFO Rate",
        // Range starts at 0.0 so the default "off" (0.0) is inside the layout. The LFO is
        // gated by lfoEnabled + lfoRate > 0.0f, so any rate > 0 engages it.
        juce::NormalisableRange<float>(0.0f, 10.0f, 0.01f, 0.35f),
        0.0f));  // Default 0 = LFO off

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ "lfoDepth", 1 },
        "LFO Depth",
        juce::NormalisableRange<float>(0.0f, 100.0f, 1.0f),
        0.0f));  // Default 0 = no modulation

    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID{ "lfoWaveform", 1 },
        "LFO Waveform",
        juce::StringArray{ "Sine", "Triangle", "Square", "Saw", "Random" },
        0));  // Default 0 = Sine wave

    params.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID{ "lfoEnabled", 1 },
        "LFO Enable",
        false));  // Default OFF

    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID{ "lfoDestination", 1 },
        "LFO Destination",
        juce::StringArray{
            "Drive",        // 0 (default for backward compatibility)
            "Tone Filter",  // 1
            "Shape",        // 2
            "Blend",        // 3
            "Output Gain"   // 4
        },
        0));  // Default to Drive

    params.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID{ "lfoBpmSync", 1 },
        "LFO BPM Sync",
        false));  // Default OFF - free-running Hz mode

    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID{ "lfoBpmDivision", 1 },
        "LFO BPM Division",
        juce::StringArray{ "1/1", "1/2", "1/4", "1/8", "1/16", "1/32", "1/4T", "1/8T", "1/16T" },
        2));  // Default 1/4 note

    params.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID{ "lfoInvert", 1 },
        "LFO Invert",
        false));  // Default OFF

    // Waveshaper parameter (mix knob 0-100%)
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ "waveshaperMix", 1 },
        "Harmonics",
        juce::NormalisableRange<float>(0.0f, 100.0f, 1.0f),
        0.0f));  // Default 0 = no waveshaping

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ "compPeakReduction", 1 },
        "Peak Reduction",
        juce::NormalisableRange<float>(0.0f, 100.0f, 1.0f),
        0.0f));  // Default 0 = no compression

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ "compMakeupGain", 1 },
        "Comp Makeup Gain",
        juce::NormalisableRange<float>(0.0f, 100.0f, 1.0f),
        50.0f));  // Default 50 = unity gain

    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID{ "compRatio", 1 },
        "Compress/Limit",
        juce::StringArray{ "Compress", "Limit" },
        0));  // Default 0 = Compress (3:1), 1 = Limit (12:1)

    params.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID{ "compEnabled", 1 },
        "Compressor Enable",
        false));  // Default OFF

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ "distMix", 1 },
        "Blend",
        juce::NormalisableRange<float>(0.0f, 100.0f, 1.0f),
        100.0f));  // Default 100 = 100% wet

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ "tone", 1 },
        "Tone",
        juce::NormalisableRange<float>(2000.0f, 20000.0f, 1.0f, 0.5f),  // Skew for better low-end control
        20000.0f));  // Default 20kHz = bright/bypass

    params.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID{ "waveshaperClean", 1 },
        "Clean Mode",
        false));  // Default false = Gritty mode (tone→waveshaper, current behavior)

    params.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID{ "autoGainEnabled", 1 },
        "Auto Gain",
        true));  // Default ON for backward compatibility

    params.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID{ "extremeEnabled", 1 },
        "Extreme",
        false));  // Default OFF

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ "globalMix", 1 },
        "Global Mix",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.1f),
        100.0f));  // Default 100% wet

    params.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID{ "linearPhaseDry", 1 },
        "Linear Phase Dry",
        false));  // Default OFF — preserves existing IIR character and sessions

    // Mono Input. A single-input instrument (a bass or guitar on interface input 1)
    // arrives on a stereo bus with one channel silent, which plays back through one
    // speaker. When on, processBlock copies channel 0 across the others so the
    // source is centred. Default OFF: it collapses the stereo image, and doing that
    // to genuinely stereo material without being asked would be wrong.
    params.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID{ "monoInput", 1 },
        "Mono Input",
        false));

    params.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID{ "cleanBoost", 1 },
        "Clean Boost",
        false));  // Default OFF — pre-emphasis boost in front of the distortion

    // Free-draw graphic EQ master bypass. Default ON; when off, the DSP ramps the
    // applied gains to flat (click-free) while the drawn curve params are kept.
    params.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID{ "eqEnabled", 1 },
        "EQ Enabled",
        true));

    // Free-draw graphic EQ — the drawn level (dB) at each 1/3-octave centre; the
    // processor fits the band gains from these. Default flat (0 dB), so a fresh
    // instance bypasses the whole bank. Automatable + saved in state. Added after
    // v2.3, hence version hint 2.
    for (int i = 0; i < DSPConstants::EQ_NUM_BANDS; ++i)
        params.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{ eqBandParamId(i), 2 },
            "EQ " + eqBandName(i),
            juce::NormalisableRange<float>(DSPConstants::EQ_DRAW_MIN_DB,
                                            DSPConstants::EQ_DRAW_MAX_DB, 0.01f),
            0.0f));

    return { params.begin(), params.end() };
}

//==============================================================================
// This creates new instances of the plugin..
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new PluginProcessor();
}
