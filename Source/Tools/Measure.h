/*
  ==============================================================================

    Measure.h — spectral analysis for the DistortionMeasure tool.

    Pure: no processor, no files. A test tone is placed exactly on an FFT bin
    (coherent sampling), and the capture is analysed with a rectangular window,
    so every component the plugin makes from that tone lands on one exact bin
    and nothing leaks into its neighbours:

      - the fundamental, at bin b
      - true harmonics, k·b for every order k whose frequency is below Nyquist
      - aliases, harmonics above Nyquist folded back: k·b mod N, mirrored
      - everything else: noise and inharmonic products (a bit crusher's images,
        the drive's analog noise, modulation)

    b is chosen odd and N is a power of two, so b is invertible mod N: orders k
    and j fold to the same bin only when k = j (mod N) or k + j = 0 (mod N). The
    analysis folds orders up to 16x the sample rate, far short of N for any tone
    above ~11 Hz at 65536 points, so an alias never lands on a harmonic or on the
    fundamental and the split is exact. The capture must be steady state (warm
    the plugin up first).

  ==============================================================================
*/

#pragma once

#include <juce_dsp/juce_dsp.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <set>
#include <vector>

namespace measure
{
inline double toDb(double power)   // power ratio -> dB
{
    return 10.0 * std::log10(std::max(power, 1.0e-30));
}

// The odd bin nearest freq for an N-point capture at sr. Odd keeps aliases off
// the harmonics (see above).
inline int coherentBin(double freq, double sr, int fftSize)
{
    const double exact = freq * fftSize / sr;
    int bin = static_cast<int>(std::lround(exact));
    if (bin % 2 == 0)
        bin += (bin < exact) ? 1 : -1;
    return std::clamp(bin, 1, fftSize / 2 - 1);   // both ends are odd (N/2 is even)
}

inline double binFrequency(int bin, double sr, int fftSize) { return bin * sr / fftSize; }

// Where order k of bin lands after sampling: its own bin below Nyquist, else folded.
inline int foldedBin(long long k, int bin, int fftSize)
{
    const long long m = (k * bin) % fftSize;
    return static_cast<int>(m <= fftSize / 2 ? m : fftSize - m);
}

struct ToneAnalysis
{
    double fundamentalDb = -300.0;   // power of the fundamental, dB re a full-scale sine
    double thdPercent = 0.0;         // true harmonics / fundamental, amplitude ratio in %
    double thdDb = -300.0;           // the same in dBc
    double aliasDbc = -300.0;        // all folded harmonics / fundamental
    double worstAliasDbc = -300.0;   // the loudest single folded harmonic
    double worstAliasHz = 0.0;
    double audibleAliasDbc = -300.0;      // folded harmonics landing below audibleLimitHz
    double worstAudibleAliasDbc = -300.0;
    double worstAudibleAliasHz = 0.0;
    double inharmonicDbc = -300.0;   // everything but fundamental, harmonics and DC
    double noiseDbc = -300.0;        // inharmonic minus the predicted aliases
    double rmsDbfs = -300.0;         // whole capture, re a full-scale sine (0 dBFS sine = 0)
    double peakDbfs = -300.0;
};

// Per-bin power of an N-point capture, normalised so a full-scale sine on a bin reads 1.
inline std::vector<double> binPowers(const float* x, int fftSize)
{
    const int order = static_cast<int>(std::lround(std::log2(fftSize)));
    jassert((1 << order) == fftSize);
    juce::dsp::FFT fft(order);
    std::vector<float> data(2 * static_cast<size_t>(fftSize), 0.0f);
    std::copy(x, x + fftSize, data.begin());
    fft.performFrequencyOnlyForwardTransform(data.data());

    std::vector<double> p(static_cast<size_t>(fftSize / 2 + 1));
    const double scale = 2.0 / fftSize;
    for (size_t i = 0; i < p.size(); ++i)
    {
        const double a = data[i] * scale;   // amplitude of the sine on this bin
        p[i] = a * a;
    }
    p[0] *= 0.25;   // DC and Nyquist are not doubled by the one-sided spectrum
    p.back() *= 0.25;
    return p;
}

// maxFrequencyMultiple: harmonics up to this many times the sample rate are folded
// and counted as aliases. Higher orders still count, as noise.
// audibleLimitHz: the "audible" alias figures count only folds landing below it. A
// harmonic just above Nyquist leaks through the downsampler's transition band and folds
// to just below Nyquist (22.5 kHz -> 21.6 kHz at 44.1 kHz), which dominates the totals
// but is barely audible; folds into the band below are the inharmonic grit you hear.
inline ToneAnalysis analyseTone(const float* x, int fftSize, int bin, double sr,
                                double maxFrequencyMultiple = 16.0,
                                double audibleLimitHz = 15000.0)
{
    ToneAnalysis r;
    const auto p = binPowers(x, fftSize);
    const int nyq = fftSize / 2;

    double total = 0.0;
    for (int i = 1; i < nyq; ++i)
        total += p[static_cast<size_t>(i)];

    const double fund = p[static_cast<size_t>(bin)];
    double harm = 0.0;
    for (long long k = 2; k * bin < nyq; ++k)
        harm += p[static_cast<size_t>(k * bin)];

    std::set<int> aliasBins;
    const long long maxOrder = static_cast<long long>(maxFrequencyMultiple * fftSize / bin);
    for (long long k = 2; k <= maxOrder; ++k)
    {
        if (k * bin < nyq)
            continue;
        const int f = foldedBin(k, bin, fftSize);
        if (f > 0 && f < nyq)
            aliasBins.insert(f);
    }

    double alias = 0.0, worst = 0.0, audible = 0.0, worstAudible = 0.0;
    int worstBin = 0, worstAudibleBin = 0;
    for (int f : aliasBins)
    {
        const double v = p[static_cast<size_t>(f)];
        alias += v;
        if (v > worst) { worst = v; worstBin = f; }
        if (binFrequency(f, sr, fftSize) < audibleLimitHz)
        {
            audible += v;
            if (v > worstAudible) { worstAudible = v; worstAudibleBin = f; }
        }
    }

    const double inharmonic = std::max(0.0, total - fund - harm);
    const double noise = std::max(0.0, inharmonic - alias);

    r.fundamentalDb = toDb(fund);
    r.thdDb = toDb(harm) - toDb(fund);
    r.thdPercent = 100.0 * std::sqrt(harm / std::max(fund, 1.0e-30));
    r.aliasDbc = toDb(alias) - toDb(fund);
    r.worstAliasDbc = toDb(worst) - toDb(fund);
    r.worstAliasHz = binFrequency(worstBin, sr, fftSize);
    r.audibleAliasDbc = toDb(audible) - toDb(fund);
    r.worstAudibleAliasDbc = toDb(worstAudible) - toDb(fund);
    r.worstAudibleAliasHz = binFrequency(worstAudibleBin, sr, fftSize);
    r.inharmonicDbc = toDb(inharmonic) - toDb(fund);
    r.noiseDbc = toDb(noise) - toDb(fund);

    double sumSq = 0.0, peak = 0.0;
    for (int i = 0; i < fftSize; ++i)
    {
        sumSq += static_cast<double>(x[i]) * x[i];
        peak = std::max(peak, static_cast<double>(std::abs(x[i])));
    }
    // A full-scale sine has mean square 0.5: reading it as 0 dB matches fundamentalDb.
    r.rmsDbfs = toDb(2.0 * sumSq / fftSize);
    r.peakDbfs = 20.0 * std::log10(std::max(peak, 1.0e-15));
    return r;
}
} // namespace measure
