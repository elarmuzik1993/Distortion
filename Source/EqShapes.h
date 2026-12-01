#pragma once

#include <JuceHeader.h>
#include "GraphicEqCurve.h"

// Musical curves for Randomize to draw on the graphic EQ. Random dots would only
// sound like noise, so a roll picks a shape and randomises its parameters.
//
// Pure arithmetic on the 31 dots (dB, one per ISO 1/3-octave centre): every value
// stays inside the drawing range, and the two end dots stay at or below 0 dB, since
// below 0 they are the high-pass / low-pass (GraphicEqCurve::edgeOn) and above it
// they do nothing.
namespace EqShapes
{
    enum class Shape { Flat, Tilt, Smile, MidScoop, Peak, Notch, Telephone, NumShapes };

    using Dots = GraphicEqCurve::Bands;

    inline const char* name(Shape s)
    {
        switch (s)
        {
            case Shape::Flat:      return "Flat";
            case Shape::Tilt:      return "Tilt";
            case Shape::Smile:     return "Smile";
            case Shape::MidScoop:  return "Mid Scoop";
            case Shape::Peak:      return "Peak";
            case Shape::Notch:     return "Notch";
            case Shape::Telephone: return "Telephone";
            case Shape::NumShapes: break;
        }
        return "";
    }

    // Dot position in octaves above 20 Hz (0 .. ~10): the axis the shapes are drawn on.
    inline float octave(int dot)
    {
        return std::log2(DSPConstants::EQ_FREQS[dot] / DSPConstants::EQ_FREQS[0]);
    }

    // Keeps a drawing legal: inside the drawing range, end dots at most 0 dB.
    inline Dots clampDrawing(Dots dots)
    {
        using namespace DSPConstants;
        for (auto& d : dots)
            d = juce::jlimit(EQ_DRAW_MIN_DB, EQ_DRAW_MAX_DB, d);
        dots[0] = juce::jmin(dots[0], 0.0f);
        dots[EQ_LP_BAND] = juce::jmin(dots[EQ_LP_BAND], 0.0f);
        return dots;
    }

    // A bell in log frequency: gain dB at centreOct, falling to 0 over widthOct (half width).
    inline float bell(float oct, float centreOct, float widthOct, float gainDb)
    {
        const float x = (oct - centreOct) / widthOct;
        return gainDb * std::exp(-x * x);
    }

    inline Dots make(Shape shape, juce::Random& r)
    {
        using namespace DSPConstants;
        Dots dots {};
        dots.fill(0.0f);
        const float top = octave(EQ_NUM_BANDS - 1);
        auto between = [&r](float lo, float hi) { return lo + r.nextFloat() * (hi - lo); };

        switch (shape)
        {
            case Shape::Flat:
            case Shape::NumShapes:
                break;

            case Shape::Tilt:
            {
                // Pivot near 1 kHz; darker or brighter, ~2 to ~6 dB at the ends.
                const float slope = between(0.4f, 1.2f) * (r.nextBool() ? 1.0f : -1.0f);
                const float pivot = octave(17);
                for (int i = 1; i < EQ_LP_BAND; ++i)
                    dots[(size_t) i] = slope * (octave(i) - pivot);
                break;
            }

            case Shape::Smile:
            {
                // Lows and highs up, mids down: the classic "loudness" curve.
                const float lift = between(3.0f, 8.0f);
                dots = {};
                for (int i = 1; i < EQ_LP_BAND; ++i)
                    dots[(size_t) i] = bell(octave(i), 1.6f, 1.6f, lift)              // ~60 Hz
                                     + bell(octave(i), top - 0.8f, 1.4f, lift * 0.8f) // ~11 kHz
                                     + bell(octave(i), octave(16), 1.5f, -lift * 0.5f);
                break;
            }

            case Shape::MidScoop:
            {
                const float centre = octave(juce::jlimit(12, 21, 12 + r.nextInt(10)));   // 315 Hz .. 2.5 kHz
                for (int i = 1; i < EQ_LP_BAND; ++i)
                    dots[(size_t) i] = bell(octave(i), centre, between(0.8f, 1.6f), -between(6.0f, 12.0f));
                break;
            }

            case Shape::Peak:
            {
                // A resonant lift somewhere musical: body, honk or presence.
                const float centre = octave(juce::jlimit(8, 25, 8 + r.nextInt(18)));     // 125 Hz .. 6.3 kHz
                const float gain = between(5.0f, 10.0f);
                const float width = between(0.35f, 0.7f);
                for (int i = 1; i < EQ_LP_BAND; ++i)
                    dots[(size_t) i] = bell(octave(i), centre, width, gain);
                break;
            }

            case Shape::Notch:
            {
                // One or two dots pulled down hard: a hollow, phasey colour.
                const int at = 9 + r.nextInt(17);                                         // 160 Hz .. 6.3 kHz
                dots[(size_t) at] = -between(12.0f, 24.0f);
                if (r.nextBool())
                    dots[(size_t) (at + 1)] = dots[(size_t) at] * 0.5f;
                break;
            }

            case Shape::Telephone:
            {
                // The end dots as filters (6 dB below 0 per octave inward) plus a mid bump.
                dots[0] = -between(12.0f, 24.0f);                       // high-pass 160 .. 320 Hz
                dots[EQ_LP_BAND] = -between(6.0f, 18.0f);               // low-pass 2.5 .. 10 kHz
                const float bump = between(2.0f, 6.0f);
                for (int i = 1; i < EQ_LP_BAND; ++i)
                    dots[(size_t) i] = bell(octave(i), octave(18), 1.2f, bump);
                break;
            }
        }
        return clampDrawing(dots);
    }

    // A roll: flat about a quarter of the time, otherwise one shape, each equally likely.
    inline Dots roll(juce::Random& r, Shape* picked = nullptr)
    {
        const auto shape = r.nextFloat() < 0.25f
                             ? Shape::Flat
                             : (Shape) (1 + r.nextInt((int) Shape::NumShapes - 1));
        if (picked != nullptr)
            *picked = shape;
        return make(shape, r);
    }
}
