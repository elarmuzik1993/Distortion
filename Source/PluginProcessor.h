/*
  ==============================================================================

    This file contains the basic framework code for a JUCE plugin processor.

  ==============================================================================
*/

#pragma once

#include <memory>

#include <JuceHeader.h>
#include <juce_dsp/juce_dsp.h>
#include "ShapeFilter.h"
#include "DriveTaper.h"
#include "GraphicEqCurve.h"
#include "SubGuardSplitter.h"
#include "LinearRamp.h"
#include <atomic>
#include <array>
#include "Diagnostics/DiagnosticsSink.h"
#include "Diagnostics/ReportStore.h"
#include "Diagnostics/ReportSender.h"
#include "Diagnostics/CurlTransport.h"
#include "Diagnostics/PingSender.h"
#include "Nam/NamProfile.h"
#include "Nam/ProfileLibrary.h"
#include "RandomizeHistory.h"

//==============================================================================
// DSP Constants - Centralized configuration for audio processing algorithms
//==============================================================================
namespace DSPConstants
{
    // Sub Guard crossover constants (SUBGUARD_*) live in SubGuardSplitter.h.

    // Manual one-pole DC blocker corner (applied after downsampling, at base rate).
    // Kept constant across sample rates by deriving R = exp(-2*pi*fc/fs) per rate.
    constexpr float DC_BLOCKER_CUTOFF_HZ = 3.5f;             // ~R=0.9995 at 44.1kHz

    // LA-2A Compressor optical cell simulation (time constants in seconds)
    constexpr float COMP_ATTACK_TIME_S = 0.010f;              // 10ms attack (fast optical response)
    constexpr float COMP_RELEASE_TIME_S = 0.500f;             // 500ms release (slow optical decay)
    constexpr float COMP_KNEE_WIDTH_DB = 2.0f;                // Soft knee for smooth compression
    constexpr float COMP_THRESHOLD_MIN_DB = -60.0f;           // Minimum threshold
    constexpr float COMP_THRESHOLD_RANGE_DB = 60.0f;          // Full range: -60dB to 0dB
    constexpr float COMP_MAKEUP_RANGE_DB = 12.0f;             // ±12dB makeup gain range
    constexpr float COMP_RATIO_COMPRESS = 3.0f;               // 3:1 compression ratio
    constexpr float COMP_RATIO_LIMIT = 12.0f;                 // 12:1 limiting ratio
    constexpr float COMP_RMS_HISTORY_TIME_S = 0.100f;         // 100ms RMS smoothing for program-dependent behavior
    constexpr float COMP_TUBE_BLEND = 0.15f;                  // 15% tube harmonic blend
    constexpr float COMP_TUBE_DRIVE = 1.5f;                   // Tube saturation drive amount

    // Compressor output soft clip (replaces blanket tanh)
    constexpr float COMP_SOFT_CLIP_THRESHOLD = 0.891f;        // -1dBFS threshold (transparent below)
    constexpr float COMP_SOFT_CLIP_HEADROOM = 0.109f;         // Remaining headroom to 1.0

    // Default parameter values
    constexpr float DEFAULT_HIPASS_FREQ = 20.0f;              // Default hi-pass filter frequency (subsonic only)
    constexpr float HIPASS_TRANSPARENT_MAX_FREQ = 25.0f;      // High-pass at/below this counts as flat
    constexpr float LOWPASS_TRANSPARENT_MIN_FREQ = 19000.0f;  // Low-pass at/above this counts as flat

    // Oscilloscope configuration
    constexpr int SCOPE_BUFFER_SIZE = 2048;                   // Circular buffer size for waveform display
    constexpr int SCOPE_UPDATE_DECIMATION = 2;                // Update every 2 samples to reduce CPU
    constexpr int SCOPE_DISPLAY_POINTS = 512;                 // Number of points to draw
    constexpr int SCOPE_TRIGGER_MARGIN = 256;                 // Extra samples for trigger search
    constexpr int SCOPE_REFRESH_RATE_HZ = 30;                 // UI refresh rate

    // Gain reduction meter
    constexpr int METER_REFRESH_RATE_HZ = 30;                 // UI refresh rate
    constexpr float METER_MAX_DB = 20.0f;                     // Maximum gain reduction display range

    // Parameter smoothing times (in seconds)
    constexpr double GAIN_SMOOTH_TIME_S = 0.02;               // 20ms for gain changes

    // Free-draw graphic EQ: EQ_* live in GraphicEqCurve.h.

    // Pre-distortion transient tamer (hardcoded, always-on)
    constexpr float PRE_COMP_ATTACK_TIME_S = 0.001f;         // 1ms attack (catches transients)
    constexpr float PRE_COMP_RELEASE_TIME_S = 0.050f;        // 50ms release (preserves punch)
    constexpr float PRE_COMP_THRESHOLD_DB = -12.0f;          // -12dB threshold
    // Tone filter: at or above this the output takes the unfiltered signal ("open");
    // while the cutoff glides its coefficients are rewritten every TONE_SUBBLOCK samples.
    constexpr float  TONE_OPEN_HZ  = 19500.0f;
    constexpr size_t TONE_SUBBLOCK = 32;
    // EXTREME: drive +9 dB (x2.818), clip types and profiles alike. Was +12 dB (x4)
    // until a listening pass found it too hot.
    constexpr float EXTREME_DRIVE_DB = 9.0f;
    constexpr float EXTREME_DRIVE_MULT = 2.8183829f;         // 10^(EXTREME_DRIVE_DB / 20)
    constexpr float PRE_COMP_RATIO = 2.5f;                   // 2.5:1 ratio (light compression)
    constexpr float PRE_COMP_KNEE_DB = 6.0f;                 // 6dB soft knee

    // Soft clipper for ISP protection (before downsampling)
    constexpr float SOFT_CLIP_THRESHOLD_DB = -0.3f;          // -0.3 dBFS ceiling
    constexpr float SOFT_CLIP_KNEE_DB = 0.5f;                // 0.5 dB soft knee

    // Sub-linear harmonic density control (always-on for clip types 1,3,4)
    // Prevents 2-5 kHz harshness at high input levels
    constexpr float HARMONIC_DENSITY_ATTACK_TIME_S = 0.002f;   // 2ms attack (fast response)
    constexpr float HARMONIC_DENSITY_RELEASE_TIME_S = 0.030f;  // 30ms release (smooth decay)
    constexpr float HARMONIC_DENSITY_EPSILON = 0.01f;          // Minimum threshold for sqrt
    constexpr float HARMONIC_DENSITY_MIN_SCALE = 0.1f;         // 10% minimum harmonic strength

    // Auto-gain compensation (maintains consistent perceived loudness)
    constexpr float AUTO_GAIN_ATTACK_TIME_S = 0.005f;          // 5ms attack (track transients)
    constexpr float AUTO_GAIN_RELEASE_TIME_S = 0.100f;         // 100ms release (prevent pumping)
    constexpr float AUTO_GAIN_MIN = 0.1f;                      // -20dB minimum compensation
    constexpr float AUTO_GAIN_MAX = 4.0f;                      // +12dB maximum compensation

    // Clean Boost (toggle): level lift + high-shelf pre-emphasis in front of the
    // distortion, with a complementary high-shelf de-emphasis after the clipper.
    // Suppressing lows entering the nonlinearity reduces intermodulation distortion;
    // the de-emphasis restores spectral balance so only the saturation character changes.
    constexpr float CLEAN_BOOST_DB = 6.0f;                     // broadband level lift into the clipper
    constexpr float CLEAN_BOOST_EMPH_FREQ = 700.0f;            // high-shelf corner (Tube-Screamer territory)
    constexpr float CLEAN_BOOST_EMPH_DB = 5.0f;                // shelf tilt depth (pre boost / post cut)
    constexpr float CLEAN_BOOST_Q = 0.7071067811865476f;       // shelf Q
    constexpr double CLEAN_BOOST_SMOOTH_TIME_S = 0.02;         // 20ms click-free toggle morph

    // Tube bias envelope (simulates cathode bias shift under sustained signal)
    constexpr float TUBE_BIAS_ATTACK_TIME_S = 0.003f;         // 3ms attack
    constexpr float TUBE_BIAS_RELEASE_TIME_S = 0.080f;        // 80ms release
    constexpr float TUBE_BIAS_MOD_DEPTH = 0.15f;              // Modulates clip threshold 0.85→0.70

    // Tape hysteresis envelope (simulates magnetic saturation stiffening)
    constexpr float TAPE_HYSTERESIS_ATTACK_TIME_S = 0.005f;   // 5ms attack
    constexpr float TAPE_HYSTERESIS_RELEASE_TIME_S = 0.100f;  // 100ms release
    constexpr float TAPE_HYSTERESIS_MOD_DEPTH = 0.2f;         // Modulates compression knee 0.7→0.5

    // Clip type output normalization (calibrated for equal RMS at drive=3.0, input=0.5)
    // These values compensate for level differences between algorithms
    constexpr float CLIP_NORM_BRUTAL_FUZZ = 0.82f;        // Type 0: loudest, needs attenuation
    constexpr float CLIP_NORM_TUBE_OVERDRIVE = 1.05f;     // Type 1: slightly quiet
    constexpr float CLIP_NORM_BIT_CRUSHER = 0.90f;        // Type 2: moderate
    constexpr float CLIP_NORM_TAPE_SATURATION = 1.00f;    // Type 3: reference level
    constexpr float CLIP_NORM_TRANSFORMER = 0.88f;        // Type 4: slightly hot
    constexpr float CLIP_NORM_DIODE_CLIPPER = 1.30f;      // Type 5: quietest, needs boost
    constexpr float CLIP_NORM_DECIMATOR = 0.95f;          // Type 6: close to reference

    // Output limiter (final safety, always-on, stereo-linked)
    constexpr float OUTPUT_LIMITER_THRESHOLD_DB = -0.5f;       // -0.5 dBFS ceiling (safe headroom)
    constexpr float OUTPUT_LIMITER_ATTACK_TIME_S = 0.0005f;    // 0.5ms attack (catch transients)
    constexpr float OUTPUT_LIMITER_RELEASE_TIME_S = 0.050f;    // 50ms release (preserve punch)
    constexpr float OUTPUT_LIMITER_KNEE_DB = 1.0f;             // 1dB soft knee (transparent onset)
    constexpr float OUTPUT_LIMITER_CLAMP_SOFTNESS_DB = 1.0f;   // soft zone below ceiling for the hard backstop

    // NAM profiles (Source/Nam/ResamplingIsland.h; the latency plan is updateLatencyPlan)
    constexpr double PROFILE_RESERVE_MODEL_RATE = 48000.0;   // the latency reserve assumes a 48 kHz model
    constexpr double PROFILE_WARMUP_MAX_S = 0.100;           // longest silent warm-up before a crossfade
    constexpr double PROFILE_CROSSFADE_TIME_S = 0.030;       // profile-to-profile blend
    constexpr double DUCK_FADE_TIME_S = 0.010;               // fade out, and back in, around a rebuild
    constexpr int    DUCK_POLL_MS = 10;                      // timer interval while a duck is pending
    constexpr int    DUCK_TIMEOUT_MS = 200;                  // rebuild anyway when audio isn't flowing
    constexpr int    PROFILE_TIMER_MS = 50;                  // the processor timer's normal interval
    constexpr int    PROFILE_OFFLINE_WAIT_MS = 10000;        // longest an offline prepare waits for a load
}

// Forward declarations for test classes
#if JUCE_DEBUG
class DistortionDSPTests;
class CompressionDSPTests;
class CleanBoostTests;
class LFOTests;
class ProcessBlockTests;
class ParameterTests;
class SampleRateTests;
class ThreadSafetyTests;
class StateIOTests;
class GoldenAudioTests;
class HarmonicDensityTests;
class OutputLimiterTests;
class NormalizationTests;
class StatefulDistortionTests;
class DryWetAlignmentTests;
class RTCleanOversamplingTest;
class CoefficientPropagationTest;
class ProcessBlockDecompTest;
#endif

class PluginProcessor : public juce::AudioProcessor,
                        private juce::AsyncUpdater,
                        private juce::Timer,
                        private juce::AudioProcessorValueTreeState::Listener
{
#if JUCE_DEBUG
    // Grant test classes access to private members for unit testing
    friend class DistortionDSPTests;
    friend class CompressionDSPTests;
    friend class CleanBoostTests;
    friend class LFOTests;
    friend class LFOBpmSyncTests;
    friend class ProcessBlockTests;
    friend class ParameterTests;
    friend class SampleRateTests;
    friend class ThreadSafetyTests;
    friend class StateIOTests;
    friend class GraphicEqTests;
    friend class GoldenAudioTests;
    friend class HarmonicDensityTests;
    friend class OutputLimiterTests;
    friend class NormalizationTests;
    friend class StatefulDistortionTests;
    friend class DryWetAlignmentTests;
    friend class RTCleanOversamplingTest;
    friend class CoefficientPropagationTest;
    friend class ProcessBlockDecompTest;
    friend class NamProfileTests;
    friend class ProfileLibraryTests;
    friend class ShapeProcessorTests;
    friend class GentleCurveTests;
    friend class GentleDriveTests;
#endif

public:
    //==============================================================================
    PluginProcessor();
    ~PluginProcessor() override;

    //==============================================================================
    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;


#ifndef JucePlugin_PreferredChannelConfigurations
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
#endif

    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    // Host bypass: none of the chain runs, but the audio still arrives the reported
    // latency late, as the host's delay compensation expects.
    void processBlockBypassed(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;  // keep the double overload visible

    //==============================================================================
    // Bug reporting (USE-53)
    bool  areBugReportsEnabled() const noexcept { return bugReportsEnabled.load(); }
    void  setBugReportsEnabled (bool on) noexcept { bugReportsEnabled.store (on); }
    // Always sends (the Send action IS the consent); does NOT check bugReportsEnabled.
    // Returns the queued report, or {} when the message is blank or nothing was written.
    juce::File submitUserReport (const juce::String& message);

    // What the Report a Bug dialog shows for the file submitUserReport returned:
    // gone from the queue = sent; still queued while a drain runs = sending;
    // still queued after = saved, sent at a later launch.
    enum class UserReportStatus { notSaved, sending, sent, saved };
    UserReportStatus userReportStatus (const juce::File& report) const;

    // Queues the session's auto report at the first bad block, so a host that crashes
    // still leaves it on disk; teardown only refreshes its counts. The timer calls this
    // (message thread); public so tests can run it without a message loop.
    void  pollDiagnostics();
    diag::DiagnosticsSink& diagnosticsSink() noexcept { return sink; }

    // Test seam: redirect the report pipeline to a custom dir + transport (no network,
    // no appdata writes). Call right after construction in unit tests.
    void  initDiagnosticsForTesting (const juce::File& reportsDirectory, diag::ITransport& transport);

    //==============================================================================
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override;

    //==============================================================================
    const juce::String getName() const override;

    bool acceptsMidi() const override;
    bool producesMidi() const override;
    bool isMidiEffect() const override;
    double getTailLengthSeconds() const override;

    //==============================================================================
    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override;
    void changeProgramName(int index, const juce::String& newName) override;

    //==============================================================================
    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    // State schema versioning. Bump currentStateVersion whenever the serialized
    // layout changes in a way that needs a migration, and add the corresponding
    // step in migrateState(). State saved before this stamp existed carries no
    // attribute and is treated as version 0 (the bare/legacy format).
    static constexpr const char* stateVersionAttribute = "stateVersion";
    // 5: Distortion Amount on the per-clip taper (DriveTaper.h); older knob positions are
    //    moved to the one that gives their old drive.
    static constexpr int currentStateVersion = 5;

    // Reads the schema version from a freshly-restored state element and applies
    // any migrations needed to bring the live parameter tree up to
    // currentStateVersion, then stamps the tree with the current version. Must be
    // called AFTER replaceState so the parameters being migrated exist.
    void migrateState(const juce::XmlElement& xmlState);

    // Graphic EQ params, the drawn level (dB) at each 1/3-octave centre. New IDs
    // since state version 4: the v2.3 bank's eqBand0..11 were band gains on other
    // frequencies, so reusing those IDs would point old automation lanes at the
    // wrong band.
    static juce::String eqBandParamId(int band) { return "eqThird" + juce::String(band); }
    // A band's centre as text: "31.5 Hz", "100 Hz", "1.25 kHz", "20 kHz".
    static juce::String eqBandName(int band)
    {
        const float hz = DSPConstants::EQ_FREQS[band];
        const bool kilo = hz >= 1000.0f;
        return juce::String(kilo ? hz / 1000.0f : hz, 2).trimCharactersAtEnd("0").trimCharactersAtEnd(".")
             + (kilo ? " kHz" : " Hz");
    }

    //==============================================================================
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    juce::AudioProcessorValueTreeState parameters;
    void fillScopeBuffer(juce::AudioBuffer<float>& destBuffer);
    void pushSampleToScope(float left, float right);
    void applyLA2ACompression(juce::AudioBuffer<float>& buffer,
        float peakReduction,
        float makeupGain,
        int ratioMode);
    void requestOversamplingRebuild(int stages);

    // Atomic gain reduction for UI meter (in dB) - public for UI access
    std::atomic<float> currentGainReductionDB{ 0.0f };
    std::atomic<float> phaseCorrelation{ 1.0f };  // Phase correlation for UI meter (-1.0 to +1.0)

    // True once one channel has carried signal while the other stayed silent for
    // long enough that it is very unlikely to be musical content. Purely a UI hint
    // for the Mono Input control - it never changes the audio, because a
    // hard-panned source is legitimately silent on one side and collapsing it
    // unasked would wreck a mix.
    std::atomic<bool> monoSourceDetected{ false };
    int monoDetectBlocks = 0;   // audio thread only; consecutive one-sided blocks
    std::atomic<float> lfoPhaseForUI{ 0.0f };     // LFO phase (0-1) for UI arc animation

    // Real-time safe debug flags (atomic, no logging in audio thread) - public for test access
    std::atomic<bool> debugHadNaN{false};
    std::atomic<bool> debugHadBufferOverflow{false};
    std::atomic<bool> debugHadDistortionCorruption{false};
    std::atomic<bool> debugHadUnexpectedSampleRateChange{false};

    //==============================================================================
    // NAM profile (prototype). A loaded .nam model replaces the built-in clip type
    // as the distortion stage. While one is loaded the chain runs at 1x and the
    // model runs at its trained rate inside a ResamplingIsland.
    struct ProfileStatus
    {
        juce::String name;                // loaded profile, empty when none
        juce::String path;                // requested file (kept if loading failed)
        juce::String loadedPath;          // the file `name` came from; a failed load leaves it
        juce::String error;               // last load error, empty if none
        juce::String fingerprint;         // ProfileLibrary::fingerprint of the file; the session's until a load succeeds
        double expectedSampleRate = 0.0;  // the rate the profile was trained at
        bool loading = false;

        // The profile the engine has or is about to have: the one loading, else the
        // one loaded. Not `path`: after a failed load that names the broken file
        // while the old profile plays on.
        juce::String currentPath() const { return loading ? path : loadedPath; }
    };

    // Message thread. Loads on a background thread; the timer then installs it:
    // a crossfade from the current profile, or a duck around the rebuild into or
    // out of profile mode.
    // A fingerprint (from a saved session) lets a missing file be found in the
    // profile library instead, by content.
    void loadProfileAsync(const juce::File& file, const juce::String& fingerprint = {});
    // Loads on the calling thread (never the audio thread) and stages the profile;
    // the next timer tick or prepareToPlay installs it. For offline tools and
    // tests. Returns false and records the error on failure.
    bool loadProfileBlocking(const juce::File& file, const juce::String& fingerprint = {});
    void clearProfile();
    // The CLIP / NAM switch: whether a loaded profile plays or the clip type does.
    // Off, the profile is parked (held, never run, so it costs no CPU) and the
    // chain goes back to the clip type and the user's oversampling through a duck.
    // On, the parked profile is re-prepared on the loader thread, so it starts
    // from rest rather than replaying the state it held, then installed with a
    // duck. Any load turns it back on; a clear too. Saved with the session
    // (namProfileEnabled), never in the parameter tree, so presets don't move it.
    // Message thread or a host thread.
    void setProfileEnabled(bool shouldPlay);
    bool isProfileEnabled() const noexcept { return profileEnabled.load(); }
    // The path of the profile the last clear dropped (empty if none), so the
    // switch can bring it back: see ProfileLibrary::profileToResume.
    juce::String getLastClearedProfile() const;
    ProfileStatus getProfileStatus() const;
    bool isProfileLoaded() const;
    // True when no profile switch is in flight: nothing staged or pending, no
    // crossfade, no duck. Reads audio-thread state, so tools and tests call it
    // between processBlock calls.
    bool isProfileSwitchIdle() const;

    static constexpr const char* profilePathAttribute = "namProfilePath";
    static constexpr const char* profileFingerprintAttribute = "namProfileFingerprint";
    static constexpr const char* profileEnabledAttribute = "namProfileEnabled";

    // The library the editor browses and imports into, and where a session whose
    // profile file is missing looks for it by content. ProfileLibrary::defaultRoot()
    // in the plugin; unit-test builds start with none, and tests point it at a
    // scratch folder.
    ProfileLibrary getProfileLibrary() const;
    void setProfileLibraryRoot(const juce::File& root);

    // Folders the user linked (settings' profileFolders): listed with the library,
    // read in place. The editor sets them; the plugin also reads them from
    // settings at construction. The cache keeps linked profiles a session used.
    void setLinkedProfileFolders(const juce::Array<juce::File>& folders);
    juce::Array<juce::File> getLinkedProfileFolders() const;
    void setProfileCacheRoot(const juce::File& cacheRoot);

    // Randomize / Mutate back and forward. Here rather than in the editor so it
    // outlives the window. Message thread only; never saved with the session.
    RandomizeHistory& getRandomizeHistory() noexcept { return randomizeHistory; }

    // The profile a new instance starts with: the last one chosen in an editor,
    // read from settings.xml (lastProfile), or on a fresh install the default
    // factory profile; none while Settings > Recall Profile is off. Plugin and
    // standalone builds only (ProfileLibrary::startupProfile). It loads at the first
    // prepareToPlay, and only if no session was restored and nothing was loaded
    // or cleared before then, so a saved project always decides for itself.
    void setStartupProfile(const juce::File& file) { startupProfile = file; }

    // Test seam: seeds the drive's noise (distortionRandom, which also feeds the LFO's
    // Random waveform) and the waveshaper's hiss (waveshaperRandom). Both are seeded
    // from the clock by default, so two renders with the drive on never match; seeding
    // makes them byte-identical. Call before processing starts, not during playback.
    void seedNoiseForTesting(juce::int64 seed)
    {
        distortionRandom.setSeed(seed);
        waveshaperRandom.setSeed(seed + 1);
    }

private:
    // --- Bug reporting (USE-53) ---
    std::atomic<bool>                   bugReportsEnabled { true };   // default ON (opt-out)
    diag::DiagnosticsSink               sink;                         // RT-safe anomaly counters
    diag::CurlTransport                 defaultTransport;             // real HTTPS transport (production)
    std::unique_ptr<diag::ReportStore>  reportStore;                  // null until pipeline built
    std::unique_ptr<diag::ReportSender> reportSender;
    std::unique_ptr<juce::Timer>        drainTimer;                   // deferred launch drain (production)
    std::unique_ptr<diag::PingSender>   pingSender;                   // launch-ping companion (USE-53)
    juce::String                        installId;

    // The auto report queued by pollDiagnostics(). The lock covers the Linux case where
    // the timer runs on JUCE's own thread alongside the destructor's final update.
    juce::File                          autoReportFile;
    bool                                autoReportTried = false;
    juce::CriticalSection               autoReportLock;

    void buildReportPipeline (const juce::File& dir, diag::ITransport& transport);
    diag::Report composeReport (const juce::String& trigger, const juce::String& message) const;
    juce::File enqueueAndComposeReport (const juce::String& trigger, const juce::String& message);

    // Clean Boost helpers
    void updateCleanBoostCoefficients(float depth, double sampleRate);
    void applyCleanBoostEmphasis(juce::dsp::AudioBlock<float> block);
    void applyCleanBoostDeEmphasis(juce::dsp::AudioBlock<float> block);
    void applyShapePostDrive();
    // The Shape knob's value, or Flat while the legacy filter has the knob.
    float effectiveShape() const noexcept;

    std::unique_ptr<juce::dsp::Oversampling<float>> oversampling;
    size_t oversamplingFactor = 4;
    int currentNumChannels = 0;

    // Input multimode filter (high-pass / low-pass / band-pass). State-variable TPT
    // topology: one structure switches type cleanly and stays stable under LFO sweeps.
    juce::dsp::StateVariableTPTFilter<float> inputFilter;
    // Shape (Bark <-> Scoop): one instance before the drive at base rate, one after
    // it in the oversampled domain (see applyShapePostDrive). Legacy filter runs first.
    ShapeFilter shapePre;
    ShapeFilter shapePost;

    // Manual DC blocker state (simple one-pole, extremely stable)
    // y[n] = x[n] - x[n-1] + R * y[n-1]; R is derived from the sample rate so the
    // ~3.5Hz corner stays constant at every rate (see updateSampleRateDependentCoefficients).
    float manualDCBlockerPrevInput[2] = { 0.0f, 0.0f };
    float manualDCBlockerPrevOutput[2] = { 0.0f, 0.0f };
    float dcBlockerR = 0.9995f;  // ~3.5Hz at 44.1kHz; recomputed per sample rate

    // Sub Guard crossover: the LR48 sections (split around the drive), the per-block
    // frequency smoother and the low/high band buffers (oversampled domain).
    SubGuardSplitter subGuardSplitter;

    // Post-distortion tone filter (oversampled rate)
    using ToneFilter = juce::dsp::ProcessorDuplicator<juce::dsp::IIR::Filter<float>,
        juce::dsp::IIR::Coefficients<float>>;
    ToneFilter toneFilter;
    // Runs filter over block with this block's glide and open/filtered crossfade
    // (pb_tone*), rewriting its coefficients every TONE_SUBBLOCK samples while gliding.
    void runToneFilter(ToneFilter& filter, float& lastHz, juce::dsp::AudioBlock<float> block);

    // Phase-matching mirror of toneFilter applied to the Sub Guard low branch
    // before recombine, so both bands share the same magnitude/phase response.
    ToneFilter toneFilterLow;

    // Clean Boost pre-emphasis (high-shelf boost) before distortion and the
    // complementary de-emphasis (high-shelf cut) after. Coefficients mutate
    // .state in place from a smoothed depth (see updateCleanBoostCoefficients).
    juce::dsp::ProcessorDuplicator<juce::dsp::IIR::Filter<float>,
        juce::dsp::IIR::Coefficients<float>> emphasisFilter;
    juce::dsp::ProcessorDuplicator<juce::dsp::IIR::Filter<float>,
        juce::dsp::IIR::Coefficients<float>> deEmphasisFilter;
    juce::SmoothedValue<float> smoothedBoostDepth;  // 0=off, 1=full boost (morphs the toggle)
    float lastBoostDepth = -1.0f;

    // Free-draw graphic EQ — output-stage peaking bank at BASE rate, in double:
    // in float the 20 Hz band at 192 kHz cut 16 dB where 24 were asked for. The
    // params hold the drawing; eqFitter turns it into band gains at this rate
    // whenever it changes (on the audio thread, allocation-free).
    struct EqBand
    {
        double alpha = 0.0, c2 = 0.0;              // sin(w0)/(2Q), -2cos(w0) at this rate
        double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;
        double s1[2] = {}, s2[2] = {};             // transposed direct form II, per channel
        float  appliedDb = 0.0f;                   // gain the coefficients hold
        int    idleSamples = 0;                    // how long it has been flat
        bool   running = false;                    // processing (not yet idle)
        bool   usable = false;                     // centre below EQ_MAX_FREQ_RATIO x rate

        void setGainDb(float db) noexcept;
        void clear() noexcept { s1[0] = s1[1] = s2[0] = s2[1] = 0.0; }
    };
    EqBand eqBand[DSPConstants::EQ_NUM_PEAKS];
    // The end dots' filters: [0] the high-pass (dot 0), [1] the low-pass (dot 30).
    // Output is dry + weight x (filtered - dry), so a weight of 0 is exactly the
    // input and the filter can stop without a step. The cutoff glides in log
    // frequency; both follow 30 ms ramps.
    struct EqEdge
    {
        double c[5] = { 1.0, 0.0, 0.0, 0.0, 0.0 };  // b0 b1 b2 a1 a2
        double s1[2] = {}, s2[2] = {};
        double appliedHz = 0.0;
        juce::SmoothedValue<double> log2Hz;          // cutoff, log2(Hz)
        juce::SmoothedValue<float> weight;           // 0 = dry, 1 = filtered
        bool running = false;

        void clear() noexcept { s1[0] = s1[1] = s2[0] = s2[1] = 0.0; }
    };
    EqEdge eqEdge[2];
    void updateEqEdgeTargets(const GraphicEqCurve::Bands& drawn, bool snap) noexcept;
    GraphicEqCurve::Fitter eqFitter;
    GraphicEqCurve::Bands eqFittedFor {};          // the drawing eqFitter last fitted
    GraphicEqCurve::Gains eqFittedGains {};        // ...and its peak gains
    std::atomic<float>* eqBandParam[DSPConstants::EQ_NUM_BANDS] = {};  // eqThird0..30: drawn level (dB)
    std::atomic<float>* eqEnabledParam = nullptr;   // EQ master bypass (1 = active, 0 = bypassed)
    juce::SmoothedValue<float> eqGainSmoothed[DSPConstants::EQ_NUM_PEAKS];
    double eqSampleRate = 44100.0;                                     // base rate for coeff writes
    int eqIdleHoldSamples = 0;                                         // EQ_IDLE_HOLD_S at this rate

    juce::AudioBuffer<float> dryBuffer;       // For global wet/dry mix

    // Phase-matched dry path for the global wet/dry mix. The dry is routed through a
    // second oversampler (identical config, no inner processing: up then down) so it
    // picks up the SAME allpass phase and latency as the wet path. A plain fractional
    // delay cannot align the minimum-phase IIR oversampler and comb-filters the blend
    // at partial mix; routing the dry through a matched oversampler aligns every
    // frequency, for both the IIR and FIR (linear-phase) oversampling modes.
    std::unique_ptr<juce::dsp::Oversampling<float>> dryOversampling;

    // Re-imposes the active path's own latency (the oversampler's, or the island
    // delay in profile mode) onto the cheap bypass branches, which skip the chain;
    // the shared outputPadLine then adds the rest, so bypassed audio arrives R late
    // in total. Without it the host's PDC plays the bypassed signal early, and
    // crossing the bypass<->active threshold jumps in time. None interpolation
    // makes it a pure integer delay: bit-transparent, only time-shifted, and the
    // whole branch bit-clean only when R is 0. Sized in updateLatencyPlan (message
    // thread, under the callback lock).
    juce::dsp::DelayLine<float, juce::dsp::DelayLineInterpolationTypes::None> bypassLatencyDelay;
    int bypassLatencySamples = 0;
    // The bypass branches' latency tail: bypassLatencyDelay, then the shared pad.
    void applyBypassLatency(juce::AudioBuffer<float>& buffer) noexcept;
    // The tail of a block processBlock abandons: applyBypassLatency, then the duck.
    void endBlockEarly(juce::AudioBuffer<float>& buffer) noexcept;
    // Mono in, stereo out: copies the input across the output-only channels.
    void copyMonoInputAcrossChannels(juce::AudioBuffer<float>& buffer) noexcept;
    // Mono Input on, or a mono input bus: every channel carries channel 0's input.
    bool isInputMono() const noexcept;

    // --- Latency: one figure reported whatever runs ------------------------------
    // R is the larger of the user's oversampler latency and the island delay a
    // 48 kHz model needs at this host rate. Every path pads up to R, and the three
    // signals that go around a profile's island wait its delay. Written on the
    // message thread under the callback lock (prepareToPlay, rebuilds); read by the
    // audio thread.
    int reservedLatency = 0;
    int islandDelay = 0;       // the installed profile's island delay; 0 in built-in mode
    int outputPadDelay = 0;    // R minus the active path's own latency
    juce::dsp::DelayLine<float, juce::dsp::DelayLineInterpolationTypes::None> outputPadLine;
    juce::dsp::DelayLine<float, juce::dsp::DelayLineInterpolationTypes::None> globalDryDelayLine;
    juce::dsp::DelayLine<float, juce::dsp::DelayLineInterpolationTypes::None> subGuardLowDelayLine;
    juce::dsp::DelayLine<float, juce::dsp::DelayLineInterpolationTypes::None> distMixDryDelayLine;
    void updateLatencyPlan(double sampleRate, int hostBlockSize);   // message thread, under the callback lock
    int oversamplerLatencyForUserSetting() const;

    juce::SmoothedValue<float> smoothedOutputGain;  // Only output gain uses SmoothedValue (normal rate)
    juce::SmoothedValue<float> smoothedGlobalMix;

    // Thread safety for state persistence
    std::atomic<bool> stateNeedsReset{false};

public:
    // Oversampling runtime control (set by editor, read by audio thread)
    std::atomic<int> requestedOversamplingStages{2};     // 0=Off, 1=2x, 2=4x

private:
    int currentOversamplingStages = 2;  // Track current stages for comparison
    bool currentLinearPhase = false;   // Track filter type for needsRebuild check
    void rebuildOversampling(double sampleRate, int samplesPerBlock);
    // Performs any requested switch at once, without a duck. Nothing calls
    // triggerAsyncUpdate any more; tests and tools call this directly.
    void handleAsyncUpdate() override;

    // Message-thread housekeeping: routes loaded profiles, turns the rebuild flags
    // below into duck requests, and has performSwitch do the (allocating) rebuild
    // under the callback lock once the audio thread has faded out.
    void timerCallback() override;

    // Set by parameterChanged() to request a deferred oversampler rebuild.
    // parameterChanged() may run on the audio thread (host automation), and
    // posting to the system message queue (triggerAsyncUpdate / postMessage)
    // is not realtime-safe — on Linux it takes a lock and write()s the wake
    // pipe. So the audio thread only flips this wait-free flag; the message-thread
    // timer turns it into a duck request, and performSwitch rebuilds.
    std::atomic<bool> oversamplingRebuildPending{ false };

    // APVTS listener: linearPhaseDry changes the oversampler filter type, so a
    // change from any source (host automation, preset load, UI) must rebuild the
    // oversampler — not just a manual editor click. Called synchronously on the
    // thread that changes the parameter (often the audio thread), so the handler
    // must stay RT-safe: it only sets oversamplingRebuildPending and returns.
    void parameterChanged(const juce::String& parameterID, float newValue) override;

    std::atomic<float>* inputGainParam = nullptr;
    std::atomic<float>* outputGainParam = nullptr;
    std::atomic<float>* distortionAmountParam = nullptr;
    std::atomic<float>* highPassFreqParam = nullptr;
    std::atomic<float>* shapeParam = nullptr;
    std::atomic<float>* filterModeParam = nullptr;
    std::atomic<float>* legacyFilterParam = nullptr;   // on: the legacy filter runs instead of Shape
    std::atomic<float>* clipTypeParam = nullptr;
    std::atomic<float>* subGuardFreqParam = nullptr;  // Sub Guard crossover frequency (50-200Hz)
    std::atomic<float>* lfoRateParam = nullptr;
    std::atomic<float>* lfoDepthParam = nullptr;
    std::atomic<float>* lfoWaveformParam = nullptr;  // LFO waveform type
    std::atomic<float>* lfoEnabledParam = nullptr;   // LFO on/off toggle
    std::atomic<float>* lfoDestinationParam = nullptr;  // LFO destination (0-4: Dist, Tone, Shape, Mix, Gain)
    std::atomic<float>* lfoBpmSyncParam = nullptr;       // BPM sync toggle
    std::atomic<float>* lfoBpmDivisionParam = nullptr;   // Note division when BPM sync is ON
    std::atomic<float>* lfoInvertParam = nullptr;        // Invert LFO polarity
    std::atomic<float>* waveshaperMixParam = nullptr;  // Waveshaper wet/dry mix (0-100)

    // Compressor parameters
    std::atomic<float>* compPeakReductionParam = nullptr;
    std::atomic<float>* compMakeupGainParam = nullptr;
    std::atomic<float>* compRatioParam = nullptr;
    std::atomic<float>* compEnabledParam = nullptr;
    std::atomic<float>* autoGainEnabledParam = nullptr;
    std::atomic<float>* extremeEnabledParam = nullptr;
    std::atomic<float>* globalMixParam = nullptr;

    std::atomic<float>* distMixParam = nullptr;         // Distortion wet/dry mix (0-100)
    std::atomic<float>* toneParam = nullptr;            // Post-distortion tone (2000-20000Hz)
    std::atomic<float>* waveshaperCleanParam = nullptr; // 0=Gritty (tone→waveshaper), 1=Clean (waveshaper→tone)
    std::atomic<float>* linearPhaseDryParam = nullptr;  // FIR linear-phase oversampling toggle (default OFF)
    std::atomic<float>* monoInputParam = nullptr;       // copy channel 0 across the others (default OFF)
    std::atomic<float>* cleanBoostParam = nullptr;      // Clean boost on/off (pre-emphasis into distortion)

    // Compressor state variables (LA-2A optical cell simulation)
    // Optical cell envelope follower (T4 cell)
    float compEnvelopeState = 1.0f;


    // RMS detection for program-dependent behavior
    float compRmsHistory = 0.0f;

    // Tube harmonic state
    float tubeWarmth = 0.0f;

    float lfoPhase = 0.0f;
    float currentSampleRate = 44100.0f;

    // Per-instance random generators (NOT static to avoid multi-instance bugs)
    RandomizeHistory randomizeHistory;   // message thread only, see getRandomizeHistory

    juce::Random distortionRandom;
    juce::Random waveshaperRandom;

    // LFO Random waveform state (per-instance, not static)
    float lfoRandomValue = 0.0f;
    float lfoLastPhase = 1.0f;

    // Compression optical cell coefficients (sample-rate-dependent)
    float compAttackCoeff = 0.9995f;
    float compReleaseCoeff = 0.99995f;
    float compRmsHistoryCoeff = 0.99f;

    // LA-2A coefficients for OVERSAMPLED domain
    float compAttackCoeffOversampled = 0.9995f;
    float compReleaseCoeffOversampled = 0.99995f;
    float compRmsHistoryCoeffOversampled = 0.99f;

    // Pre-distortion compression state (per-channel for stereo imaging)
    float preCompEnvelope[2] = { 1.0f, 1.0f };
    float preCompAttackCoeff = 0.0f;
    float preCompReleaseCoeff = 0.0f;

    // Sub-linear harmonic density envelope (per-channel for stereo imaging)
    float harmonicDensityEnvelope[2] = { 0.0f, 0.0f };
    float harmonicDensityAttackCoeff = 0.0f;
    float harmonicDensityReleaseCoeff = 0.0f;

    // Auto-gain compensation envelopes (RMS tracking)
    float autoGainInputEnvelope = 0.0f;    // Smoothed input RMS
    float autoGainOutputEnvelope = 0.0f;   // Smoothed output RMS
    float autoGainCompensation = 1.0f;     // Current compensation gain
    float autoGainAttackCoeff = 0.0f;      // Attack coefficient
    float autoGainReleaseCoeff = 0.0f;     // Release coefficient

    // Output limiter state (stereo-linked for image preservation)
    float outputLimiterEnvelope = 1.0f;    // Gain reduction envelope (1.0 = no limiting)
    float outputLimiterAttackCoeff = 0.0f; // Attack coefficient
    float outputLimiterReleaseCoeff = 0.0f; // Release coefficient

    // Stateful distortion envelopes (per-channel for stereo imaging)
    float tubeBiasEnvelope[2] = { 0.0f, 0.0f };           // Tube cathode bias shift
    float tapeSaturationEnvelope[2] = { 0.0f, 0.0f };     // Tape magnetic hysteresis
    float tubeBiasAttackCoeff = 0.0f;
    float tubeBiasReleaseCoeff = 0.0f;
    float tapeHysteresisAttackCoeff = 0.0f;
    float tapeHysteresisReleaseCoeff = 0.0f;

    // Cached filter parameters to avoid unnecessary coefficient updates
    float lastHighPassFreq = -1.0f;
    float lastToneFreq = -1.0f;      // cutoff last written into toneFilter (Hz); < 0 reseeds
    float lastToneLowFreq = -1.0f;   // the same for toneFilterLow
    // The tone filter glides: log2 of its cutoff ramps across each block (coefficients
    // rewritten every TONE_SUBBLOCK samples), and toneWet (0 open / dry, 1 filtered)
    // crossfades across the block in which Tone crosses the open point, so an LFO or a
    // knob move never steps the cutoff or switches the filter. The filter always runs,
    // into toneScratch while open, so it never resumes from stale memory.
    float toneLog = 14.2877f;   // log2 of the cutoff where the last block ended
    float toneWet = 0.0f;
    // This block's glide (log2 Hz from pb_toneLogStart by pb_toneLogStep per sample), its
    // target, the oversampled rate and the crossfade, shared by toneFilter and its mirror.
    float pb_toneLogStart = 14.2877f, pb_toneLogStep = 0.0f, pb_toneTargetHz = 20000.0f;
    double pb_toneSampleRate = 44100.0;
    float pb_toneWetStart = 0.0f, pb_toneWetEnd = 0.0f;
    juce::AudioBuffer<float> toneScratch;
    double lastSampleRate = 0.0;  // Track sample rate changes
    double lastOversampledSampleRate = 0.0;  // Track oversampled rate for distortion filters

    // Per-sample linear interpolators for the oversampled-domain hot loop
    // (replace the old lastFoo/fooDelta/currentFoo triads — see LinearRamp.h).
    LinearRamp<float> inputGainRamp { 1.0f };
    LinearRamp<float> driveRamp     { 1.0f };
    LinearRamp<float> distMixRamp   { 1.0f };
    LinearRamp<float> extremePushRamp { 1.0f };   // profile mode's EXTREME, ramped like the drive
    // Distortion Amount (0..100) and EXTREME (0 off, 1 on), ramped like the drive, so the
    // normal-mode fade, the tamer's share and the curves' voicing glide sample by sample.
    LinearRamp<float> amountRamp  { 0.0f };
    LinearRamp<float> extremeRamp { 0.0f };
    // Drive / bit steps without a pow per sample. Shared, not per instance: tests keep
    // several processors on the stack, and 3 KB more each overflowed a Debug stack.
    static inline const DriveTaper::Table driveTable {};
    // Bit Crusher's steps for the last amount seen (audio thread only).
    float bitStepsAmount = -1.0f;
    float bitStepsValue  = DSPConstants::BIT_CRUSH_STEPS;

    juce::AudioBuffer<float> scopeBuffer;
    juce::AbstractFifo scopeFifo;

    // -------------------------------------------------------------------------
    // Block-scope transient state — set in processBlock preamble; consumed by
    // the stage helper methods.  Valid only during a processBlock call.
    // -------------------------------------------------------------------------
    juce::dsp::AudioBlock<float> pb_inputBlock;          // view into the host buffer
    juce::dsp::AudioBlock<float> pb_oversampledBlock;    // view into the oversampler's buffer
    size_t pb_numSamples  = 0;
    size_t pb_numChannels = 0;
    double pb_oversampledSR = 0.0;

    float pb_legacyFilterFreq         = 0.0f;  // hidden v2.3 input filter cutoff
    int   pb_filterMode               = 0;   // 0=High Pass, 1=Low Pass, 2=Band Pass
    float pb_modulatedDistortionParam = 0.0f;
    float pb_modulatedToneFreq        = 0.0f;
    float pb_distortionParam          = 0.0f;  // raw (pre-LFO) for per-sample modulation
    float pb_distMix                  = 0.0f;  // raw (pre-LFO) for per-sample modulation
    bool  pb_extremeEnabled           = false;
    bool  pb_autoGainEnabled          = false;
    bool  pb_compEnabled              = false;
    float pb_compPeakReduction        = 0.0f;
    float pb_compMakeupGain           = 0.0f;
    int   pb_compRatioMode            = 0;
    float pb_lfoPhaseIncrement        = 0.0f;
    bool  pb_perSampleLFO             = false;
    bool  pb_lfoEnabled               = false;
    int   pb_lfoWaveform              = 0;
    float pb_lfoDepth                 = 0.0f;
    int   pb_lfoDestination           = 0;
    float pb_lfoSign                  = 1.0f;  // 1 or -1 depending on lfoInvert
    int   pb_clipType                 = 0;
    float pb_subGuardFreq             = 0.0f;
    float pb_outGainParam             = 50.0f;  // raw, for output gain LFO modulation
    bool  pb_subGuardActive           = false;  // split audible this block (g > 0); set by applySubGuardSplit
    bool  pb_subGuardSplitRan         = false;  // splitter ran this block (warm, on or off)
    bool  pb_cleanBoostOn             = false;  // boost requested this block (gated with distortion active)
    bool  pb_boostProcessedThisBlock  = false;  // emphasis ran → de-emphasis must run too (pairs the shelves)
    // (Per-sample interpolation moved to inputGainRamp/driveRamp/distMixRamp — see LinearRamp.h)

    // Stage helper methods extracted from processBlock (PR-8)
    void applyPreHighpass(juce::AudioBuffer<float>& buffer);
    void applyInputFilter(juce::dsp::AudioBlock<float>& block);  // base-rate multimode filter
    bool isInputFilterActive() const;                            // true when not transparent
    void applyPreCompression(juce::dsp::AudioBlock<float> block);
    // Sub Guard split plus the drive input's chain (auto-gain reference, tamer, Clean Boost,
    // drive). Returns false to abort processBlock (band buffer overflow while audible).
    bool applySubGuardSplit();
    // Per-sample distortion: harmonic-density envelope + studio distortion + wet/dry mix.
    // Called from applySubGuardSplit on the drive input (full range, high band, or a blend).
    // All per-sample params are explicit so the caller controls ramp advancement.
    float applyDistortionStage(float inputSample, int channel,
                               float currentGain, float sampleDrive,
                               float sampleMixAmount, float sampleDistortionParam,
                               float sampleExtreme);
    // Per-sample input gain, drive, mix and distortion amount, including LFO
    // modulation (which advances lfoPhase). Shared by every distortion loop so
    // they all modulate identically.
    // push: the EXTREME gain on a profile's input (1, or EXTREME_DRIVE_MULT).
    // extreme: EXTREME's weight, 0 off .. 1 on, gliding across the block it toggles in.
    struct SampleControls { float gain, drive, mix, distortionParam, push, extreme; };
    SampleControls advanceSampleControls(float lfoPhaseIncrement) noexcept;
    // Runs the active NAM profile over the given channel buffers in place of the
    // built-in clip type. Returns false (touching nothing) when no profile can
    // run this block, so the caller falls back to applyDistortionStage. A block
    // longer than the scratch runs in pieces, through applyProfileChunk.
    bool applyProfileStage(float* const* channels) noexcept;
    void applyProfileChunk(float* const* channels, int numChannels, int numSamples) noexcept;
    bool canRunProfileStage(int numChannels) const noexcept;
    // Keeps the profile's island, model and dry delays running through true bypass.
    void feedProfileWhileBypassed(const juce::AudioBuffer<float>& buffer) noexcept;
    // Clears the recursive filters true bypass skips, so leaving it starts them cold
    // instead of replaying what they held from before.
    void clearFiltersSkippedByBypass() noexcept;
    // Ends a swap once the incoming profile has fully faded in.
    void retireOutgoingProfileIfFaded() noexcept;
    // Channel 1 sharing channel 0's model output while the input is mono.
    // beginRightChannelChunk returns whether channel 1's models run this chunk;
    // nextRightChannelWeight steps channel 1's own-model share by one sample.
    bool beginRightChannelChunk() noexcept;
    float nextRightChannelWeight() noexcept;
    void applyAutoGainAndISP(juce::AudioBuffer<float>& buffer);
    void applyLA2A();
    // Stereo-linked soft safety limiter at -0.5dBFS. Must run as the LAST gain stage
    // on the output buffer (after the global dry/wet blend) so a hot dry signal can't
    // push the blended output past the ceiling. Shared by the bypass and active paths.
    void applyFinalLimiter(juce::AudioBuffer<float>& buffer);

    // Free-draw graphic EQ (output-stage). prepareEqBands builds the fitter and the
    // bands for the base rate and settles them on the current drawing;
    // processGraphicEq refits when the drawing changes and runs the bands that are
    // not flat. Bypassed when the curve is flat.
    void prepareEqBands(const juce::dsp::ProcessSpec& baseSpec);
    void processGraphicEq(juce::AudioBuffer<float>& buffer);
    // The drawing the params hold, or flat while the master bypass is off.
    GraphicEqCurve::Bands eqDrawing() const noexcept;

    // Helper methods for studio distortion DSP
    // voicing: the curve settings that follow the knob in normal mode (DriveTaper.h); the
    // default is today's curves, which EXTREME keeps.
    float applyStudioDistortion(float x, float gain, float drive, int clipType, float harmonicScale, int channel = 0,
                                const DriveTaper::Voicing& voicing = {});
    void updateSampleRateDependentCoefficients(double sampleRate);
    float generateLFOWaveform(float phase, int waveformType);  // Generate LFO waveforms
    void resetDSPState();  // Thread-safe DSP state reset (called from audio thread)

    // --- NAM profile handoff -----------------------------------------------------
    // The loader parks a finished profile in stagedProfile. The message-thread timer
    // either hands it to the audio thread through pendingProfile (a crossfade, when
    // profile mode is already on and the island delay matches) or requests a duck,
    // and the rebuild installs it under the callback lock. The audio thread parks a
    // profile it replaces in retiredProfile for the timer to free, so it never frees
    // anything itself.
    std::atomic<NamProfile*> stagedProfile { nullptr };   // loader -> message thread
    std::atomic<NamProfile*> pendingProfile { nullptr };  // message thread -> audio thread
    std::atomic<NamProfile*> retiredProfile { nullptr };  // audio thread -> message thread
    NamProfile* activeProfile = nullptr;      // audio thread, or under the callback lock
    NamProfile* incomingProfile = nullptr;    // a profile fading in; audio thread, or under the callback lock
    bool profileMode = false;                 // chain at 1x running activeProfile; under the callback lock
    std::atomic<bool> profileModeInstalled { false };   // profileMode, for the message thread
    std::atomic<int> installedIslandDelay { 0 };        // the active profile's island delay, likewise
    std::atomic<bool> clearRequested { false };         // the next rebuild installs no profile
    std::atomic<bool> profileEnabled { true };          // the CLIP / NAM switch; written under profileStatusLock
    NamProfile* parkedProfile = nullptr;                // switched off: held, never run; under profileStatusLock
    std::atomic<int> parkedIslandDelay { 0 };           // its island delay, kept in the reported latency
    std::atomic<bool> pendingNeedsDuck { false };       // the audio thread couldn't blend into pendingProfile
    std::atomic<int> profileRequestId { 0 };            // newer loads and clears supersede older ones
    std::atomic<double> profileHostSampleRate { 0.0 };
    std::atomic<int> profileHostBlockSize { 0 };
    double profilePreparedRate = 0.0;                   // what prepareToPlay last set, audio-readable
    int profilePreparedBlock = 0;
    // Sized in prepareToPlay. Channels: model input, active output, incoming output
    // (two each), the per-sample mix, then the delayed dry half (two).
    juce::AudioBuffer<float> profileScratch;
    static constexpr int scratchModelIn = 0, scratchActiveOut = 2, scratchIncomingOut = 4,
                         scratchMix = 6, scratchDry = 7, profileScratchChannels = 9;
    // Profile-to-profile swap: a silent warm-up, then a linear blend. Audio thread,
    // or under the callback lock (installRequestedProfile resets them).
    int swapWarmupRemaining = 0;
    int swapFadePosition = 0;
    int swapFadeLength = 1;
    // Mono input: channel 1 fades to channel 0's model output and its own models
    // rest, halving the cost. Back to stereo, they run unheard until settled, then
    // fade back in, so their stale state is never heard. Audio thread.
    bool profileShareMono = false;       // this block's input is mono
    bool profileRightIdle = false;       // channel 1's models are resting
    float profileRightWeight = 1.0f;     // channel 1's own-model share; 0 = channel 0's output
    int profileRightWarmup = 0;          // samples channel 1's models still run unheard
    float profileRightStep = 1.0f;       // weight change per sample, set in prepareToPlay
    mutable juce::CriticalSection profileStatusLock;
    ProfileStatus profileStatus;
    juce::String lastClearedProfilePath;                // under profileStatusLock
    juce::File profileLibraryRoot;                      // under profileStatusLock
    juce::Array<juce::File> linkedProfileFolders;       // under profileStatusLock
    juce::File profileCacheRoot;                        // under profileStatusLock
    juce::File startupProfile;                          // set before the first prepareToPlay
    std::atomic<bool> profileIntentKnown { false };     // a session, load or clear came first
    std::atomic<int> stagedRefreshesInFlight { 0 };    // staged profiles out on the loader being re-prepared
    std::atomic<int> profileFilesRead { 0 };            // loads that went on to read their file (tests count them)
    // Declared after everything its jobs touch, so it is destroyed (and joined) first.
    std::unique_ptr<juce::ThreadPool> profileLoader;   // created by getProfileLoader, under profileStatusLock

    // --- Duck: fade to silence around a runtime rebuild --------------------------
    enum class DuckState { open, closing, closed, opening };
    std::atomic<bool> duckRequested { false };      // message thread sets; the rebuild clears
    std::atomic<bool> duckReady { false };          // audio thread: faded to silence
    std::atomic<int> rebuildGeneration { 0 };       // bumped after every ducked rebuild
    std::atomic<double> duckRequestedAtMs { 0.0 };  // when the pending duck was asked for
    DuckState duckState = DuckState::open;          // audio thread
    int seenRebuildGeneration = 0;                  // audio thread
    float duckGain = 1.0f;                          // audio thread
    float duckStep = 1.0f;                          // gain change per sample, set in prepareToPlay

    void loadStartupProfileOnce();
    // An offline render can start right after a session is restored, faster than
    // real time, so prepareToPlay waits for a load still in flight (up to
    // PROFILE_OFFLINE_WAIT_MS) rather than render its opening on the clip type.
    // Returns false if it gave up. Never on the audio thread.
    bool waitForProfileLoads(int timeoutMs);
    // Records the request, returns its id.
    int beginProfileRequest(const juce::File& file, const juce::String& fingerprint = {});
    bool loadProfileNow(const juce::File& file, const juce::String& fingerprint, int requestId);
    bool isPreparedForHost(const NamProfile& profile) const;
    bool canCrossfadeTo(const NamProfile& next) const noexcept;             // audio thread
    void takePendingProfile() noexcept;                                     // audio thread, block start
    void collectRetiredProfile();                                           // message thread
    void refreshStagedProfile();                                            // message thread; prepares on the loader
    void restageProfile(NamProfile* staged, double rate, bool usable);      // puts it back unless superseded
    juce::ThreadPool& getProfileLoader();
    void routeStagedProfile();                                              // message thread
    void requestDuck();
    void serviceDuck();                                                     // message thread
    void performSwitch();                                                   // message thread; takes the callback lock
    void installRequestedProfile(std::vector<NamProfile*>& toFree);         // under the callback lock
    void prepareProfilesForHost(double sampleRate, int samplesPerBlock);    // prepareToPlay only
    void updateDuckState() noexcept;                                        // audio thread, block start
    void applyDuckGain(juce::AudioBuffer<float>& buffer) noexcept;          // audio thread, last

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginProcessor)
};
