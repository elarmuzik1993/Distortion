#pragma once

#include <JuceHeader.h>
#include <functional>
#include <vector>
#include "EqShapes.h"
#include "SubGuardSplitter.h"

// What Randomize and Mutate set. Pure: it decides values, the editor applies them
// (with host gestures) and records them in RandomizeHistory.
//
// A roll is a list of targets in plain parameter units (dB, Hz, %, a choice's index,
// 0/1 for a toggle). Locked controls are left out. The NAM profile is not here: it
// is a file, not a parameter, and the editor rolls it on the NAM engine only.
namespace Randomizer
{
    // SubGuard is Sub Guard's knob: continuous, but its bottom is OFF and it snaps
    // (SubGuardKnob). Mutate switches it on or off like a toggle and moves it only
    // while it stays on.
    enum class Kind { Continuous, Choice, Toggle, SubGuard };

    struct Target
    {
        juce::String id;
        float value = 0.0f;
        Kind kind = Kind::Continuous;
    };

    using Roll = std::vector<Target>;

    struct Options
    {
        // Lock keys are parameter IDs, except the EQ's 31 dots, which share eqCurveLock.
        std::function<bool(const juce::String&)> isLocked;
        bool legacySlot = false;    // the input slot shows the v2.3 filter instead of Shape
        bool rollClipType = true;   // false on the NAM engine: the hidden clip type stays put
    };

    inline const juce::String eqCurveLock { "eqCurve" };

    // Must match PluginProcessor::eqBandParamId (a test checks).
    inline juce::String eqDotId(int dot) { return "eqThird" + juce::String(dot); }

    inline juce::String lockKeyFor(const juce::String& id)
    {
        return id.startsWith("eqThird") ? eqCurveLock : id;
    }

    // How far Mutate moves: each continuous control goes this fraction of the way to
    // a fresh roll, and each choice / toggle takes the fresh roll's value this often.
    constexpr float kMutateAmount = 0.2f;
    constexpr float kMutateSwitchChance = 0.15f;

    inline Roll roll(juce::Random& random, const Options& options)
    {
        Roll out;
        auto locked = [&options](const juce::String& key) { return options.isLocked && options.isLocked(key); };
        auto continuous = [&](const char* id, float lo, float hi)
        {
            if (! locked(id))
                out.push_back({ id, lo + random.nextFloat() * (hi - lo), Kind::Continuous });
        };
        auto choice = [&](const char* id, int count)
        {
            if (! locked(id))
                out.push_back({ id, (float) random.nextInt(count), Kind::Choice });
        };
        auto toggle = [&](const char* id)
        {
            if (! locked(id))
                out.push_back({ id, random.nextBool() ? 1.0f : 0.0f, Kind::Toggle });
        };

        // DISTORTION
        continuous("inputGain", 0.0f, 100.0f);
        continuous("outputGain", 0.0f, 100.0f);
        continuous("distortionAmount", 0.0f, 100.0f);
        // Whatever has the knob slot rolls; the switch and the control it hides stay put,
        // so flipping back still finds the user's settings. Shape avoids the extremes.
        if (options.legacySlot)
        {
            continuous("highPassFreq", 20.0f, 2000.0f);   // v2.3's ranges
            choice("filterMode", 3);                      // High Pass / Low Pass / Band Pass
        }
        else
        {
            continuous("shape", -70.0f, 70.0f);
        }
        // 0 = OFF (no band-split); the OFF end is included. Rolled across the whole knob and
        // put where the knob settles (OFF at or below 25 Hz, the detents), as v2.5's knob
        // did after the fact, so the editor never writes a roll a second time.
        if (! locked("subGuardFreq"))
            out.push_back({ "subGuardFreq",
                            SubGuardKnob::snap(random.nextFloat() * DSPConstants::SUBGUARD_FREQ_MAX),
                            Kind::SubGuard });
        if (options.rollClipType)
            choice("clipType", 7);
        continuous("distMix", 0.0f, 100.0f);
        continuous("tone", 2000.0f, 20000.0f);
        continuous("waveshaperMix", 0.0f, 100.0f);

        // LFO
        continuous("lfoRate", 0.0f, 10.0f);   // matches the layout range (0 = LFO off)
        continuous("lfoDepth", 0.0f, 100.0f);
        toggle("lfoEnabled");
        toggle("lfoInvert");
        choice("lfoWaveform", 5);             // Sine, Triangle, Square, Saw, Random
        choice("lfoDestination", 5);          // Distortion, Tone, Shape, Dist Mix, Output Gain

        // COMPRESSION
        continuous("compPeakReduction", 0.0f, 100.0f);
        continuous("compMakeupGain", 0.0f, 100.0f);
        choice("compRatio", 2);
        toggle("compEnabled");

        // CHARACTER
        toggle("extremeEnabled");
        toggle("cleanBoost");

        // EQ: a musical shape, never random dots. The bypass button is left alone (A/B).
        if (! locked(eqCurveLock))
        {
            const auto dots = EqShapes::roll(random);
            for (int i = 0; i < DSPConstants::EQ_NUM_BANDS; ++i)
                out.push_back({ eqDotId(i), dots[(size_t) i], Kind::Continuous });
        }

        // Left fixed on purpose: globalMix, autoGainEnabled, waveshaperClean, linearPhaseDry,
        // legacyFilter, monoInput, eqEnabled and the LFO BPM-sync params (global, mode,
        // quality or transport controls the user sets deliberately).
        return out;
    }

    // A small step from where the sound is: `fresh` is a full roll with the same
    // options, `current` reads a parameter's present plain value. Sub Guard moves like
    // a knob while it stays on; switching it on or off is as rare as a toggle flipping.
    inline Roll mutate(const Roll& fresh, const std::function<float(const juce::String&)>& current,
                       juce::Random& random,
                       float amount = kMutateAmount, float switchChance = kMutateSwitchChance)
    {
        Roll out;
        out.reserve(fresh.size());
        for (const auto& t : fresh)
        {
            const float now = current(t.id);
            float value = now;
            if (t.kind == Kind::Continuous)
                value = now + (t.value - now) * amount;
            else if (t.kind == Kind::SubGuard && SubGuardKnob::isOn(now) && SubGuardKnob::isOn(t.value))
                value = SubGuardKnob::snap(now + (t.value - now) * amount);
            else if (random.nextFloat() < switchChance)
                value = t.value;
            out.push_back({ t.id, value, t.kind });
        }
        return out;
    }

    // Every parameter a roll can touch, whatever is locked or showing: what the
    // history snapshots, so going back restores the whole sound.
    inline juce::StringArray allIds()
    {
        juce::Random r(0);
        Options everything;
        everything.legacySlot = false;
        juce::StringArray ids;
        for (const auto& t : roll(r, everything))
            ids.add(t.id);
        ids.add("highPassFreq");
        ids.add("filterMode");
        return ids;
    }
}
