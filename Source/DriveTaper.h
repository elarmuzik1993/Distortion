#pragma once

#include <JuceHeader.h>
#include <algorithm>
#include <cmath>

// Distortion Amount in normal mode (EXTREME off): how the knob maps to drive, how the
// clip fades in over the first 10%, and the curve settings that follow the knob.
// EXTREME keeps today's mapping (legacyDrive) and today's curves (Voicing{}).
// Design and measurements: docs/plans/2026-12-05-gentle-drive-design.md.
namespace DSPConstants
{
    constexpr float DRIVE_TOP_DB         = 12.0411998f;  // 20 log10(4): today's drive at 100%
    // Drive at 0% (dB), by clip type: Brutal Fuzz, Tube, Bit Crusher, Tape, Transformer,
    // Diode, Decimator. Fitted to Saturn 2's paired styles in a spike; Bit Crusher's knob
    // moves its bit depth instead, so it keeps a 0 dB floor.
    constexpr float DRIVE_FLOOR_DB[7]    = { -6.0f, -6.0f, 0.0f, -6.0f, -18.0f, -18.0f, -12.0f };
    constexpr float DRIVE_BYPASS_BELOW   = 0.5f;    // % below which the stage is a true bypass
    constexpr float DRIVE_FADE_END       = 10.0f;   // % where the clip is fully wet
    constexpr float BIT_CRUSH_STEPS      = 32.0f;   // steps at 100% (today's)
    constexpr float BIT_CRUSH_EXTRA_OCTAVES = 7.0f; // 32 * 2^7 = 4096 steps at 0%
    constexpr float DIODE_DEAD_ZONE      = 0.05f;
    constexpr float DIODE_DEAD_ZONE_DEPTH = 0.3f;   // at 100% (today's 0.7 gain inside)
}

namespace DriveTaper
{
    // How a clip type is shaped. The default is today's curves (and EXTREME's).
    struct Voicing
    {
        // 1: Tube halves matched at zero, Diode dead zone continuous; 0: today's curves.
        // Between the two the curves blend, so toggling EXTREME glides instead of clicking.
        float gentle     = 0.0f;
        float bitSteps   = DSPConstants::BIT_CRUSH_STEPS;
        float diodeDepth = DSPConstants::DIODE_DEAD_ZONE_DEPTH;
    };

    inline float legacyDrive(float amount) noexcept
    {
        return 1.0f + (amount / 100.0f) * 3.0f;
    }

    inline float floorDb(int clipType) noexcept
    {
        return (clipType >= 0 && clipType < 7) ? DSPConstants::DRIVE_FLOOR_DB[clipType] : 0.0f;
    }

    // Normal-mode drive: linear in dB from the clip's floor at 0% to today's top at 100%.
    inline float drive(float amount, int clipType) noexcept
    {
        const float f = floorDb(clipType);
        return juce::Decibels::decibelsToGain(f + (DSPConstants::DRIVE_TOP_DB - f) * amount / 100.0f,
                                              -1000.0f);
    }

    // Below unity drive the clip's output is lifted back, so turning down cleans the sound
    // without making it quieter.
    inline float makeup(float drive) noexcept
    {
        return 1.0f / std::min(drive, 1.0f);
    }

    // The clip's wet share: 0 at the bypass threshold, 1 from DRIVE_FADE_END up (smoothstep).
    inline float wet(float amount) noexcept
    {
        const float t = juce::jlimit(0.0f, 1.0f, (amount - DSPConstants::DRIVE_BYPASS_BELOW)
                                     / (DSPConstants::DRIVE_FADE_END - DSPConstants::DRIVE_BYPASS_BELOW));
        return t * t * (3.0f - 2.0f * t);
    }

    // A whole number of steps, from exp2 in double: platforms' float exp2 differ by an ulp,
    // and a fractional count that far apart moves a quantiser edge (the Bit Crusher golden
    // failed on Linux and macOS against a Windows reference).
    inline float bitCrushSteps(float amount) noexcept
    {
        const double octaves = static_cast<double>(DSPConstants::BIT_CRUSH_EXTRA_OCTAVES)
                             * (1.0 - static_cast<double>(juce::jlimit(0.0f, 100.0f, amount)) / 100.0);
        return static_cast<float>(std::round(static_cast<double>(DSPConstants::BIT_CRUSH_STEPS) * std::exp2(octaves)));
    }

    inline float diodeDepth(float amount) noexcept
    {
        return DSPConstants::DIODE_DEAD_ZONE_DEPTH * juce::jlimit(0.0f, 100.0f, amount) / 100.0f;
    }

    inline Voicing voicing(float amount, bool extreme) noexcept
    {
        if (extreme)
            return {};
        return { 1.0f, bitCrushSteps(amount), diodeDepth(amount) };
    }

    // drive() at every 1% of the knob, read with linear interpolation (within 0.002 dB),
    // for the path that needs it every sample: an LFO on Distortion Amount. Built once, at
    // construction; reading it allocates nothing. Amounts outside 0..100 clamp. (Bit
    // Crusher's steps are not tabled: an approximation moves its quantiser's edges, so
    // the processor caches the exact value instead.)
    class Table
    {
    public:
        Table()
        {
            for (int i = 0; i < kSize; ++i)
                for (int c = 0; c < 7; ++c)
                    driveGain[c][i] = DriveTaper::drive(static_cast<float>(i), c);
        }

        float drive(float amount, int clipType) const noexcept
        {
            return (clipType >= 0 && clipType < 7) ? read(driveGain[clipType], amount) : DriveTaper::drive(amount, clipType);
        }

    private:
        static constexpr int kSize = 101;   // 0, 1, ... 100 %

        static float read(const float (&t)[kSize], float amount) noexcept
        {
            const float x = juce::jlimit(0.0f, 100.0f, amount);
            const int i = std::min(static_cast<int>(x), kSize - 2);
            const float f = x - static_cast<float>(i);
            return t[i] + f * (t[i + 1] - t[i]);
        }

        float driveGain[7][kSize] {};
    };

    // The knob position that gives a pre-taper session (state version < 5) its old drive,
    // never inside the fade. Only Bit Crusher (floor 0 dB) ever needs the clamp.
    inline float migrateAmount(float oldAmount, int clipType) noexcept
    {
        if (oldAmount < DSPConstants::DRIVE_BYPASS_BELOW)
            return oldAmount;
        const float f = floorDb(clipType);
        const float oldDb = juce::Decibels::gainToDecibels(legacyDrive(oldAmount));
        const float n = 100.0f * (oldDb - f) / (DSPConstants::DRIVE_TOP_DB - f);
        return juce::jlimit(DSPConstants::DRIVE_FADE_END, 100.0f, n);
    }
}
