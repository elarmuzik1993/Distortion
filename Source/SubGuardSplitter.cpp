#include "SubGuardSplitter.h"

#include <cmath>

namespace
{
    // The two section Qs of a 4th-order Butterworth.
    constexpr double kButterworth4Q[2] = { 0.54119610014619698, 1.3065629648763766 };
}

SubGuardSplitter::SubGuardSplitter()
{
    // Valid until prepare/startTracking set the real rates (see PluginProcessor's constructor).
    smoothedFreq.reset(44100.0, DSPConstants::SUBGUARD_FREQ_SMOOTH_TIME_S);
    smoothedFreq.setCurrentAndTargetValue(DSPConstants::SUBGUARD_FREQ_DEFAULT);
    weight.reset(44100.0, DSPConstants::SUBGUARD_SWITCH_TIME_S);
    weight.setCurrentAndTargetValue(1.0f);
}

void SubGuardSplitter::prepare(const juce::dsp::ProcessSpec& spec, float freqParam, int bandBufferSamples)
{
    sampleRate = spec.sampleRate;

    // While off the filters hold the last on frequency (prevents divide-by-zero).
    const float filterInitFreq = (freqParam <= 1.0f) ? heldFreq : freqParam;
    updateCoefficients(filterInitFreq);

    // A new rate: the weight lands on its target (an oversampling rebuild is ducked).
    const float g = weight.getTargetValue();
    weight.reset(spec.sampleRate, DSPConstants::SUBGUARD_SWITCH_TIME_S);
    weight.setCurrentAndTargetValue(g);
    weights.assign(static_cast<size_t>(bandBufferSamples), g);

    const auto numChannels = static_cast<size_t>(spec.numChannels);
    for (auto* states : { &lowStateA, &lowStateB, &highPreState, &highPostState })
        states->assign(numChannels, Half{});

    lowBand.setSize(static_cast<int>(numChannels), bandBufferSamples, false, false, true);
    highBand.setSize(static_cast<int>(numChannels), bandBufferSamples, false, false, true);
}

void SubGuardSplitter::startTracking(float freqParam, double blockRate)
{
    // Use the actual parameter value, not the filter's init frequency. This smoother is
    // consumed once PER BLOCK (see process), so it must be reset at the block rate, not
    // the (oversampled) sample rate. Resetting at the sample rate made the 50ms ramp take
    // ~8820 blocks (~100s) to settle, so the crossover barely tracked the knob.
    const bool on = freqParam > 1.0f;
    if (on)
        heldFreq = freqParam;
    smoothedFreq.reset(blockRate, DSPConstants::SUBGUARD_FREQ_SMOOTH_TIME_S);
    smoothedFreq.setCurrentAndTargetValue(heldFreq);
    weight.setCurrentAndTargetValue(on ? 1.0f : 0.0f);
}

void SubGuardSplitter::reset() noexcept
{
    for (auto* states : { &lowStateA, &lowStateB, &highPreState, &highPostState })
        for (auto& half : *states)
            half = Half{};

    // Force a coefficient update on the next active block.
    lastFreq = -1.0f;
}

void SubGuardSplitter::snapWeight() noexcept
{
    weight.setCurrentAndTargetValue(weight.getTargetValue());
}

void SubGuardSplitter::setTargetFrequency(float freqParam) noexcept
{
    const bool on = freqParam > 1.0f;
    if (on)
        heldFreq = freqParam;
    smoothedFreq.setTargetValue(heldFreq);
    weight.setTargetValue(on ? 1.0f : 0.0f);
}

bool SubGuardSplitter::process(const juce::dsp::AudioBlock<float>& input,
                               size_t numChannels, size_t numSamples) noexcept
{
    const float currentFreq = smoothedFreq.getNextValue();

    if (std::abs(currentFreq - lastFreq) > 0.5f)
        updateCoefficients(currentFreq);

    // SAFETY CHECK: Ensure we have enough buffer space
    const int requiredBufferSize = static_cast<int>(numSamples);
    if (requiredBufferSize > lowBand.getNumSamples() || requiredBufferSize > highBand.getNumSamples()
        || numSamples > weights.size()
        || numChannels > lowStateA.size() || numChannels > static_cast<size_t>(lowBand.getNumChannels()))
    {
        weight.skip(requiredBufferSize);
        engaged = weight.getCurrentValue() > 0.0f;
        return false;
    }

    for (size_t i = 0; i < numSamples; ++i)
        weights[i] = weight.getNextValue();
    engaged = numSamples > 0 && (weights[0] > 0.0f || weights[numSamples - 1] > 0.0f);

    // All six sections in one pass over the samples. Each section's recursion is a serial
    // chain (its output feeds its next sample), so running them one block-long pass at a
    // time left the core waiting on one chain; interleaved, the six chains overlap. The
    // arithmetic is section() exactly as before, rounding to float between sections as
    // the float band buffers did, so the output is bit-identical.
    for (size_t channel = 0; channel < numChannels; ++channel)
    {
        const int ch = static_cast<int>(channel);
        const float* in = input.getChannelPointer(channel);
        float* low = lowBand.getWritePointer(ch);
        float* high = highBand.getWritePointer(ch);

        Half lowA = lowStateA[channel], lowB = lowStateB[channel], highPre = highPreState[channel];
        const auto& lc = lowCoeffs;
        const auto& hc = highCoeffs;
        for (size_t i = 0; i < numSamples; ++i)
        {
            const double x = in[i];
            float l = static_cast<float>(section(lc[0], lowA[0], x));
            l = static_cast<float>(section(lc[1], lowA[1], l));
            l = static_cast<float>(section(lc[0], lowB[0], l));
            low[i] = static_cast<float>(section(lc[1], lowB[1], l));

            const float h = static_cast<float>(section(hc[0], highPre[0], x));
            high[i] = static_cast<float>(section(hc[1], highPre[1], h));
        }
        lowStateA[channel] = lowA;
        lowStateB[channel] = lowB;
        highPreState[channel] = highPre;
    }
    return true;
}

void SubGuardSplitter::processPostDrive(juce::dsp::AudioBlock<float> block) noexcept
{
    const size_t numChannels = juce::jmin(block.getNumChannels(), highPostState.size());
    for (size_t channel = 0; channel < numChannels; ++channel)
        runHalf(highCoeffs, highPostState[channel], block.getChannelPointer(channel), block.getNumSamples());
}

void SubGuardSplitter::writeSection(Coeffs& dest, double rate, double cutoffHz, double q, bool highPass) noexcept
{
    // Bilinear transform with the cutoff prewarped, as JUCE's makeLowPass / makeHighPass
    // and FilterCoeffs.h's writers do, in double throughout.
    const double k = std::tan(juce::MathConstants<double>::pi * cutoffHz / rate);
    const double kSquared = k * k;
    const double norm = 1.0 / (1.0 + k / q + kSquared);

    dest.b0 = (highPass ? 1.0 : kSquared) * norm;
    dest.b1 = (highPass ? -2.0 : 2.0 * kSquared) * norm;
    dest.b2 = dest.b0;
    dest.a1 = 2.0 * (kSquared - 1.0) * norm;
    dest.a2 = (1.0 - k / q + kSquared) * norm;
}

void SubGuardSplitter::updateCoefficients(float freq) noexcept
{
    // Never at or above Nyquist, and never at 0 (the off value).
    const double fc = juce::jlimit(1.0, 0.45 * sampleRate, static_cast<double>(freq));
    for (int s = 0; s < kSectionsPerHalf; ++s)
    {
        writeSection(lowCoeffs[static_cast<size_t>(s)],  sampleRate, fc, kButterworth4Q[s], false);
        writeSection(highCoeffs[static_cast<size_t>(s)], sampleRate, fc, kButterworth4Q[s], true);
    }
    lastFreq = freq;
}

void SubGuardSplitter::runHalf(const std::array<Coeffs, kSectionsPerHalf>& c, Half& state,
                               float* data, size_t numSamples) noexcept
{
    // Both sections per sample, so their chains overlap (see process).
    Half st = state;
    for (size_t i = 0; i < numSamples; ++i)
    {
        const float v = static_cast<float>(section(c[0], st[0], data[i]));
        data[i] = static_cast<float>(section(c[1], st[1], v));
    }
    state = st;
}
