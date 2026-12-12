#pragma once

#include <JuceHeader.h>
#include "CustomKnob.h"
#include "CyclingComboBox.h"
#include "FontHelper.h"
#include "PluginProcessor.h"
#include "Randomizer.h"
#include "ProfileCardAnimation.h"
#include "ProfileSearchDialog.h"
#include "XYPadFeedback.h"

//==============================================================================
class Oscilloscope : public juce::Component, public juce::Timer
{
public:

    Oscilloscope(PluginProcessor& p) : processor(p)
    {
        // Opaque: the backdrop below is drawn at full opacity and the texture is
        // composited on top of it, so this component still covers every pixel of
        // its bounds. Keeping it opaque spares the parent a repaint each frame.
        setOpaque(true);
        startTimerHz(DSPConstants::SCOPE_REFRESH_RATE_HZ);
        cachedBuffer.setSize(2, DSPConstants::SCOPE_DISPLAY_POINTS + DSPConstants::SCOPE_TRIGGER_MARGIN);
        cachedBuffer.clear();
    }

    // The editor hands over both crack layers, already scaled to the full editor
    // size. The scope samples the slice matching its own bounds, so the artwork
    // stays registered to the layout without either side tracking offsets.
    // Opacity rides along rather than being duplicated here: kTextureOpacity is
    // the editor's single tunable, so the scope band and the metal bands move
    // together when it changes.
    void setTextureLayers(juce::Image base, juce::Image extreme, float opacity)
    {
        textureBase = std::move(base);
        textureExtreme = std::move(extreme);
        textureOpacity = opacity;
        repaint();
    }

    // Driven by the editor, which owns the fade so the cracks spanning the title
    // and knob bands stay in step with the ones inside the scope. No repaint here
    // — this component already repaints on its own tick.
    void setExtremeMix(float mix) { extremeMix = mix; }

    // How far the whole texture surface is pulled back while EXTREME is in. The
    // editor owns the amount and the ramp and pushes the result, so the scope band
    // and the metal bands dim together rather than each deriving it.
    void setTextureSurface(float surface) { textureSurface = surface; }

    void setStereoMode(bool isStereo)
    {
        stereoMode = isStereo;
        repaint();
    }

    void setScopeLength(int samples)
    {
        samples = juce::jlimit(64, 1024, samples);
        displayLength = samples;
        cachedBuffer.setSize(2, samples + DSPConstants::SCOPE_TRIGGER_MARGIN);
        cachedBuffer.clear();
    }

    void paint(juce::Graphics& g) override
    {
        auto bounds = getLocalBounds().toFloat();

        if (bounds.getWidth() < 2 || bounds.getHeight() < 2)
        {
            g.fillAll(juce::Colours::black);
            return;
        }

        // Darker background with subtle gradient. Held below the old 0x0a..0x1a
        // so the composited texture lands on the reference comp's interior level
        // rather than sitting ~5 levels brighter than it.
        juce::ColourGradient bgGradient(
            juce::Colour(0xff070707), 0, 0,
            juce::Colour(0xff121212), 0, bounds.getHeight(),
            false);
        g.setGradientFill(bgGradient);
        g.fillAll();

        // UI texture on top of the backdrop, under the grid and trace. Compositing
        // over the backdrop (rather than behind it) is what lets a crack darken the
        // grey it covers instead of merely tinting it — the cracks in the artwork
        // are high-alpha but dark, so drawn behind an opaque backdrop they vanish.
        // The source rect is this component's own position in the parent, which is
        // where the artwork was authored to line up.
        if (textureBase.isValid())
        {
            const int sx = getX(), sy = getY(), w = getWidth(), h = getHeight();
            // textureSurface applies to BOTH layers: EXTREME should read as busier,
            // not brighter, so the base artwork eases back as the cracks come in
            // instead of the two stacking up.
            g.setOpacity(textureOpacity * textureSurface);
            g.drawImage(textureBase, 0, 0, w, h, sx, sy, w, h);

            if (extremeMix > 0.001f && textureExtreme.isValid())
            {
                g.setOpacity(textureOpacity * textureSurface * extremeMix);
                g.drawImage(textureExtreme, 0, 0, w, h, sx, sy, w, h);
            }

            g.setOpacity(1.0f);
        }

        // Draw grid with better styling
        g.setColour(juce::Colours::grey.withAlpha(0.15f));

        // Vertical grid lines
        const int numVerticalLines = 8;
        for (int i = 1; i < numVerticalLines; ++i)
        {
            float x = bounds.getWidth() * i / (float)numVerticalLines;
            g.drawLine(x, 0, x, bounds.getHeight(), 1.0f);
        }

        // Horizontal grid lines at 25% and 75% only. i == 2 would land exactly on
        // the centre, and nothing is drawn across the middle of the scope any
        // more - see the zero reference note below.
        for (int i = 1; i < 4; ++i)
        {
            if (i == 2)
                continue;

            float y = bounds.getHeight() * i / 4.0f;
            g.drawLine(0, y, bounds.getWidth(), y, 1.0f);
        }

        // No zero reference is drawn. It used to sit here at grey 0.4, and with
        // the flat idle trace on top of it the middle of the scope was always a
        // line - which read as a divider rather than a graticule. Nothing is
        // drawn across the centre now: idle shows an empty grid, and once audio
        // arrives the only thing crossing the middle is the waveform itself.

        // Draw waveforms with neon red glow effect
        if (stereoMode)
        {
            drawChannelWithGlow(g, 0, juce::Colour(0xffFF0044)); // Neon red with glow

            if (cachedBuffer.getNumChannels() > 1)
            {
                drawChannelWithGlow(g, 1, juce::Colour(0xffFF3366)); // Light neon red with glow
            }
        }
        else
        {
            drawMonoWithGlow(g, juce::Colour(0xffFF0044)); // Summed mono with channel-0 color
        }

        // Draw border
        g.setColour(juce::Colours::grey.withAlpha(0.3f));
        g.drawRect(bounds, 1.0f);
    }

    void timerCallback() override
    {
        if (getWidth() > 0 && getHeight() > 0)
        {
            processor.fillScopeBuffer(cachedBuffer);

            // Is there actually a waveform on screen? Smoothed towards the
            // target so the centre line eases in and out instead of strobing at
            // the 30 Hz refresh whenever the signal hovers around the threshold.
            {
                const int numSamples = cachedBuffer.getNumSamples();
                float loudest = 0.0f;
                for (int ch = 0; ch < 2; ++ch)
                {
                    const float peak = ch < cachedBuffer.getNumChannels()
                                     ? cachedBuffer.getMagnitude(ch, 0, numSamples)
                                     : 0.0f;
                    const float target = peak > 0.002f ? 1.0f : 0.0f;   // ~-54 dBFS
                    channelPresence[ch] += (target - channelPresence[ch]) * 0.15f;
                    loudest = juce::jmax(loudest, channelPresence[ch]);
                }
                signalPresence = loudest;
            }

            // Rising zero-crossing trigger on left channel
            triggerOffset = 0;
            const int totalSamples = cachedBuffer.getNumSamples();
            const int displayPoints = totalSamples - DSPConstants::SCOPE_TRIGGER_MARGIN;
            const int searchEnd = juce::jmin(DSPConstants::SCOPE_TRIGGER_MARGIN,
                                              totalSamples - displayPoints);
            if (searchEnd > 1 && displayPoints > 0)
            {
                const float* ch0 = cachedBuffer.getReadPointer(0);
                for (int i = 1; i < searchEnd; ++i)
                {
                    if (ch0[i - 1] <= 0.0f && ch0[i] > 0.0f)
                    {
                        triggerOffset = i;
                        break;
                    }
                }
            }

            repaint();
        }
    }

private:
    PluginProcessor& processor;
    juce::AudioBuffer<float> cachedBuffer;   // Use this for drawing
    bool stereoMode = true;
    int triggerOffset = 0;
    // 0 = channel is silent, 1 = it has a waveform. Tracked per channel, not
    // across the buffer: a mono source leaves the other channel flat, and a flat
    // channel drawn at full alpha is a hard line across the centre of the scope
    // sitting next to the live one. Smoothed so traces fade rather than blink.
    float channelPresence[2] = { 0.0f, 0.0f };
    float signalPresence = 0.0f;   // max across channels, for summed mono mode

    // Crack layers, scaled to the full editor size by the editor; this component
    // samples the slice under its own bounds. extremeMix is the eased crossfade
    // opacity, pushed in by the editor.
    juce::Image textureBase, textureExtreme;
    float extremeMix = 0.0f;
    float textureOpacity = 1.0f;   // kTextureOpacity, pushed in with the layers
    float textureSurface = 1.0f;   // 1 at rest, pulled back while EXTREME is in
    // Window of samples spanned by the display. Unlike SCOPE_DISPLAY_POINTS
    // (path resolution cap), this is what the scope-length slider controls.
    int displayLength = DSPConstants::SCOPE_DISPLAY_POINTS;

    // Build a waveform path from an arbitrary sample reader.
    // readSample(index) returns the float sample at the given (trigger-relative) index.
    juce::Path buildWaveformPath(int numSamples, std::function<float(int)> readSample)
    {
        auto bounds = getLocalBounds().toFloat();
        const float height = bounds.getHeight();
        const float width = bounds.getWidth();

        juce::Path path;
        const int numPoints = juce::jmin(DSPConstants::SCOPE_DISPLAY_POINTS, numSamples);
        if (numPoints < 2 || width < 2 || height < 2) return path;

        bool pathStarted = false;

        for (int i = 0; i < numPoints; ++i)
        {
            const float bufferPos = (float)i * (float)(numSamples - 1) / (float)(numPoints - 1);
            const int bufferIndex = juce::jlimit(0, numSamples - 1, (int)bufferPos);
            const float fraction = bufferPos - bufferIndex;

            float sample;
            if (bufferIndex < numSamples - 1 && fraction > 0.0f)
                sample = readSample(bufferIndex) + fraction * (readSample(bufferIndex + 1) - readSample(bufferIndex));
            else
                sample = readSample(bufferIndex);

            if (!std::isfinite(sample))
                continue;

            sample = juce::jlimit(-1.0f, 1.0f, sample);

            const float x = bounds.getX() + ((float)i / (float)(numPoints - 1)) * width;
            const float y = bounds.getY() + (0.5f - sample * 0.45f) * height;

            if (!std::isfinite(x) || !std::isfinite(y))
                continue;

            const float clampedX = juce::jlimit(bounds.getX(), bounds.getRight(), x);
            const float clampedY = juce::jlimit(bounds.getY(), bounds.getBottom(), y);

            if (!pathStarted)
            {
                path.startNewSubPath(clampedX, clampedY);
                pathStarted = true;
            }
            else
            {
                path.lineTo(clampedX, clampedY);
            }
        }

        return path;
    }

    void strokeWithGlow(juce::Graphics& g, const juce::Path& path, juce::Colour colour,
                        float mainAlpha, float presence)
    {
        if (path.isEmpty()) return;

        // Silence is a flat buffer, which draws as a hard neon line straight
        // across the middle of the scope - indistinguishable from a divider.
        // presence is per channel, so a mono source hides the silent channel's
        // flat trace while the live one keeps drawing normally.
        if (presence <= 0.001f) return;

        g.setColour(colour.withAlpha(0.25f * presence));
        g.strokePath(path, juce::PathStrokeType(3.0f));
        g.setColour(colour.withAlpha(mainAlpha * presence));
        g.strokePath(path, juce::PathStrokeType(1.0f));
    }

    void drawChannelWithGlow(juce::Graphics& g, int channel, juce::Colour colour)
    {
        const int numSamples = juce::jmin(displayLength,
                                           cachedBuffer.getNumSamples() - triggerOffset);
        if (numSamples < 2 || channel >= cachedBuffer.getNumChannels()) return;

        auto readSample = [&](int idx) {
            return cachedBuffer.getSample(channel, triggerOffset + idx);
        };
        strokeWithGlow(g, buildWaveformPath(numSamples, readSample), colour,
                       channel == 0 ? 0.9f : 0.6f,
                       channelPresence[juce::jlimit(0, 1, channel)]);
    }

    void drawMonoWithGlow(juce::Graphics& g, juce::Colour colour)
    {
        const int numSamples = juce::jmin(displayLength,
                                           cachedBuffer.getNumSamples() - triggerOffset);
        const int numChannels = cachedBuffer.getNumChannels();
        if (numSamples < 2 || numChannels < 1) return;

        std::function<float(int)> readSample;
        if (numChannels >= 2)
            readSample = [&](int idx) {
                return (cachedBuffer.getSample(0, triggerOffset + idx) +
                        cachedBuffer.getSample(1, triggerOffset + idx)) * 0.5f;
            };
        else
            readSample = [&](int idx) {
                return cachedBuffer.getSample(0, triggerOffset + idx);
            };

        strokeWithGlow(g, buildWaveformPath(numSamples, readSample), colour, 0.9f, signalPresence);
    }
};

// Gain Reduction Meter Component
class GainReductionMeter : public juce::Component, public juce::Timer
{
public:
    GainReductionMeter(PluginProcessor& p) : processor(p)
    {
        startTimerHz(DSPConstants::METER_REFRESH_RATE_HZ);
    }

    // Vertical strip of 5 round LEDs, illuminating top-down as gain
    // reduction increases. Layout scales uniformly from the spec's 26x72
    // reference.
    void paint(juce::Graphics& g) override
    {
        auto housing = getLocalBounds().toFloat();

        // Uniform scale from the reference housing (26 wide x 72 tall).
        const float s   = juce::jmin(housing.getWidth() / 26.0f, housing.getHeight() / 72.0f);
        const float ledD   = 8.0f * s;
        const float gap    = 5.0f * s;
        const float padY   = 10.0f * s;
        const float r      = ledD * 0.5f;
        const float cx     = housing.getCentreX();

        // ── LEDs (index 0 = top = heaviest GR) ──
        const float thresholds[5] = { 0.85f, 0.60f, 0.35f, 0.15f, 0.0f };
        const juce::Colour onColours[5] = {
            juce::Colour(0xffc42020),  // red
            juce::Colour(0xffc47a20),  // dark amber
            juce::Colour(0xffd4a017),  // amber
            juce::Colour(0xff3ecf72),  // green
            juce::Colour(0xff3ecf72),  // green
        };
        const juce::Colour offColour(0xff1e1e1e);

        const float startY = housing.getY() + padY;
        for (int i = 0; i < 5; ++i)
        {
            const float cy = startY + r + i * (ledD + gap);
            const bool  on = displayGR >= thresholds[i];
            const auto  col = on ? onColours[i] : offColour;

            if (on)
            {
                // Glow pass: wide, low-alpha bloom (same trick as knob arcs).
                g.setColour(col.withAlpha(0.25f));
                g.fillEllipse(cx - r * 2.0f, cy - r * 2.0f, ledD * 2.0f, ledD * 2.0f);
            }

            // LED body.
            g.setColour(col);
            g.fillEllipse(cx - r, cy - r, ledD, ledD);

            // Border.
            g.setColour(on ? col.withAlpha(0.3f) : juce::Colour(0xff2a2a2a));
            g.drawEllipse(cx - r, cy - r, ledD, ledD, 1.0f);

            if (on)
            {
                // Top-left specular highlight.
                g.setColour(juce::Colours::white.withAlpha(0.22f));
                g.fillEllipse(cx - r * 0.7f, cy - r * 0.75f, r * 0.7f, r * 0.55f);
            }
            else
            {
                // Inset shadow on the off LED.
                juce::ColourGradient shadow(
                    juce::Colour(0x66000000), cx, cy - r,
                    juce::Colours::transparentBlack, cx, cy,
                    false);
                g.setGradientFill(shadow);
                g.fillEllipse(cx - r, cy - r, ledD, ledD);
            }
        }
    }

    void timerCallback() override
    {
        // Convert dB reduction to normalised 0..1 (1.0 = METER_MAX_DB or more).
        const float rawDB = processor.currentGainReductionDB.load(std::memory_order_relaxed);
        const float rawGR = juce::jlimit(0.0f, 1.0f, rawDB / DSPConstants::METER_MAX_DB);

        // VCA-style ballistics: fast attack, slow release.
        const float attack  = 0.85f;
        const float release = 0.97f;
        const float coeff = (rawGR > displayGR) ? attack : release;
        displayGR = displayGR * coeff + rawGR * (1.0f - coeff);

        repaint();
    }

private:
    PluginProcessor& processor;
    float displayGR = 0.0f;  // normalised 0..1, smoothed for display
};

// Phase Correlation Meter - horizontal bar with needle (-1 to +1)
class PhaseCorrelationMeter : public juce::Component, public juce::Timer
{
public:
    PhaseCorrelationMeter(PluginProcessor& p) : processor(p)
    {
        startTimerHz(30);
    }

    void paint(juce::Graphics& g) override
    {
        auto bounds = getLocalBounds().toFloat();

        // Background
        g.setColour(juce::Colour(0xFF080808));
        g.fillRect(bounds);

        // Border
        g.setColour(juce::Colours::grey.withAlpha(0.3f));
        g.drawRect(bounds, 1.0f);

        // Labels
        g.setFont(juce::Font(8.0f));
        g.setColour(juce::Colour(0xFFFF4466));
        g.drawText("-1", bounds.withTrimmedLeft(6.0f).withWidth(16.0f), juce::Justification::centredLeft, false);
        g.setColour(juce::Colour(0xFF44FF88));
        g.drawText("+1", bounds.withTrimmedRight(6.0f).removeFromRight(16.0f), juce::Justification::centredRight, false);

        // Track
        float trackHeight = 5.0f;
        float trackY = bounds.getCentreY() - trackHeight / 2.0f;
        float trackLeft = bounds.getX() + 26.0f;
        float trackRight = bounds.getRight() - 26.0f;
        float trackWidth = trackRight - trackLeft;
        auto trackBounds = juce::Rectangle<float>(trackLeft, trackY, trackWidth, trackHeight);

        g.setColour(juce::Colour(0xFF111111));
        g.fillRoundedRectangle(trackBounds, 3.0f);

        // Tick marks at 0/25/50/75/100%
        g.setColour(juce::Colour(0xFF333333));
        for (int i = 0; i <= 4; ++i)
        {
            float tickX = trackLeft + trackWidth * (float)i / 4.0f;
            float tickH = (i == 2) ? 5.0f : 3.0f;
            g.drawLine(tickX, trackY - 1.0f, tickX, trackY + tickH + 1.0f, 1.0f);
        }

        // Needle position: -1.0 maps to left, +1.0 maps to right
        float normalizedPos = (smoothedCorrelation + 1.0f) / 2.0f;
        float needleX = trackLeft + normalizedPos * trackWidth;

        // Glow trail
        juce::ColourGradient trail(
            juce::Colour(0xFF44FF88).withAlpha(0.3f), needleX, trackY,
            juce::Colours::transparentBlack, needleX - 24.0f, trackY,
            false);
        g.setGradientFill(trail);
        g.fillRect(needleX - 24.0f, trackY, 24.0f, trackHeight);

        // Needle
        g.setColour(juce::Colour(0xFF44FF88));
        g.fillRoundedRectangle(needleX - 1.5f, trackY - 1.0f, 3.0f, trackHeight + 2.0f, 1.0f);
    }

    void timerCallback() override
    {
        float raw = processor.phaseCorrelation.load(std::memory_order_relaxed);
        smoothedCorrelation += (raw - smoothedCorrelation) * 0.3f;
        repaint();
    }

private:
    PluginProcessor& processor;
    float smoothedCorrelation = 1.0f;
};

// Logo Title Component - Displays branded logo image, clickable link to monolitbeatz.com
class LogoTitle : public juce::Component
{
public:
    LogoTitle()
    {
        // Load logo image from binary data
        logoImage = juce::ImageCache::getFromMemory(
            BinaryData::Logo_Title_png,
            BinaryData::Logo_Title_pngSize
        );

        // Verify image loaded successfully
        if (!logoImage.isValid())
        {
            DBG("WARNING: Logo Title image failed to load!");
        }

        setMouseCursor(juce::MouseCursor::PointingHandCursor);
    }

    void paint(juce::Graphics& g) override
    {
        if (!logoImage.isValid())
        {
            // Fallback: draw error text for debugging
            g.setColour(juce::Colours::red.withAlpha(0.5f));
            g.setFont(12.0f);
            g.drawText("Logo Missing", getLocalBounds(), juce::Justification::centred);
            return;
        }

        // Draw logo with high quality interpolation
        g.setOpacity(1.0f);
        g.drawImage(logoImage, getLogoBounds(),
                    juce::RectanglePlacement::centred | juce::RectanglePlacement::onlyReduceInSize);
    }

    // Only the drawn logo reacts to the mouse; the rest of the header strip stays click-through
    bool hitTest(int x, int y) override
    {
        return logoImage.isValid() && getLogoBounds().contains((float)x, (float)y);
    }

    void mouseUp(const juce::MouseEvent& event) override
    {
        if (event.mouseWasClicked() && getLogoBounds().contains(event.position))
            juce::URL("https://monolitbeatz.com").launchInDefaultBrowser();
    }

private:
    // Area the logo is drawn into, centred, aspect-ratio preserved: at most a third of the
    // width and 46% of the title strip's height. The outline logo (aspect ~8.5) is then
    // ~195 px wide at 100%, clear of the toolbar buttons on both sides.
    juce::Rectangle<float> getLogoBounds() const
    {
        if (!logoImage.isValid())
            return {};

        auto bounds = getLocalBounds().toFloat();

        constexpr float maxWidthFraction  = 1.0f / 3.0f;
        constexpr float maxHeightFraction = 0.46f;
        auto scaledBounds = bounds.withSizeKeepingCentre(
            bounds.getWidth() * maxWidthFraction,
            bounds.getHeight() * maxHeightFraction
        );

        // Calculate scaling to fit within scaled bounds while maintaining aspect ratio
        const float imageAspect = (float)logoImage.getWidth() / (float)logoImage.getHeight();
        const float boundsAspect = scaledBounds.getWidth() / scaledBounds.getHeight();

        if (imageAspect > boundsAspect)
        {
            // Image is wider - fit to width
            float scaledHeight = scaledBounds.getWidth() / imageAspect;
            float yOffset = (scaledBounds.getHeight() - scaledHeight) * 0.5f;
            return { scaledBounds.getX(),
                     scaledBounds.getY() + yOffset,
                     scaledBounds.getWidth(),
                     scaledHeight };
        }

        // Image is taller - fit to height
        float scaledWidth = scaledBounds.getHeight() * imageAspect;
        float xOffset = (scaledBounds.getWidth() - scaledWidth) * 0.5f;
        return { scaledBounds.getX() + xOffset,
                 scaledBounds.getY(),
                 scaledWidth,
                 scaledBounds.getHeight() };
    }

    juce::Image logoImage;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(LogoTitle)
};

// Lock Icon Component
class LockIcon : public juce::Component
{
public:
    LockIcon() { setSize(16, 16); }

    void setLocked(bool shouldBeLocked)
    {
        isLocked = shouldBeLocked;
        repaint();
    }

    bool getLocked() const { return isLocked; }

    void paint(juce::Graphics& g) override
    {
        if (!isLocked) return;  // Don't draw if unlocked

        auto bounds = getLocalBounds().toFloat().reduced(2.0f);

        // Draw neon red lock icon
        g.setColour(juce::Colour(0xFF, 0x00, 0x44));  // Neon red

        // Lock body (rectangle)
        auto body = bounds.removeFromBottom(bounds.getHeight() * 0.6f);
        g.fillRoundedRectangle(body, 2.0f);

        // Lock shackle (arc)
        auto shackle = bounds;
        g.drawRoundedRectangle(shackle.reduced(2.0f, 0.0f), shackle.getWidth() * 0.3f, 2.0f);
    }

private:
    bool isLocked = false;
};

// Custom LookAndFeel for solid black checkbox with green tick
class CheckboxLookAndFeel : public juce::LookAndFeel_V4
{
public:
    void drawTickBox(juce::Graphics& g, juce::Component& component,
        float x, float y, float w, float h,
        bool ticked, bool isEnabled, bool isMouseOverButton, bool isButtonDown) override
    {
        juce::ignoreUnused(component, isEnabled, isMouseOverButton, isButtonDown);

        auto bounds = juce::Rectangle<float>(x, y, w, h).reduced(2.0f);

        // Draw solid black box
        g.setColour(juce::Colours::black);
        g.fillRoundedRectangle(bounds, 2.0f);

        // Draw white border for visibility
        g.setColour(juce::Colours::white);
        g.drawRoundedRectangle(bounds, 2.0f, 0.7f);

        // Draw neon red tick if checked
        if (ticked)
        {
            g.setColour(juce::Colour(0xFF, 0x00, 0x44));
            auto tick = bounds.reduced(w * 0.2f);
            g.fillRoundedRectangle(tick, 1.0f);
        }
    }
};

// Custom gear button that draws a gear icon programmatically
class GearButton : public juce::Button
{
public:
    GearButton() : juce::Button("Settings") {}

    void paintButton(juce::Graphics& g, bool isMouseOver, bool isButtonDown) override
    {
        auto bounds = getLocalBounds().toFloat().reduced(2.0f);
        auto centre = bounds.getCentre();
        float outerR = juce::jmin(bounds.getWidth(), bounds.getHeight()) * 0.45f;
        float innerR = outerR * 0.55f;
        float holeR = outerR * 0.28f;

        juce::Colour col = isButtonDown ? juce::Colours::white
                         : isMouseOver  ? juce::Colour(0xFFFF4466)
                                        : juce::Colour(0xFFFF0044);

        // Draw gear teeth
        const int numTeeth = 6;
        juce::Path gear;
        for (int i = 0; i < numTeeth * 2; ++i)
        {
            float angle = juce::MathConstants<float>::twoPi * i / (numTeeth * 2);
            float r = (i % 2 == 0) ? outerR : innerR;
            float x = centre.x + std::cos(angle) * r;
            float y = centre.y + std::sin(angle) * r;
            if (i == 0)
                gear.startNewSubPath(x, y);
            else
                gear.lineTo(x, y);
        }
        gear.closeSubPath();

        // Cut out center hole
        gear.addEllipse(centre.x - holeR, centre.y - holeR, holeR * 2, holeR * 2);
        gear.setUsingNonZeroWinding(false);

        g.setColour(col);
        g.fillPath(gear);
    }
};

// Custom button that draws an oscilloscope waveform glyph.
// Bright/filled when in full (Oscilloscope) mode, dim outline when compact.
class ScopeButton : public juce::Button
{
public:
    ScopeButton() : juce::Button("Oscilloscope") {}

    void setFullMode(bool shouldBeFull)
    {
        if (fullMode != shouldBeFull) { fullMode = shouldBeFull; repaint(); }
    }
    bool isFullMode() const { return fullMode; }

    void paintButton(juce::Graphics& g, bool isMouseOver, bool isButtonDown) override
    {
        auto bounds = getLocalBounds().toFloat().reduced(2.0f);

        juce::Colour col = isButtonDown ? juce::Colours::white
                         : isMouseOver  ? juce::Colour(0xFFFF4466)
                                        : juce::Colour(0xFFFF0044);
        if (!fullMode)
            col = col.withAlpha(0.45f); // dim when compact

        // Frame
        g.setColour(col.withAlpha(fullMode ? 0.5f : 0.3f));
        g.drawRoundedRectangle(bounds, 2.0f, 1.0f);

        // Waveform inside the frame
        auto wave = bounds.reduced(bounds.getWidth() * 0.14f, bounds.getHeight() * 0.20f);
        const float midY = wave.getCentreY();
        const float amp = wave.getHeight() * 0.5f;
        juce::Path p;
        const int steps = 24;
        for (int i = 0; i <= steps; ++i)
        {
            const float t = (float) i / (float) steps;
            const float x = wave.getX() + t * wave.getWidth();
            const float y = midY - std::sin(t * juce::MathConstants<float>::twoPi * 1.5f) * amp;
            if (i == 0) p.startNewSubPath(x, y);
            else        p.lineTo(x, y);
        }
        g.setColour(col);
        g.strokePath(p, juce::PathStrokeType(fullMode ? 1.6f : 1.0f,
                                             juce::PathStrokeType::curved,
                                             juce::PathStrokeType::rounded));
    }

private:
    bool fullMode = true;
};

// Toolbar quick-toggle for the free-draw Graphic EQ overlay. Draws a small
// graphic-EQ fader glyph; bright when the EQ overlay is active, dim otherwise
// (matches ScopeButton's active/dim convention). Stays in sync with the
// Settings "Overlay" selector via applyScopeOverlayMode.
class EqButton : public juce::Button
{
public:
    EqButton() : juce::Button("Graphic EQ") {}

    void setActive(bool shouldBeActive)
    {
        if (active != shouldBeActive) { active = shouldBeActive; repaint(); }
    }
    bool isActive() const { return active; }

    void paintButton(juce::Graphics& g, bool isMouseOver, bool isButtonDown) override
    {
        auto bounds = getLocalBounds().toFloat().reduced(2.0f);

        juce::Colour col = isButtonDown ? juce::Colours::white
                         : isMouseOver  ? juce::Colour(0xFFFF4466)
                                        : juce::Colour(0xFFFF0044);
        if (! active)
            col = col.withAlpha(0.45f); // dim when the EQ overlay is off

        // Frame (matches ScopeButton)
        g.setColour(col.withAlpha(active ? 0.5f : 0.3f));
        g.drawRoundedRectangle(bounds, 2.0f, 1.0f);

        // Three fader tracks with handles at varying heights — reads as a
        // graphic EQ, distinct from the scope's waveform glyph.
        auto area = bounds.reduced(bounds.getWidth() * 0.20f, bounds.getHeight() * 0.22f);
        constexpr int numBars = 3;
        const float pos[numBars] = { 0.30f, 0.68f, 0.48f }; // handle height (0=bottom,1=top)
        const float dotR = juce::jmax(1.1f, area.getWidth() * 0.10f);
        for (int i = 0; i < numBars; ++i)
        {
            const float x = area.getX() + (i + 0.5f) * area.getWidth() / (float) numBars;
            g.setColour(col.withAlpha(active ? 0.4f : 0.25f));
            g.drawLine(x, area.getY(), x, area.getBottom(), 1.0f);
            const float y = area.getBottom() - pos[i] * area.getHeight();
            g.setColour(col);
            g.fillEllipse(x - dotR, y - dotR, dotR * 2.0f, dotR * 2.0f);
        }
    }

private:
    bool active = false;
};

// Toolbar quick-toggle for the XY Morph pad overlay. Draws an XY-pad glyph
// (crosshair + handle dot); bright when the XY overlay is active, dim otherwise.
// Mutually exclusive with EqButton via the shared overlay mode.
class XyButton : public juce::Button
{
public:
    XyButton() : juce::Button("XY Morph") {}

    void setActive(bool shouldBeActive)
    {
        if (active != shouldBeActive) { active = shouldBeActive; repaint(); }
    }
    bool isActive() const { return active; }

    void paintButton(juce::Graphics& g, bool isMouseOver, bool isButtonDown) override
    {
        auto bounds = getLocalBounds().toFloat().reduced(2.0f);

        juce::Colour col = isButtonDown ? juce::Colours::white
                         : isMouseOver  ? juce::Colour(0xFFFF4466)
                                        : juce::Colour(0xFFFF0044);
        if (! active)
            col = col.withAlpha(0.45f); // dim when the XY overlay is off

        // Frame (matches ScopeButton / EqButton)
        g.setColour(col.withAlpha(active ? 0.5f : 0.3f));
        g.drawRoundedRectangle(bounds, 2.0f, 1.0f);

        // Crosshair + off-centre handle dot — reads as an XY morph pad.
        auto area = bounds.reduced(bounds.getWidth() * 0.18f, bounds.getHeight() * 0.18f);
        g.setColour(col.withAlpha(active ? 0.4f : 0.25f));
        g.drawLine(area.getX(), area.getCentreY(), area.getRight(), area.getCentreY(), 1.0f);
        g.drawLine(area.getCentreX(), area.getY(), area.getCentreX(), area.getBottom(), 1.0f);

        const float dotR = juce::jmax(1.4f, area.getWidth() * 0.16f);
        const float hx = area.getX() + area.getWidth()  * 0.68f;
        const float hy = area.getY() + area.getHeight() * 0.34f;
        g.setColour(col);
        g.fillEllipse(hx - dotR, hy - dotR, dotR * 2.0f, dotR * 2.0f);
    }

private:
    bool active = false;
};

// Toolbar indicator for Mono Input. Two circles: apart when the plugin is
// treating the input as stereo, overlapping when it is collapsing a mono source.
// It only appears when there is something to say - a mono source has been
// detected, or the switch is on - so it is never one more permanent icon.
class MonoButton : public juce::Button
{
public:
    MonoButton() : juce::Button("Mono Input") {}

    // active: Mono Input is on. attention: a mono source was detected while it is
    // off, which is the case worth interrupting someone for.
    void setState(bool isActive, bool wantsAttention)
    {
        if (active != isActive || attention != wantsAttention)
        {
            active = isActive;
            attention = wantsAttention;
            repaint();
        }
    }

    // 0..1, driven by the editor's existing 60Hz tick - no timer of its own.
    void setPulsePhase(float phase)
    {
        if (! attention)
            return;
        pulse = phase;
        repaint();
    }

    bool isActive() const { return active; }

    void paintButton(juce::Graphics& g, bool isMouseOver, bool isButtonDown) override
    {
        auto bounds = getLocalBounds().toFloat().reduced(2.0f);

        juce::Colour col = isButtonDown ? juce::Colours::white
                         : isMouseOver  ? juce::Colour(0xFFFF4466)
                                        : juce::Colour(0xFFFF0044);

        // Pulsing is what actually catches an eye; colour alone reads as decoration.
        float intensity = active ? 1.0f : 0.45f;
        if (attention)
            intensity = 0.5f + 0.5f * pulse;

        // Frame (matches ScopeButton / XyButton / EqButton)
        g.setColour(col.withAlpha(intensity * 0.6f));
        g.drawRoundedRectangle(bounds, 2.0f, 1.0f);

        // Two circles. Apart reads as two channels; overlapping reads as one
        // source in both - which is exactly what the switch does.
        // Radius comes from the WIDTH: two circles side by side span 4.2r, so
        // sizing from the height overflows the icon area and both states end up
        // looking like the same cramped blob.
        auto area = bounds.reduced(bounds.getWidth() * 0.14f, bounds.getHeight() * 0.22f);
        const float r  = juce::jmin(area.getHeight() * 0.5f, area.getWidth() / 4.4f);
        const float cy = area.getCentreY();

        // Centre distance carries the meaning: clearly apart for two channels,
        // well inside each other for one source in both.
        const float d  = active ? r * 1.05f : r * 2.2f;
        const float lx = area.getCentreX() - d * 0.5f;
        const float rx = area.getCentreX() + d * 0.5f;

        g.setColour(col.withAlpha(intensity));
        g.drawEllipse(lx - r, cy - r, r * 2.0f, r * 2.0f, 1.2f);
        g.drawEllipse(rx - r, cy - r, r * 2.0f, r * 2.0f, 1.2f);

        // Merged: fill the lens where they cross, so "one signal" is unmistakable
        // rather than just two rings that happen to touch.
        if (active)
        {
            // The lens where the two circles cross: width 2r - d, height set by the
            // chord at that separation. Filling it is what makes "one signal in
            // both" read at 24px rather than two rings that happen to touch.
            const float lensW = 2.0f * r - d;
            const float lensH = 2.0f * std::sqrt(juce::jmax(0.0f, r * r - (d * 0.5f) * (d * 0.5f)));
            g.setColour(col.withAlpha(intensity * 0.4f));
            g.fillEllipse(area.getCentreX() - lensW * 0.5f, cy - lensH * 0.5f, lensW, lensH);
        }
    }

private:
    bool active = false;
    bool attention = false;
    float pulse = 0.0f;
};

// Settings state for UI-only settings persisted via XML
struct SettingsState
{
    bool oscilloscopeEnabled = true;
    bool oscilloscopeStereo = true;
    bool tooltipsEnabled = true;
    int windowScalePercent = 80;
    int oversamplingMode = 2; // 0=Off, 1=2x, 2=4x
    int scopeLength = 512;
    bool bugReportsEnabled = true;
    // Which overlay owns the scope: 0 = Off (clicks pass through), 1 = XY Morph,
    // 2 = Graphic EQ. Replaces the legacy boolean xyMorph flag.
    int scopeOverlayMode = 0;
    // New instances start with the last profile chosen (the processor reads it).
    bool recallLastProfile = true;

    void saveToFile(const juce::File& file) const
    {
        // Starts from what is on disk, so attributes written on their own as
        // profiles load (lastProfile, profileImportFolder) survive an editor
        // saving its settings, including one opened before they were written.
        auto xml = juce::parseXML(file);
        if (xml == nullptr || ! xml->hasTagName("Settings"))
            xml = std::make_unique<juce::XmlElement>("Settings");
        xml->setAttribute("oscilloscope", oscilloscopeEnabled);
        xml->setAttribute("oscilloscopeStereo", oscilloscopeStereo);
        xml->setAttribute("tooltips", tooltipsEnabled);
        xml->setAttribute("windowScale", windowScalePercent);
        xml->setAttribute("oversampling", oversamplingMode);
        xml->setAttribute("scopeLength", scopeLength);
        xml->setAttribute("bugReports", bugReportsEnabled);
        xml->setAttribute("scopeOverlay", scopeOverlayMode);
        xml->setAttribute("recallLastProfile", recallLastProfile);
        xml->writeTo(file);
    }

    void loadFromFile(const juce::File& file)
    {
        if (!file.existsAsFile()) return;
        auto xml = juce::parseXML(file);
        if (xml == nullptr) return;
        oscilloscopeEnabled = xml->getBoolAttribute("oscilloscope", true);
        oscilloscopeStereo = xml->getBoolAttribute("oscilloscopeStereo", true);
        tooltipsEnabled = xml->getBoolAttribute("tooltips", true);
        windowScalePercent = xml->getIntAttribute("windowScale", 80);
        oversamplingMode = xml->getIntAttribute("oversampling", 2);
        scopeLength = xml->getIntAttribute("scopeLength", 512);
        bugReportsEnabled = xml->getBoolAttribute("bugReports", true);
        // Migrate the legacy boolean xyMorph flag → overlay mode (1 = XY Morph).
        const int legacyXy = xml->getBoolAttribute("xyMorph", false) ? 1 : 0;
        scopeOverlayMode = juce::jlimit(0, 2, xml->getIntAttribute("scopeOverlay", legacyXy));
        recallLastProfile = xml->getBoolAttribute("recallLastProfile", true);
    }
};

// Pill-shaped toggle LookAndFeel for settings overlay
class PillToggleLookAndFeel : public juce::LookAndFeel_V4
{
public:
    void drawTickBox(juce::Graphics& g, juce::Component&,
        float x, float y, float w, float h,
        bool ticked, bool, bool, bool) override
    {
        juce::ignoreUnused(w, h);
        const float pillW = 30.0f;
        const float pillH = 14.0f;
        const float pillX = x;
        const float pillY = y + (h - pillH) / 2.0f;
        const float knobDiameter = pillH - 4.0f;

        auto pillBounds = juce::Rectangle<float>(pillX, pillY, pillW, pillH);

        // Background
        g.setColour(ticked ? juce::Colour(0xFFFF2244).withAlpha(0.3f)
                           : juce::Colour(0xFF1A1A1A));
        g.fillRoundedRectangle(pillBounds, pillH / 2.0f);

        // Border
        g.setColour(ticked ? juce::Colour(0xFFFF2244) : juce::Colour(0xFF333333));
        g.drawRoundedRectangle(pillBounds, pillH / 2.0f, 1.0f);

        // Knob
        float knobX = ticked ? (pillX + pillW - knobDiameter - 3.0f)
                             : (pillX + 3.0f);
        float knobY = pillY + (pillH - knobDiameter) / 2.0f;
        g.setColour(ticked ? juce::Colour(0xFFFF2244) : juce::Colour(0xFF888888));
        g.fillEllipse(knobX, knobY, knobDiameter, knobDiameter);
    }
};

// Small modal dialog component for "Report a Bug" — holds the privacy notice,
// a free-text editor, and Send/Cancel buttons. Launched via
// juce::DialogWindow::LaunchOptions so JUCE owns and cleans up the window.
// Send stays off until there is text. After it, the dialog stays open and shows what
// became of the report (sending, sent, or saved for the next launch).
// The window is top-level and can outlive the editor, so it touches the processor only
// while `owner` (a component inside the editor) still exists; the owner closes it too.
class BugReportDialogContent : public juce::Component,
                               private juce::Timer
{
public:
    BugReportDialogContent (PluginProcessor& proc, juce::Component& ownerComponent)
        : processor (proc), owner (&ownerComponent)
    {
        addAndMakeVisible (noticeLabel);
        noticeLabel.setText (
            "Sends app version, OS and DAW name to help fix the issue -"
            " no personal data. Sent now, or on next launch if offline."
            " Please don't include personal information.",
            juce::dontSendNotification);
        noticeLabel.setJustificationType (juce::Justification::topLeft);
        noticeLabel.setFont (juce::Font (11.0f));
        noticeLabel.setColour (juce::Label::textColourId, juce::Colour (0xFFAAAAAA));

        addAndMakeVisible (textEditor);
        textEditor.setMultiLine (true, true);
        textEditor.setReturnKeyStartsNewLine (true);
        textEditor.setReadOnly (false);
        textEditor.setScrollbarsShown (true);
        textEditor.setCaretVisible (true);
        textEditor.setPopupMenuEnabled (true);
        textEditor.setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xFF1A1A1A));
        textEditor.setColour (juce::TextEditor::textColourId,       juce::Colours::white);
        textEditor.setColour (juce::TextEditor::outlineColourId,    juce::Colour (0xFF333333));
        textEditor.setInputRestrictions (diag::Report::maxMessageChars);
        textEditor.onTextChange = [this] { sendButton.setEnabled (textEditor.getText().trim().isNotEmpty()); };

        addAndMakeVisible (sendButton);
        sendButton.setButtonText ("Send");
        sendButton.setEnabled (false);
        sendButton.onClick = [this] { send(); };

        addChildComponent (statusLabel);
        statusLabel.setJustificationType (juce::Justification::centredLeft);
        statusLabel.setFont (juce::Font (11.0f));
        statusLabel.setColour (juce::Label::textColourId, juce::Colour (0xFFDDDDDD));

        addAndMakeVisible (cancelButton);
        cancelButton.setButtonText ("Cancel");
        cancelButton.onClick = [this]()
        {
            if (auto* dw = findParentComponentOfClass<juce::DialogWindow>())
                dw->exitModalState (0);
        };

        setSize (380, 242);   // 218px usable after reduced(12): fits label+editor+button row exactly
    }

    ~BugReportDialogContent() override = default;

    void resized() override
    {
        auto r = getLocalBounds().reduced (12);
        noticeLabel.setBounds (r.removeFromTop (66));
        r.removeFromTop (6);
        textEditor.setBounds (r.removeFromTop (110));
        r.removeFromTop (8);
        auto buttonRow = r.removeFromTop (28);
        cancelButton.setBounds (buttonRow.removeFromRight (80));
        buttonRow.removeFromRight (8);
        statusLabel.setBounds (buttonRow);   // takes Send's place once it is hidden
        sendButton.setBounds (buttonRow.removeFromRight (80));
    }

    void parentHierarchyChanged() override
    {
        // Focus the text field as soon as the dialog is on-screen so the user can type
        // immediately, instead of waiting for the window manager to focus the new window
        // (JUCE's AlertWindow does the same for its editors). Deferred one message tick
        // because the native window isn't focusable until after it has been shown.
        juce::Component::SafePointer<BugReportDialogContent> safe (this);
        juce::MessageManager::callAsync ([safe]
        {
            if (safe != nullptr && safe->isShowing())
                safe->textEditor.grabKeyboardFocus();
        });
    }

private:
    using Status = PluginProcessor::UserReportStatus;

    void send()
    {
        if (owner == nullptr)
            return;
        sentReport = processor.submitUserReport (textEditor.getText());
        textEditor.setReadOnly (true);
        sendButton.setVisible (false);
        cancelButton.setButtonText ("Close");
        statusLabel.setVisible (true);
        showStatus();
        startTimer (100);
    }

    void timerCallback() override { showStatus(); }

    void showStatus()
    {
        // Without the editor the processor may be gone: say what is certain and stop.
        if (owner == nullptr)
        {
            stopTimer();
            statusLabel.setText ("Saved: it will be sent.", juce::dontSendNotification);
            return;
        }
        const auto status = processor.userReportStatus (sentReport);
        if (status != Status::sending)
            stopTimer();
        statusLabel.setText (status == Status::sending ? "Sending..."
                           : status == Status::sent    ? "Sent. Thank you!"
                           : status == Status::saved   ? "Could not send now; saved for the next launch."
                                                       : "Could not save the report.",
                             juce::dontSendNotification);
    }

    PluginProcessor& processor;
    juce::Component::SafePointer<juce::Component> owner;
    juce::File       sentReport;
    juce::Label      noticeLabel;
    juce::TextEditor textEditor;
    juce::TextButton sendButton;
    juce::Label      statusLabel;
    juce::TextButton cancelButton;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BugReportDialogContent)
};

// Scrollable content for the settings overlay (everything below the fixed header).
// Lives inside a juce::Viewport so rows are never clipped at small window sizes.
class SettingsContent : public juce::Component,
                       private juce::Timer
{
public:
    // Summed height of all rows below the header (454px of content + 12px bottom slack).
    static constexpr int kContentHeight = 466;

    SettingsContent(juce::AudioProcessorValueTreeState& apvts, SettingsState& state, PluginProcessor& proc)
        : settingsState(state), processor(proc)
    {
        // Smooth Tone toggle (waveshaperClean: tone filter after the waveshaper). Labelled
        // "Anti-Alias" until 2.5; it never touched aliasing (the oversampler does that).
        addAndMakeVisible(smoothToneToggle);
        smoothToneToggle.setButtonText("");
        smoothToneToggle.setLookAndFeel(&pillLnf);
        cleanModeAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
            apvts, "waveshaperClean", smoothToneToggle);

        // Oversampling combo
        addAndMakeVisible(oversamplingCombo);
        oversamplingCombo.addItem("Off", 1);
        oversamplingCombo.addItem("2x", 2);
        oversamplingCombo.addItem("4x", 3);
        oversamplingCombo.setSelectedId(state.oversamplingMode + 1, juce::dontSendNotification);
        oversamplingCombo.setLookAndFeel(&comboLnf);
        oversamplingCombo.onChange = [this]() {
            int mode = oversamplingCombo.getSelectedId() - 1; // 0=Off, 1=2x, 2=4x
            settingsState.oversamplingMode = mode;
            processor.requestOversamplingRebuild(mode);
        };

        // Auto Gain toggle
        addAndMakeVisible(autoGainToggle);
        autoGainToggle.setButtonText("");
        autoGainToggle.setLookAndFeel(&pillLnf);
        autoGainAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
            apvts, "autoGainEnabled", autoGainToggle);

        // Linear Phase toggle (param linearPhaseDry). The ButtonAttachment keeps the toggle in sync
        // with the (host-automatable) parameter in both directions; the processor
        // listens to linearPhaseDry and rebuilds the oversampler itself, so no
        // manual rebuild trigger is needed here.
        addAndMakeVisible(linearPhaseToggle);
        linearPhaseToggle.setButtonText("");
        linearPhaseToggle.setLookAndFeel(&pillLnf);
        linearPhaseAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
            apvts, "linearPhaseDry", linearPhaseToggle);
        // Measured at 4x, 48 kHz: 38 samples of latency against 3 with it off.
        linearPhaseToggle.setTooltip("Linear-phase oversampling: no phase shift in the top octave, "
                                     "about 0.8 ms more latency. Off suits playing live.");

        // Mono Input toggle
        addAndMakeVisible(monoInputToggle);
        monoInputToggle.setButtonText("");
        monoInputToggle.setLookAndFeel(&pillLnf);
        monoInputAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
            apvts, "monoInput", monoInputToggle);

        // Slow poll purely so the Mono Input hint can appear while the panel is
        // open. It repaints only when the state actually flips, so an idle panel
        // costs one atomic load every 250ms.
        startTimerHz(4);

        // Window Scale combo
        addAndMakeVisible(windowScaleCombo);
        windowScaleCombo.addItem("70%", 70);
        windowScaleCombo.addItem("80%", 80);
        windowScaleCombo.addItem("90%", 90);
        windowScaleCombo.addItem("100%", 100);
        windowScaleCombo.setSelectedId(state.windowScalePercent, juce::dontSendNotification);
        windowScaleCombo.setLookAndFeel(&comboLnf);
        windowScaleCombo.onChange = [this]() {
            int percent = windowScaleCombo.getSelectedId();
            settingsState.windowScalePercent = percent;
            if (onWindowScaleChanged)
                onWindowScaleChanged(percent);
        };

        // Tooltips toggle
        addAndMakeVisible(tooltipsToggle);
        tooltipsToggle.setButtonText("");
        tooltipsToggle.setLookAndFeel(&pillLnf);
        tooltipsToggle.setToggleState(state.tooltipsEnabled, juce::dontSendNotification);
        tooltipsToggle.onClick = [this]() {
            settingsState.tooltipsEnabled = tooltipsToggle.getToggleState();
            if (onTooltipsChanged)
                onTooltipsChanged(settingsState.tooltipsEnabled);
        };

        // Oscilloscope toggle
        addAndMakeVisible(oscilloscopeToggle);
        oscilloscopeToggle.setButtonText("");
        oscilloscopeToggle.setLookAndFeel(&pillLnf);
        oscilloscopeToggle.setToggleState(state.oscilloscopeEnabled, juce::dontSendNotification);
        oscilloscopeToggle.onClick = [this]() {
            settingsState.oscilloscopeEnabled = oscilloscopeToggle.getToggleState();
            if (onOscilloscopeToggled)
                onOscilloscopeToggled(oscilloscopeToggle.getToggleState());
        };

        // Overlay selector — picks which overlay owns the oscilloscope: Off (clicks
        // pass through), XY Morph pad, or the free-draw Graphic EQ. Only one is
        // interactive at a time.
        addAndMakeVisible(overlayModeCombo);
        overlayModeCombo.addItem("Off", 1);
        overlayModeCombo.addItem("XY Morph", 2);
        overlayModeCombo.addItem("Graphic EQ", 3);
        overlayModeCombo.setSelectedId(state.scopeOverlayMode + 1, juce::dontSendNotification);
        overlayModeCombo.setLookAndFeel(&comboLnf);
        overlayModeCombo.onChange = [this]() {
            const int mode = overlayModeCombo.getSelectedId() - 1;  // 0=Off,1=XY,2=EQ
            settingsState.scopeOverlayMode = mode;
            if (onOverlayModeChanged)
                onOverlayModeChanged(mode);
        };

        // Scope Stereo/Mono toggle
        addAndMakeVisible(scopeStereoToggle);
        scopeStereoToggle.setButtonText("");
        scopeStereoToggle.setLookAndFeel(&pillLnf);
        scopeStereoToggle.setToggleState(state.oscilloscopeStereo, juce::dontSendNotification);
        scopeStereoToggle.onClick = [this]() {
            settingsState.oscilloscopeStereo = scopeStereoToggle.getToggleState();
            if (onScopeChannelModeChanged)
                onScopeChannelModeChanged(scopeStereoToggle.getToggleState());
        };

        // Scope Length slider
        addAndMakeVisible(scopeLengthSlider);
        scopeLengthSlider.setRange(64.0, 1024.0, 1.0);
        scopeLengthSlider.setValue(state.scopeLength, juce::dontSendNotification);
        scopeLengthSlider.setSliderStyle(juce::Slider::LinearHorizontal);
        scopeLengthSlider.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
        scopeLengthSlider.setColour(juce::Slider::trackColourId, juce::Colour(0xFFFF2244));
        scopeLengthSlider.setColour(juce::Slider::thumbColourId, juce::Colour(0xFFFF2244));
        scopeLengthSlider.setColour(juce::Slider::backgroundColourId, juce::Colour(0xFF333333));
        scopeLengthSlider.onValueChange = [this]() {
            int val = static_cast<int>(scopeLengthSlider.getValue());
            settingsState.scopeLength = val;
            if (onScopeLengthChanged)
                onScopeLengthChanged(val);
        };

        // Legacy Filter: the knob beside Input Gain is the v2.3 input filter instead
        // of Shape. A parameter, so it is saved with the session like Mono Input.
        addAndMakeVisible(legacyFilterToggle);
        legacyFilterToggle.setButtonText("");
        legacyFilterToggle.setLookAndFeel(&pillLnf);
        legacyFilterAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
            apvts, "legacyFilter", legacyFilterToggle);

        // Recall Profile: new instances start with the last profile chosen.
        addAndMakeVisible(recallProfileToggle);
        recallProfileToggle.setButtonText("");
        recallProfileToggle.setLookAndFeel(&pillLnf);
        recallProfileToggle.setToggleState(state.recallLastProfile, juce::dontSendNotification);
        recallProfileToggle.onClick = [this]() {
            settingsState.recallLastProfile = recallProfileToggle.getToggleState();
        };

        // Bug Reports consent toggle
        addAndMakeVisible(bugReportsToggle);
        bugReportsToggle.setButtonText("");
        bugReportsToggle.setLookAndFeel(&pillLnf);
        bugReportsToggle.setToggleState(state.bugReportsEnabled, juce::dontSendNotification);
        bugReportsToggle.onClick = [this]() {
            settingsState.bugReportsEnabled = bugReportsToggle.getToggleState();
            processor.setBugReportsEnabled(settingsState.bugReportsEnabled);
        };

        // Report a Bug button — opens the dialog
        addAndMakeVisible(reportBugButton);
        reportBugButton.onClick = [this]() {
            if (bugDialog != nullptr) { bugDialog->toFront(true); return; }
            auto* dialogContent = new BugReportDialogContent(processor, *this);
            juce::DialogWindow::LaunchOptions opts;
            opts.content.setOwned(dialogContent);
            opts.dialogTitle = "Report a Bug";
            opts.dialogBackgroundColour = juce::Colour(0xFF111111);
            opts.escapeKeyTriggersCloseButton = true;
            opts.useNativeTitleBar = false;
            opts.resizable = false;
            if (auto* dw = opts.launchAsync())
            {
                bugDialog = dw;
                dw->toFront (true);   // pull the new window to front + request focus now,
                                      // rather than waiting on the window manager
            }
        };
    }

    ~SettingsContent() override
    {
        // The dialog is a top-level window holding a reference to the processor:
        // close it with the editor rather than leave it to outlive the plugin.
        delete bugDialog.getComponent();
        smoothToneToggle.setLookAndFeel(nullptr);
        autoGainToggle.setLookAndFeel(nullptr);
        linearPhaseToggle.setLookAndFeel(nullptr);
        monoInputToggle.setLookAndFeel(nullptr);
        tooltipsToggle.setLookAndFeel(nullptr);
        oscilloscopeToggle.setLookAndFeel(nullptr);
        scopeStereoToggle.setLookAndFeel(nullptr);
        oversamplingCombo.setLookAndFeel(nullptr);
        windowScaleCombo.setLookAndFeel(nullptr);
        overlayModeCombo.setLookAndFeel(nullptr);
        bugReportsToggle.setLookAndFeel(nullptr);
        recallProfileToggle.setLookAndFeel(nullptr);
        legacyFilterToggle.setLookAndFeel(nullptr);
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(juce::Colour(0xFF111111)); // panel bg behind scrolled content (avoids smear)

        auto inner = getLocalBounds().toFloat();

        // PROCESSING section header
        g.setFont(Fonts::getOrbitron(9.0f, true));
        g.setColour(juce::Colour(0xFFFF2244).withAlpha(0.6f));
        g.drawText("PROCESSING", inner.removeFromTop(16.0f), juce::Justification::centredLeft);

        // Divider
        g.setColour(juce::Colour(0xFF282828));
        inner.removeFromTop(3.0f);
        g.fillRect(inner.removeFromTop(1.0f));
        inner.removeFromTop(6.0f);

        // Smooth Tone row label
        g.setFont(11.0f);
        g.setColour(juce::Colours::white);
        auto aaRow = inner.removeFromTop(20.0f);
        g.drawText("Smooth Tone", aaRow.removeFromLeft(140.0f), juce::Justification::centredLeft);
        inner.removeFromTop(4.0f);

        // Oversampling row label
        auto osRow = inner.removeFromTop(20.0f);
        g.drawText("Oversampling", osRow.removeFromLeft(140.0f), juce::Justification::centredLeft);
        inner.removeFromTop(4.0f);

        // Auto Gain row label
        auto agRow = inner.removeFromTop(20.0f);
        g.drawText("Auto Gain", agRow.removeFromLeft(140.0f), juce::Justification::centredLeft);
        inner.removeFromTop(4.0f);

        // Linear Phase row label (was "Lin. Phase Dry": it changes the whole path, not the dry one)
        auto lpRow = inner.removeFromTop(20.0f);
        g.drawText("Linear Phase", lpRow.removeFromLeft(140.0f), juce::Justification::centredLeft);
        inner.removeFromTop(4.0f);

        // Mono Input row label. Lit while the processor has seen a one-sided
        // signal, as a hint that this is the control you are looking for - the
        // audio is never changed on the strength of that detection.
        auto miRow = inner.removeFromTop(20.0f);
        const bool hint = processor.monoSourceDetected.load(std::memory_order_relaxed)
                          && ! monoInputToggle.getToggleState();
        g.setColour(hint ? juce::Colour(0xFFFF2244) : juce::Colours::white);
        g.drawText(hint ? "Mono Input  â" : "Mono Input",
                   miRow.removeFromLeft(140.0f), juce::Justification::centredLeft);
        g.setColour(juce::Colours::white);
        inner.removeFromTop(4.0f);

        // Legacy Filter row label
        auto lfRow = inner.removeFromTop(20.0f);
        g.drawText("Legacy Filter", lfRow.removeFromLeft(140.0f), juce::Justification::centredLeft);
        inner.removeFromTop(4.0f);

        // Recall Profile row label
        auto rpRow = inner.removeFromTop(20.0f);
        g.drawText("Recall Profile", rpRow.removeFromLeft(140.0f), juce::Justification::centredLeft);
        inner.removeFromTop(12.0f);

        // INTERFACE section header
        g.setFont(Fonts::getOrbitron(9.0f, true));
        g.setColour(juce::Colour(0xFFFF2244).withAlpha(0.6f));
        g.drawText("INTERFACE", inner.removeFromTop(16.0f), juce::Justification::centredLeft);

        // Divider
        g.setColour(juce::Colour(0xFF282828));
        inner.removeFromTop(3.0f);
        g.fillRect(inner.removeFromTop(1.0f));
        inner.removeFromTop(6.0f);

        // Window Scale row label
        g.setFont(11.0f);
        g.setColour(juce::Colours::white);
        auto wsRow = inner.removeFromTop(20.0f);
        g.drawText("Window Scale", wsRow.removeFromLeft(140.0f), juce::Justification::centredLeft);
        inner.removeFromTop(4.0f);

        // Tooltips row label
        auto ttRow = inner.removeFromTop(20.0f);
        g.drawText("Tooltips", ttRow.removeFromLeft(140.0f), juce::Justification::centredLeft);
        inner.removeFromTop(4.0f);

        // Oscilloscope row label
        auto scRow = inner.removeFromTop(20.0f);
        g.drawText("Oscilloscope", scRow.removeFromLeft(140.0f), juce::Justification::centredLeft);
        inner.removeFromTop(4.0f);

        // Overlay selector row label
        auto xyRow = inner.removeFromTop(20.0f);
        g.drawText("Overlay", xyRow.removeFromLeft(140.0f), juce::Justification::centredLeft);
        inner.removeFromTop(4.0f);

        // Stereo row label
        auto stRow = inner.removeFromTop(20.0f);
        g.drawText("Stereo", stRow.removeFromLeft(140.0f), juce::Justification::centredLeft);
        inner.removeFromTop(4.0f);

        // Scope Length row label
        auto slRow = inner.removeFromTop(20.0f);
        g.drawText("Scope Length", slRow.removeFromLeft(140.0f), juce::Justification::centredLeft);
        inner.removeFromTop(12.0f);

        // DIAGNOSTICS section header
        g.setFont(Fonts::getOrbitron(9.0f, true));
        g.setColour(juce::Colour(0xFFFF2244).withAlpha(0.6f));
        g.drawText("DIAGNOSTICS", inner.removeFromTop(16.0f), juce::Justification::centredLeft);

        // Divider
        g.setColour(juce::Colour(0xFF282828));
        inner.removeFromTop(3.0f);
        g.fillRect(inner.removeFromTop(1.0f));
        inner.removeFromTop(6.0f);

        // Bug Reports row label
        g.setFont(11.0f);
        g.setColour(juce::Colours::white);
        auto brRow = inner.removeFromTop(20.0f);
        g.drawText("Bug Reports", brRow.removeFromLeft(140.0f), juce::Justification::centredLeft);
        inner.removeFromTop(4.0f);

        // Report a Bug button (self-labelled — no row label needed)
        inner.removeFromTop(24.0f);
    }

    void resized() override
    {
        auto inner = getLocalBounds();

        // PROCESSING header + divider
        inner.removeFromTop(16);
        inner.removeFromTop(3);
        inner.removeFromTop(1);
        inner.removeFromTop(6);

        // Smooth Tone row
        auto aaRow = inner.removeFromTop(20);
        aaRow.removeFromLeft(140);
        smoothToneToggle.setBounds(aaRow.removeFromLeft(50).reduced(0, 2));
        inner.removeFromTop(4);

        // Oversampling row
        auto osRow = inner.removeFromTop(20);
        osRow.removeFromLeft(140);
        oversamplingCombo.setBounds(osRow.removeFromLeft(70).reduced(0, 2));
        inner.removeFromTop(4);

        // Auto Gain row
        auto agRow = inner.removeFromTop(20);
        agRow.removeFromLeft(140);
        autoGainToggle.setBounds(agRow.removeFromLeft(50).reduced(0, 2));
        inner.removeFromTop(4);

        // Linear Phase row
        auto lpRow = inner.removeFromTop(20);
        lpRow.removeFromLeft(140);
        linearPhaseToggle.setBounds(lpRow.removeFromLeft(50).reduced(0, 2));
        inner.removeFromTop(4);

        // Mono Input row - must stay in step with the label in paint()
        auto miRow = inner.removeFromTop(20);
        miRow.removeFromLeft(140);
        monoInputToggle.setBounds(miRow.removeFromLeft(50).reduced(0, 2));
        inner.removeFromTop(4);

        // Legacy Filter row - must stay in step with the label in paint()
        auto lfRow = inner.removeFromTop(20);
        lfRow.removeFromLeft(140);
        legacyFilterToggle.setBounds(lfRow.removeFromLeft(50).reduced(0, 2));
        inner.removeFromTop(4);

        // Recall Profile row - must stay in step with the label in paint()
        auto rpRow = inner.removeFromTop(20);
        rpRow.removeFromLeft(140);
        recallProfileToggle.setBounds(rpRow.removeFromLeft(50).reduced(0, 2));
        inner.removeFromTop(12);

        // INTERFACE header + divider
        inner.removeFromTop(16);
        inner.removeFromTop(3);
        inner.removeFromTop(1);
        inner.removeFromTop(6);

        // Window Scale row
        auto wsRow = inner.removeFromTop(20);
        wsRow.removeFromLeft(140);
        windowScaleCombo.setBounds(wsRow.removeFromLeft(70).reduced(0, 2));
        inner.removeFromTop(4);

        // Tooltips row
        auto ttRow = inner.removeFromTop(20);
        ttRow.removeFromLeft(140);
        tooltipsToggle.setBounds(ttRow.removeFromLeft(50).reduced(0, 2));
        inner.removeFromTop(4);

        // Oscilloscope row
        auto scRow = inner.removeFromTop(20);
        scRow.removeFromLeft(140);
        oscilloscopeToggle.setBounds(scRow.removeFromLeft(50).reduced(0, 2));
        inner.removeFromTop(4);

        // Overlay selector row
        auto xyRow = inner.removeFromTop(20);
        xyRow.removeFromLeft(140);
        overlayModeCombo.setBounds(xyRow.removeFromLeft(70).reduced(0, 2));
        inner.removeFromTop(4);

        // Stereo row
        auto stRow = inner.removeFromTop(20);
        stRow.removeFromLeft(140);
        scopeStereoToggle.setBounds(stRow.removeFromLeft(50).reduced(0, 2));
        inner.removeFromTop(4);

        // Scope Length row
        auto slRow = inner.removeFromTop(20);
        slRow.removeFromLeft(140);
        scopeLengthSlider.setBounds(slRow.removeFromLeft(130).reduced(0, 4));
        inner.removeFromTop(12);

        // DIAGNOSTICS header + divider
        inner.removeFromTop(16);
        inner.removeFromTop(3);
        inner.removeFromTop(1);
        inner.removeFromTop(6);

        // Bug Reports row
        auto brRow = inner.removeFromTop(20);
        brRow.removeFromLeft(140);
        bugReportsToggle.setBounds(brRow.removeFromLeft(50).reduced(0, 2));
        inner.removeFromTop(4);

        // Report a Bug button row
        auto rbRow = inner.removeFromTop(24);
        reportBugButton.setBounds(rbRow.removeFromLeft(200).reduced(0, 2));
    }

    std::function<void(bool)> onOscilloscopeToggled;
    std::function<void(int)>  onOverlayModeChanged;   // 0=Off, 1=XY Morph, 2=Graphic EQ
    std::function<void(bool)> onScopeChannelModeChanged;
    std::function<void(int)>  onWindowScaleChanged;
    std::function<void(int)>  onScopeLengthChanged;
    std::function<void(bool)> onTooltipsChanged;

private:
    SettingsState& settingsState;
    PluginProcessor& processor;
    PillToggleLookAndFeel pillLnf;

    struct OverlayComboLnf : public juce::LookAndFeel_V4
    {
        OverlayComboLnf()
        {
            setColour(juce::ComboBox::backgroundColourId, juce::Colour(0xFF1A1A1A));
            setColour(juce::ComboBox::textColourId, juce::Colours::white);
            setColour(juce::ComboBox::outlineColourId, juce::Colour(0xFF333333));
            setColour(juce::ComboBox::arrowColourId, juce::Colour(0xFFFF2244));
            setColour(juce::PopupMenu::backgroundColourId, juce::Colour(0xFF111111));
            setColour(juce::PopupMenu::textColourId, juce::Colours::white);
            setColour(juce::PopupMenu::highlightedBackgroundColourId, juce::Colour(0xFFFF2244).withAlpha(0.3f));
            setColour(juce::PopupMenu::highlightedTextColourId, juce::Colours::white);
        }
    } comboLnf;

    juce::ToggleButton smoothToneToggle;
    juce::ToggleButton autoGainToggle;
    juce::ToggleButton linearPhaseToggle;
    juce::ToggleButton monoInputToggle;
    juce::ToggleButton recallProfileToggle;
    juce::ToggleButton legacyFilterToggle;
    bool lastMonoHint = false;
    juce::ComboBox oversamplingCombo;
    juce::ComboBox windowScaleCombo;
    juce::ToggleButton tooltipsToggle;
    juce::ToggleButton oscilloscopeToggle;
    juce::ComboBox overlayModeCombo;
    juce::ToggleButton scopeStereoToggle;
    juce::Slider scopeLengthSlider;
    juce::ToggleButton bugReportsToggle;
    juce::TextButton reportBugButton { "Report a Bug" };
    juce::Component::SafePointer<juce::DialogWindow> bugDialog;   // open Report a Bug window, if any

    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> cleanModeAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> autoGainAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> linearPhaseAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> monoInputAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> legacyFilterAttachment;

    void timerCallback() override
    {
        const bool hint = processor.monoSourceDetected.load(std::memory_order_relaxed)
                          && ! monoInputToggle.getToggleState();
        if (hint != lastMonoHint)
        {
            lastMonoHint = hint;
            repaint();
        }
    }
};

// Settings overlay modal panel — fixed frame + header, with scrollable content.
class SettingsOverlay : public juce::Component
{
public:
    SettingsOverlay(juce::AudioProcessorValueTreeState& apvts, SettingsState& state, PluginProcessor& proc)
    {
        setInterceptsMouseClicks(true, true);

        content = std::make_unique<SettingsContent>(apvts, state, proc);
        content->onOscilloscopeToggled    = [this](bool b) { if (onOscilloscopeToggled)    onOscilloscopeToggled(b); };
        content->onOverlayModeChanged      = [this](int m)  { if (onOverlayModeChanged)      onOverlayModeChanged(m); };
        content->onScopeChannelModeChanged = [this](bool b) { if (onScopeChannelModeChanged) onScopeChannelModeChanged(b); };
        content->onWindowScaleChanged      = [this](int p)  { if (onWindowScaleChanged)      onWindowScaleChanged(p); };
        content->onScopeLengthChanged      = [this](int v)  { if (onScopeLengthChanged)      onScopeLengthChanged(v); };
        content->onTooltipsChanged         = [this](bool b) { if (onTooltipsChanged)         onTooltipsChanged(b); };

        addAndMakeVisible(viewport);
        viewport.setViewedComponent(content.get(), false); // overlay owns content
        viewport.setScrollBarsShown(true, false);          // vertical only
        viewport.setScrollBarThickness(8);
        viewport.getVerticalScrollBar().setColour(juce::ScrollBar::thumbColourId, juce::Colour(0xFFFF2244));
        viewport.getVerticalScrollBar().setColour(juce::ScrollBar::trackColourId, juce::Colour(0xFF333333));
    }

    void paint(juce::Graphics& g) override
    {
        // Dark backdrop
        g.fillAll(juce::Colour(0xD9000000));

        auto panelBounds = getPanelBounds();

        // Panel background + border
        g.setColour(juce::Colour(0xFF111111));
        g.fillRoundedRectangle(panelBounds, 6.0f);
        g.setColour(juce::Colour(0xFFFF2244));
        g.drawRoundedRectangle(panelBounds, 6.0f, 1.0f);

        // Header: "SETTINGS"
        auto inner = panelBounds.reduced(14.0f);
        g.setFont(Fonts::getOrbitron(10.0f, true));
        g.setColour(juce::Colour(0xFFFF2244));
        g.drawText("SETTINGS", inner.removeFromTop(15.0f), juce::Justification::centredLeft);

        // Close button (X) - top-right of panel
        auto closeBtn = getCloseBtnBounds();
        g.setColour(juce::Colour(0xFFFF2244));
        g.setFont(13.0f);
        g.drawText(juce::CharPointer_UTF8("\xc3\x97"), closeBtn, juce::Justification::centred);
    }

    void resized() override
    {
        auto panelBounds = getPanelBounds();
        auto inner = panelBounds.reduced(14.0f);
        inner.removeFromTop(15.0f); // header
        inner.removeFromTop(4.0f);  // gap

        viewport.setBounds(inner.toNearestInt());
        // Width excludes the vertical scrollbar when it is shown; reflows when not.
        content->setSize(viewport.getMaximumVisibleWidth(), SettingsContent::kContentHeight);
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        // Click outside panel closes overlay
        if (!getPanelBounds().contains(e.getPosition().toFloat()))
        {
            if (onClose) onClose();
            return;
        }

        // Close button (X)
        if (getCloseBtnBounds().contains(e.getPosition().toFloat()))
        {
            if (onClose) onClose();
            return;
        }
    }

    std::function<void()>     onClose;
    std::function<void(bool)> onOscilloscopeToggled;
    std::function<void(int)>  onOverlayModeChanged;   // 0=Off, 1=XY Morph, 2=Graphic EQ
    std::function<void(bool)> onScopeChannelModeChanged;
    std::function<void(int)>  onWindowScaleChanged;
    std::function<void(int)>  onScopeLengthChanged;
    std::function<void(bool)> onTooltipsChanged;

private:
    // Declared before the viewport so it outlives it: ~Viewport detaches the
    // (still-valid) viewed component before content is destroyed.
    std::unique_ptr<SettingsContent> content;
    juce::Viewport viewport;

    juce::Rectangle<float> getPanelBounds() const
    {
        const float panelW = 320.0f;
        const float panelH = juce::jmin(430.0f, static_cast<float>(getHeight()) - 10.0f);
        return juce::Rectangle<float>(panelW, panelH)
            .withCentre(getLocalBounds().getCentre().toFloat());
    }

    juce::Rectangle<float> getCloseBtnBounds() const
    {
        auto panel = getPanelBounds();
        return juce::Rectangle<float>(22.0f, 22.0f)
            .withPosition(panel.getRight() - 30.0f, panel.getY() + 8.0f);
    }
};

// One-time first-run consent notice, drawn in-canvas (no native window) so it is safe
// under headless hosts / pluginval. Mirrors the SettingsOverlay pattern.
class FirstRunNotice : public juce::Component
{
public:
    FirstRunNotice()
    {
        setInterceptsMouseClicks(true, true);

        addAndMakeVisible(gotItButton);
        gotItButton.setButtonText("Got it");
        gotItButton.onClick = [this]() { if (onDismiss) onDismiss(); };
        gotItButton.addShortcut(juce::KeyPress(juce::KeyPress::escapeKey)); // Esc dismisses
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(juce::Colour(0xD9000000)); // dim backdrop

        auto panel = getPanelBounds();
        g.setColour(juce::Colour(0xFF111111));
        g.fillRoundedRectangle(panel, 6.0f);
        g.setColour(juce::Colour(0xFFFF2244));
        g.drawRoundedRectangle(panel, 6.0f, 1.0f);

        auto inner = panel.reduced(16.0f);
        inner.removeFromBottom(34.0f); // reserve the button row
        g.setColour(juce::Colour(0xFFCCCCCC));
        g.setFont(juce::Font(13.0f));
        g.drawFittedText(
            "Monolit sends anonymous bug reports and a daily usage ping to help fix "
            "issues and see how the plugin is used. You can turn both off anytime in "
            "Settings.",
            inner.toNearestInt(), juce::Justification::topLeft, 4);
    }

    void resized() override
    {
        auto row = getPanelBounds().reduced(16.0f).removeFromBottom(26.0f);
        gotItButton.setBounds(row.removeFromRight(84.0f).toNearestInt());
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        if (!getPanelBounds().contains(e.getPosition().toFloat()))
            if (onDismiss) onDismiss();
    }

    std::function<void()> onDismiss;

private:
    juce::Rectangle<float> getPanelBounds() const
    {
        const float w = juce::jmin(300.0f, static_cast<float>(getWidth())  - 20.0f);
        const float h = juce::jmin(150.0f, static_cast<float>(getHeight()) - 20.0f);
        return juce::Rectangle<float>(w, h).withCentre(getLocalBounds().getCentre().toFloat());
    }

    juce::TextButton gotItButton;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(FirstRunNotice)
};

// Collapsible Tab Header for compression section
class CollapsibleTabHeader : public juce::Component
{
public:
    CollapsibleTabHeader(const juce::String& labelText)
    {
        label.setText(labelText, juce::dontSendNotification);
        label.setJustificationType(juce::Justification::centredRight);
        label.setColour(juce::Label::textColourId, juce::Colour(0xFF, 0x00, 0x44)); // Neon red
        label.setFont(juce::Font(14.0f, juce::Font::bold));
        label.setInterceptsMouseClicks(false, false); // Let parent handle clicks
        addAndMakeVisible(label);
    }

    void paint(juce::Graphics& g) override
    {
        auto bounds = getLocalBounds().toFloat();

        // Dark background
        g.setColour(juce::Colour(0xff1a1a1a));
        g.fillRoundedRectangle(bounds, 4.0f);

        // Neon red border (subtle)
        g.setColour(juce::Colour(0xFF, 0x00, 0x44).withAlpha(0.5f));
        g.drawRoundedRectangle(bounds.reduced(0.5f), 4.0f, 1.5f);

        // Draw chevron indicator on right side (scaled with the tab box)
        const float scale = bounds.getHeight() / 25.0f;  // base tab height is S(25)
        drawChevron(g, bounds.removeFromRight(25.0f * scale).reduced(5.0f * scale), scale);
    }

    void mouseDown(const juce::MouseEvent&) override
    {
        isExpanded = !isExpanded;
        repaint();

        if (onToggle)
            onToggle(isExpanded);
    }

    void setExpanded(bool expanded)
    {
        isExpanded = expanded;
        repaint();
    }

    bool getExpanded() const { return isExpanded; }

    std::function<void(bool)> onToggle; // Callback for state change

private:
    juce::Label label;
    bool isExpanded = true; // Default: expanded

    void drawChevron(juce::Graphics& g, juce::Rectangle<float> bounds, float scale)
    {
        juce::Path chevron;
        auto centre = bounds.getCentre();
        const float a = 6.0f * scale;
        const float b = 3.0f * scale;

        if (isExpanded)
        {
            // V shape (down chevron) - expanded state
            chevron.startNewSubPath(centre.x - a, centre.y - b);
            chevron.lineTo(centre.x, centre.y + b);
            chevron.lineTo(centre.x + a, centre.y - b);
        }
        else
        {
            // > shape (right chevron) - collapsed state
            chevron.startNewSubPath(centre.x - b, centre.y - a);
            chevron.lineTo(centre.x + b, centre.y);
            chevron.lineTo(centre.x - b, centre.y + a);
        }

        g.setColour(juce::Colour(0xFF, 0x00, 0x44)); // Neon red
        g.strokePath(chevron, juce::PathStrokeType(2.0f * scale));
    }

    void resized() override
    {
        auto bounds = getLocalBounds();
        // Scale the label font and chevron reserve with the tab box so the name
        // never gets ellipsized at smaller window scales (base tab height is S(25)).
        const float scale = getHeight() / 25.0f;
        label.setFont(juce::Font(14.0f * scale, juce::Font::bold));
        label.setBounds(bounds.removeFromLeft(bounds.getWidth() - juce::roundToInt(30.0f * scale)));
    }
};

// XY Morph pad overlay for the oscilloscope. Transparent at rest apart from its
// label; while dragged (and briefly after) it draws a puck at the morph position
// with a crosshair, a short trail and a readout, so the gesture is visible.
// Uses timer-based smoothing to prevent zipper noise during fast mouse movements.
class XYMorphPad : public juce::Component, public juce::Timer
{
public:
    XYMorphPad()
    {
        setInterceptsMouseClicks(true, false);
        setOpaque(false);
        setMouseCursor(juce::MouseCursor::CrosshairCursor);
        startTimerHz(30);  // 30Hz update rate for smooth parameter changes
    }

    ~XYMorphPad() override
    {
        stopTimer();
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        if (e.mods.isLeftButtonDown())
            pressAt(e.position);
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (isDragging)
            updateTargetPosition(e.position);  // Only updates target, timer does smoothing
    }

    void mouseUp(const juce::MouseEvent&) override
    {
        isDragging = false;
        feedback.release(now());
    }

    void timerCallback() override
    {
        if (isDragging && onPositionChanged)
        {
            // Smooth interpolation toward target position
            constexpr float smoothing = 0.3f;  // 0-1, higher = faster response
            currentX += (targetX - currentX) * smoothing;
            currentY += (targetY - currentY) * smoothing;

            onPositionChanged(currentX, currentY);
        }

        // Keep the trail ticking while the puck shows (so it collapses after the
        // drag stops); repaint only while there is something moving or fading.
        const bool visible = feedback.isVisible(now());
        if (visible)
            feedback.push(currentX, currentY);
        if (visible || wasVisible)
            repaint();
        wasVisible = visible;
    }

    void paint(juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        if (b.getWidth() < 2.0f || b.getHeight() < 2.0f)
            return;

        const juce::Colour neon(0xffFF0044);
        const float a = feedback.getAlpha(now());

        // Label, top-left like the Graphic EQ's; brighter while in use.
        g.setFont(9.0f);
        g.setColour(neon.withAlpha(0.45f + 0.4f * a));
        const auto labelArea = juce::Rectangle<float>(b.getX() + 8.0f, b.getY() + 4.0f,
                                                      b.getWidth() * 0.6f, 14.0f);
        juce::String label("XY MORPH");
        if (a > 0.0f && getReadout)
            label << "   " << getReadout();
        g.drawText(label, labelArea, juce::Justification::centredLeft);

        if (a <= 0.0f)
            return;

        auto toPixel = [&b](XYPadFeedback::Point p)
        {
            return juce::Point<float>(b.getX() + p.x * b.getWidth(),
                                      b.getY() + (1.0f - p.y) * b.getHeight());
        };

        // Axis hints: X is drive, Y is the Shape voicing.
        g.setColour(juce::Colours::white.withAlpha(0.35f * a));
        g.drawText("DRIVE >", b.reduced(8.0f, 4.0f).removeFromBottom(14.0f),
                   juce::Justification::centredRight);
        g.drawText("SCOOP", b.reduced(8.0f, 4.0f).withTrimmedTop(16.0f).removeFromTop(14.0f),
                   juce::Justification::centredLeft);
        g.drawText("BARK", b.reduced(8.0f, 4.0f).removeFromBottom(14.0f),
                   juce::Justification::centredLeft);

        const auto puck = toPixel(feedback.getTrailPoint(0));

        // Crosshair through the puck.
        g.setColour(neon.withAlpha(0.22f * a));
        g.drawHorizontalLine(juce::roundToInt(puck.y), b.getX(), b.getRight());
        g.drawVerticalLine(juce::roundToInt(puck.x), b.getY(), b.getBottom());

        // Trail, fading with age.
        const int n = feedback.getTrailSize();
        for (int i = 1; i < n; ++i)
        {
            const auto p0 = toPixel(feedback.getTrailPoint(i - 1));
            const auto p1 = toPixel(feedback.getTrailPoint(i));
            const float age = (float) i / (float) n;
            g.setColour(neon.withAlpha(0.7f * (1.0f - age) * a));
            g.drawLine({ p0, p1 }, 3.0f * (1.0f - age) + 0.8f);
        }

        // Glow, ring and core.
        constexpr float glowR = 26.0f, ringR = 11.0f, coreR = 4.5f;
        g.setGradientFill(juce::ColourGradient(neon.withAlpha(0.45f * a), puck,
                                               neon.withAlpha(0.0f), puck.translated(glowR, 0.0f),
                                               true));
        g.fillEllipse(juce::Rectangle<float>(glowR * 2.0f, glowR * 2.0f).withCentre(puck));
        g.setColour(neon.withAlpha(0.9f * a));
        g.drawEllipse(juce::Rectangle<float>(ringR * 2.0f, ringR * 2.0f).withCentre(puck), 1.5f);
        g.setColour(juce::Colour(0xffFFD0DC).withAlpha(a));
        g.fillEllipse(juce::Rectangle<float>(coreR * 2.0f, coreR * 2.0f).withCentre(puck));
    }

    // Callback when position changes
    std::function<void(float x, float y)> onPositionChanged;

    // Text shown next to the label while the pad is in use (e.g. "DRIVE 64%").
    std::function<juce::String()> getReadout;

   #if DISTORTION_UI_SNAPSHOT
    // Presses the pad at (x, y) in 0..1 pad coordinates and leaves it held.
    void holdForSnapshot(float x, float y)
    {
        pressAt({ x * (float) getWidth(), (1.0f - y) * (float) getHeight() });
    }
   #endif

private:
    bool isDragging = false;
    bool wasVisible = false;
    float targetX = 0.0f, targetY = 0.0f;    // Where mouse is pointing
    float currentX = 0.0f, currentY = 0.0f;  // Smoothed output position
    XYPadFeedback feedback;

    static double now() { return juce::Time::getMillisecondCounterHiRes() * 0.001; }

    void pressAt(juce::Point<float> position)
    {
        isDragging = true;
        updateTargetPosition(position);
        // Snap to target immediately on initial click (no lag)
        currentX = targetX;
        currentY = targetY;
        feedback.press(currentX, currentY);
        if (onPositionChanged)
            onPositionChanged(currentX, currentY);
        repaint();
    }

    void updateTargetPosition(juce::Point<float> position)
    {
        auto bounds = getLocalBounds().toFloat();
        if (bounds.getWidth() < 1 || bounds.getHeight() < 1)
            return;

        targetX = juce::jlimit(0.0f, 1.0f, position.x / bounds.getWidth());
        targetY = juce::jlimit(0.0f, 1.0f, 1.0f - position.y / bounds.getHeight()); // Invert Y
    }
};

//==============================================================================
// Free-draw graphic EQ overlay — sits over the oscilloscope (same slot as
// XYMorphPad). Drag to draw a curve: one dot per 1/3-octave band (31, 20 Hz to
// 20 kHz), -24..+12 dB, each the eqThird param of its band. The line drawn is the
// bank's real response: the overlay runs the processor's fit (GraphicEqCurve::fit)
// at the session's rate. Double-click flattens the curve. When not being dragged it
// mirrors the params, so preset recall and host automation are reflected live.
class GraphicEqOverlay : public juce::Component, public juce::Timer
{
public:
    static constexpr int kNumBands = DSPConstants::EQ_NUM_BANDS;
    using Bands = GraphicEqCurve::Bands;

    GraphicEqOverlay()
    {
        setInterceptsMouseClicks(false, false);  // enabled only in EQ mode
        setOpaque(false);
    }

    ~GraphicEqOverlay() override { stopTimer(); endGestures(); }

    // Hidden mid-drag (overlay switched off, scope folded): the mouse-up never
    // arrives, so close the host gestures here.
    void visibilityChanged() override
    {
        if (! isVisible())
        {
            dragging = false;
            endGestures();
        }
    }

    // Editor supplies these to read/write the APVTS eqThird params (drawn levels).
    std::function<float(int)>        getBandDb;
    std::function<void(int, float)>  onBandChanged;
    // A drag is one gesture per band it touches, so hosts record automation for it.
    std::function<void(int)>         onGestureBegin;
    std::function<void(int)>         onGestureEnd;
    // The host rate: the fit and the drawn response use it, so both leave out the
    // bands the DSP drops there.
    std::function<double()>          getSampleRate;
    // ...and the eqEnabled (master bypass) param.
    std::function<bool()>            getBypassed;      // true = EQ audio bypassed
    std::function<void(bool)>        onBypassToggle;   // set bypass state

    // Pull the current param values into the display curve (call when the EQ
    // mode becomes active, or on preset load).
    void syncFromParams()
    {
        if (getBandDb)
            for (int i = 0; i < kNumBands; ++i)
                targets[(size_t) i] = getBandDb(i);
        if (getBypassed)
            bypassed = getBypassed();
        refit();
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        if (! e.mods.isLeftButtonDown())
            return;

        // Power button (top-left) toggles the EQ bypass — one click, curve kept.
        if (powerButtonArea().contains(e.position))
        {
            bypassed = ! bypassed;
            if (onBypassToggle)
                onBypassToggle(bypassed);
            repaint();
            return;
        }

        if (e.getNumberOfClicks() >= 2)   // double-click resets the curve to flat
        {
            endGestures();
            dragging = false;
            flatten();
            return;
        }

        dragging = true;
        lastBand = -1;
        paintAt(e.position);
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (dragging)
            paintAt(e.position);
    }

    void mouseUp(const juce::MouseEvent&) override
    {
        dragging = false;
        endGestures();
        repaint();
    }

    void mouseMove(const juce::MouseEvent& e) override
    {
        const int band = powerButtonArea().contains(e.position) ? -1 : nearestBand(e.position.x);
        if (band != hoverBand) { hoverBand = band; repaint(); }
    }

    void mouseExit(const juce::MouseEvent&) override
    {
        if (hoverBand != -1) { hoverBand = -1; repaint(); }
    }

    void resized() override { curveDirty = true; }

    void timerCallback() override
    {
        // Mirror params while idle so automation / preset recall shows up, and
        // refit when the session's rate changes, as the processor does.
        if (dragging || ! getBandDb)
            return;

        bool changed = sampleRate() != fittedRate;
        for (int i = 0; i < kNumBands; ++i)
        {
            const float v = getBandDb(i);
            if (v != targets[(size_t) i])
            {
                targets[(size_t) i] = v;
                changed = true;
            }
        }
        if (getBypassed)
        {
            const bool b = getBypassed();
            if (b != bypassed) { bypassed = b; repaint(); }
        }
        if (changed)
            refit();
    }

    void paint(juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        if (b.getWidth() < 2.0f || b.getHeight() < 2.0f)
            return;

        const juce::Colour neon(0xffFF0044);
        // Whole curve dims when the EQ is bypassed (curve stays visible/editable).
        const float ca = bypassed ? 0.30f : 1.0f;

        // dB grid: 0 dB emphasised, every 6 dB faint. It dims with the curve, so a bypassed EQ
        // never draws its graticule brighter than its own curve.
        for (float db = DSPConstants::EQ_DRAW_MAX_DB - 6.0f; db > DSPConstants::EQ_DRAW_MIN_DB; db -= 6.0f)
        {
            g.setColour(juce::Colours::white.withAlpha((db == 0.0f ? 0.14f : 0.05f) * ca));
            g.drawHorizontalLine(juce::roundToInt(dbToY(db, b)), b.getX(), b.getRight());
        }

        // Frequency guides along the bottom.
        g.setFont(8.0f);
        for (const auto& [hz, text] : { std::pair<float, const char*> { 50.0f, "50" }, { 100.0f, "100" },
                                        { 200.0f, "200" }, { 500.0f, "500" }, { 1000.0f, "1k" },
                                        { 2000.0f, "2k" }, { 5000.0f, "5k" }, { 10000.0f, "10k" } })
        {
            const float x = freqToX(hz, b);
            g.setColour(juce::Colours::white.withAlpha(0.04f * ca));
            g.drawVerticalLine(juce::roundToInt(x), b.getY(), b.getBottom());
            g.setColour(juce::Colours::white.withAlpha(0.28f));
            g.drawText(text, juce::Rectangle<float>(x - 16.0f, b.getBottom() - 12.0f, 32.0f, 10.0f),
                       juce::Justification::centred);
        }

        // The bank's real response (cached; rebuilt when the gains or size change).
        if (curveDirty)
            rebuildCurve(b);

        juce::Path fill = curve;
        fill.lineTo(b.getRight(), dbToY(0.0f, b));
        fill.lineTo(b.getX(),     dbToY(0.0f, b));
        fill.closeSubPath();
        g.setColour(neon.withAlpha(0.12f * ca));
        g.fillPath(fill);

        g.setColour(neon.withAlpha(0.9f * ca));
        g.strokePath(curve, juce::PathStrokeType(1.6f));

        // The drawn dots.
        for (int i = 0; i < kNumBands; ++i)
        {
            const float x = bandX(i, b);
            // An end dot above 0 dB (host automation can set it) is "off": draw it there.
            const float level = GraphicEqCurve::isEdgeBand(i) ? juce::jmin(targets[(size_t) i], 0.0f) : targets[(size_t) i];
            const float y = dbToY(level, b);
            const bool active = std::abs(level) > 0.05f;
            const bool hot = i == hoverBand;
            const float r = hot ? 3.4f : 2.2f;
            g.setColour((active || hot ? neon : neon.withAlpha(0.45f)).withMultipliedAlpha(ca));
            g.fillEllipse(x - r, y - r, 2.0f * r, 2.0f * r);
        }

        // Cutoff markers: a ring on the curve at each active end filter's cutoff, named above.
        for (const int end : { DSPConstants::EQ_HP_BAND, DSPConstants::EQ_LP_BAND })
        {
            const bool hp = end == DSPConstants::EQ_HP_BAND;
            if (! GraphicEqCurve::edgeOn(hp, targets[(size_t) end], sampleRate()))
                continue;
            const double sr = sampleRate();
            const double hz = GraphicEqCurve::edgeCutoffHz(hp, targets[(size_t) end], sr);
            const float x = freqToX((float) hz, b);
            const float db = (float) GraphicEqCurve::totalDb(gains, targets, hz, sr);
            const float y = juce::jlimit(b.getY(), b.getBottom(), dbToY(db, b));
            g.setColour(neon.withAlpha(0.9f * ca));
            g.drawEllipse(x - 3.4f, y - 3.4f, 6.8f, 6.8f, 1.2f);

            const juce::String num = hz < 1000.0 ? juce::String(juce::roundToInt(hz))
                                                 : juce::String(hz / 1000.0, 1).trimCharactersAtEnd("0").trimCharactersAtEnd(".") + "k";
            g.setFont(8.0f);
            auto text = juce::Rectangle<float>(x - 20.0f, y - 10.0f - 5.0f, 40.0f, 10.0f)
                            .constrainedWithin(b);
            g.drawText((hp ? "HP " : "LP ") + num, text, juce::Justification::centred);
        }

        // Power / bypass button (top-left): ring + top stroke. Lit neon when the
        // EQ is active, dim grey when bypassed.
        auto pb = powerButtonArea();
        const juce::Colour powerCol = bypassed ? juce::Colour(0xff777777) : neon;
        auto ring = pb.reduced(pb.getWidth() * 0.22f);
        g.setColour(powerCol);
        g.drawEllipse(ring, 1.4f);
        // "break" the ring at the top and draw the power stem through it
        g.setColour(juce::Colours::black);
        g.fillRect(ring.getCentreX() - 1.6f, ring.getY() - 1.0f, 3.2f, 3.0f);
        g.setColour(powerCol);
        g.drawLine(ring.getCentreX(), ring.getY() - 1.0f,
                   ring.getCentreX(), ring.getCentreY(), 1.4f);

        // Label, to the right of the power button; the band under the mouse and
        // its drawn level follow it.
        juce::String label = bypassed ? "GRAPHIC EQ  (BYPASSED)" : "GRAPHIC EQ";
        if (hoverBand >= 0 && GraphicEqCurve::isEdgeBand(hoverBand))
        {
            const bool hp = hoverBand == DSPConstants::EQ_HP_BAND;
            const float dot = targets[(size_t) hoverBand];
            label << "   " << (hp ? "HIGH PASS  " : "LOW PASS  ");
            if (GraphicEqCurve::edgeOn(hp, dot, sampleRate()))
            {
                const double hz = GraphicEqCurve::edgeCutoffHz(hp, dot, sampleRate());
                label << (hz >= 1000.0 ? juce::String(hz / 1000.0, 2) + " kHz" : juce::String(juce::roundToInt(hz)) + " Hz");
            }
            else
            {
                label << "OFF";
            }
        }
        else if (hoverBand >= 0)
            label << "   " << PluginProcessor::eqBandName(hoverBand) << "  "
                  << juce::String(targets[(size_t) hoverBand], 1) << " dB";
        g.setColour(neon.withAlpha(0.55f));
        g.setFont(9.0f);
        auto labelArea = juce::Rectangle<float>(pb.getRight() + 4.0f, pb.getY(),
                                                b.getWidth() * 0.6f, pb.getHeight());
        g.drawText(label, labelArea, juce::Justification::centredLeft);
    }

private:
    Bands targets { };   // the drawn dots (dB), as the params hold them
    GraphicEqCurve::Gains gains { };     // the peak gains the processor fits from them
    double fittedRate = 0.0;
    std::array<bool, kNumBands> inGesture { };
    juce::Path curve;
    bool  curveDirty = true;
    bool  dragging = false;
    bool  bypassed = false;
    int   hoverBand = -1;
    int   lastBand = -1;
    float lastDb   = 0.0f;

    // Hit/paint area for the power (bypass) button — top-left corner. Kept on the
    // left because the LFO/Compression panels expand over the scope's top-right.
    juce::Rectangle<float> powerButtonArea() const
    {
        auto b = getLocalBounds().toFloat();
        constexpr float sz = 18.0f;
        // Nudged down so it clears the global-Mix slider that sits at the scope's
        // top edge, and kept on the left of the LFO/Compression panels.
        return { b.getX() + 6.0f, b.getY() + 20.0f, sz, sz };
    }

    // -24 dB at the bottom, +12 dB at the top.
    float dbToY(float db, juce::Rectangle<float> b) const
    {
        const float t = (DSPConstants::EQ_DRAW_MAX_DB - db)
                      / (DSPConstants::EQ_DRAW_MAX_DB - DSPConstants::EQ_DRAW_MIN_DB);
        return b.getY() + t * b.getHeight();
    }

    float yToDb(float y, juce::Rectangle<float> b) const
    {
        const float t = (y - b.getY()) / b.getHeight();
        return juce::jlimit(DSPConstants::EQ_DRAW_MIN_DB, DSPConstants::EQ_DRAW_MAX_DB,
                            DSPConstants::EQ_DRAW_MAX_DB
                                - t * (DSPConstants::EQ_DRAW_MAX_DB - DSPConstants::EQ_DRAW_MIN_DB));
    }

    // The bands are evenly spaced in log frequency, 1/3 octave apart, so the x axis
    // is one band slot per 1/3 octave with 1 kHz (band 17) as the reference.
    static constexpr int kRefBand = 17;

    float bandX(int i, juce::Rectangle<float> b) const
    {
        return b.getX() + (i + 0.5f) * b.getWidth() / (float) kNumBands;
    }

    float freqToX(float hz, juce::Rectangle<float> b) const
    {
        const float u = (float) kRefBand + 3.0f * std::log2(hz / 1000.0f);
        return b.getX() + (u + 0.5f) * b.getWidth() / (float) kNumBands;
    }

    int nearestBand(float x) const
    {
        auto b = getLocalBounds().toFloat();
        if (b.getWidth() <= 0.0f)
            return -1;
        const float u = (x - b.getX()) / b.getWidth() * (float) kNumBands - 0.5f;
        return juce::jlimit(0, kNumBands - 1, juce::roundToInt(u));
    }

    double sampleRate() const
    {
        const double rate = getSampleRate ? getSampleRate() : 0.0;
        return rate > 0.0 ? rate : DSPConstants::EQ_FIT_SAMPLE_RATE;
    }

    void rebuildCurve(juce::Rectangle<float> b)
    {
        const double sr = sampleRate();
        curve.clear();
        float heldDb = 0.0f;   // held past Nyquist, where the model has no response
        const int steps = juce::jmax(kNumBands * 4, juce::roundToInt(b.getWidth() / 2.0f));
        for (int s = 0; s <= steps; ++s)
        {
            const float x = b.getX() + b.getWidth() * (float) s / (float) steps;
            const float u = (x - b.getX()) / b.getWidth() * (float) kNumBands - 0.5f;
            const double hz = 1000.0 * std::pow(2.0, (u - kRefBand) / 3.0);
            if (hz < sr * 0.5)
                heldDb = (float) GraphicEqCurve::totalDb(gains, targets, hz, sr);
            const float db = heldDb;
            const float y = juce::jlimit(b.getY(), b.getBottom(), dbToY(db, b));
            if (s == 0) curve.startNewSubPath(x, y);
            else        curve.lineTo(x, y);
        }
        curveDirty = false;
    }

    // The gains the processor plays for the current dots, so the line shows what
    // is heard.
    void refit()
    {
        fittedRate = sampleRate();
        gains = GraphicEqCurve::fit(targets, fittedRate);
        curveDirty = true;
        repaint();
    }

    // Write one dot, inside a gesture for its band.
    void setDot(int i, float db)
    {
        // The params step in 0.01 dB; snapping here keeps the dot equal to the
        // param, so mirroring it back is not seen as an outside change.
        // The end dots are the high- and low-pass: 0 dB is off, so they never go above it.
        const float maxDb = GraphicEqCurve::isEdgeBand(i) ? 0.0f : DSPConstants::EQ_DRAW_MAX_DB;
        db = std::round(juce::jlimit(DSPConstants::EQ_DRAW_MIN_DB, maxDb, db) * 100.0f) / 100.0f;
        if (db == targets[(size_t) i])
            return;
        if (! inGesture[(size_t) i])
        {
            inGesture[(size_t) i] = true;
            if (onGestureBegin)
                onGestureBegin(i);
        }
        targets[(size_t) i] = db;
        if (onBandChanged)
            onBandChanged(i, db);
    }

    void endGestures()
    {
        for (int i = 0; i < kNumBands; ++i)
            if (inGesture[(size_t) i])
            {
                inGesture[(size_t) i] = false;
                if (onGestureEnd)
                    onGestureEnd(i);
            }
    }

    void paintAt(juce::Point<float> p)
    {
        auto b = getLocalBounds().toFloat();
        if (b.isEmpty())
            return;

        const float db = yToDb(p.y, b);
        const int nearest = nearestBand(p.x);

        // Fill any bands skipped since the last event (fast sweeps stay smooth),
        // lerping the level across the gap for a natural stroke.
        if (lastBand >= 0 && lastBand != nearest)
        {
            const int step = nearest > lastBand ? 1 : -1;
            for (int i = lastBand + step; i != nearest; i += step)
            {
                const float f = (float) (i - lastBand) / (float) (nearest - lastBand);
                setDot(i, lastDb + (db - lastDb) * f);
            }
        }

        setDot(nearest, db);
        lastBand = nearest;
        lastDb   = db;
        hoverBand = nearest;
        refit();
    }

    // Each band that is not already flat, as its own one-step gesture.
    void flatten()
    {
        for (int i = 0; i < kNumBands; ++i)
            setDot(i, 0.0f);
        endGestures();
        refit();
    }

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(GraphicEqOverlay)
};

// Custom LookAndFeel for neon red ComboBox styling
class ComboBoxLookAndFeel : public juce::LookAndFeel_V4
{
public:
    ComboBoxLookAndFeel()
    {
        // Neon red color scheme
        setColour(juce::ComboBox::backgroundColourId, juce::Colours::black);
        setColour(juce::ComboBox::textColourId, juce::Colour(0xFF, 0x00, 0x44));  // Neon red
        setColour(juce::ComboBox::outlineColourId, juce::Colour(0xFF, 0x00, 0x44));  // Neon red border
        setColour(juce::ComboBox::buttonColourId, juce::Colours::black);
        setColour(juce::ComboBox::arrowColourId, juce::Colours::transparentBlack);  // Hide arrow

        // Popup menu colors
        setColour(juce::PopupMenu::backgroundColourId, juce::Colours::black);
        setColour(juce::PopupMenu::textColourId, juce::Colour(0xFF, 0x00, 0x44));
        setColour(juce::PopupMenu::highlightedBackgroundColourId, juce::Colour(0xFF, 0x00, 0x44).withAlpha(0.3f));
        setColour(juce::PopupMenu::highlightedTextColourId, juce::Colours::white);
    }

    void drawComboBox(juce::Graphics& g, int width, int height, bool,
                      int, int, int, int, juce::ComboBox& box) override
    {
        auto cornerSize = box.findColour(juce::ComboBox::outlineColourId)
                              .contrasting().withAlpha(0.0f) != juce::Colours::transparentBlack ? 3.0f : 0.0f;
        juce::Rectangle<int> boxBounds(0, 0, width, height);

        g.setColour(box.findColour(juce::ComboBox::backgroundColourId));
        g.fillRoundedRectangle(boxBounds.toFloat(), cornerSize);

        g.setColour(box.findColour(juce::ComboBox::outlineColourId));
        g.drawRoundedRectangle(boxBounds.toFloat().reduced(0.5f, 0.5f), cornerSize, 1.0f);

        // Get initials based on selected item
        juce::String displayText = getInitials(box);

        // Draw initials text
        g.setColour(box.findColour(juce::ComboBox::textColourId));
        g.setFont(juce::Font(11.0f * uiScale, juce::Font::bold));

        auto textBounds = boxBounds.reduced(3, 0);
        // Squeeze the wide entries ("Out Gain", "High Pass", "Compress") rather
        // than ellipsing them - drawText would clip them to "Dist...", "Compr...".
        g.drawFittedText(displayText, textBounds, juce::Justification::centred, 1, 0.6f);
    }

    // The editor scales its layout by width / 960, but a LookAndFeel cannot see
    // that factor, so PluginEditor::resized() pushes it in here. Without it the
    // text stayed at its 960px size while the boxes shrank with the window,
    // which is what truncated the wider entries at reduced window scale.
    void setUiScale(float newScale) { uiScale = juce::jmax(0.1f, newScale); }

    juce::String getInitials(juce::ComboBox& box)
    {
        int selectedId = box.getSelectedId();
        juce::String selectedText = box.getText();

        // Check if this is the clip type combo box (has items like "Brutal Fuzz")
        if (selectedText.contains("Fuzz") || selectedText.contains("Overdrive") ||
            selectedText.contains("Crusher") || selectedText.contains("Saturation") ||
            selectedText.contains("Transformer") || selectedText.contains("Clipper") ||
            selectedText.contains("Decimator"))
        {
            // Clip type initials
            if (selectedId == 1) return "BF";  // Brutal Fuzz
            if (selectedId == 2) return "TO";  // Tube Overdrive
            if (selectedId == 3) return "BC";  // Bit Crusher
            if (selectedId == 4) return "TS";  // Tape Saturation
            if (selectedId == 5) return "TF";  // Transformer
            if (selectedId == 6) return "DC";  // Diode Clipper
            if (selectedId == 7) return "DM";  // Decimator
        }
        // Check if this is LFO waveform combo box
        else if (selectedText.contains("Sine") || selectedText.contains("Triangle") ||
                 selectedText.contains("Square") || selectedText.contains("Saw") ||
                 selectedText.contains("Random"))
        {
            // LFO waveform initials
            if (selectedId == 1) return "SI";  // Sine
            if (selectedId == 2) return "TR";  // Triangle
            if (selectedId == 3) return "SQ";  // Square
            if (selectedId == 4) return "SW";  // Saw
            if (selectedId == 5) return "RN";  // Random
        }
        // For preset selector and other combo boxes, return full text
        else
        {
            return selectedText;
        }

        // Default fallback
        return selectedText;
    }

    juce::Label* createComboBoxTextBox(juce::ComboBox&) override
    {
        auto* label = new juce::Label();
        label->setJustificationType(juce::Justification::centred);
        label->setInterceptsMouseClicks(false, false);
        label->setColour(juce::Label::textColourId, juce::Colours::transparentBlack);
        label->setColour(juce::Label::backgroundColourId, juce::Colours::transparentBlack);
        label->setColour(juce::Label::outlineColourId, juce::Colours::transparentBlack);
        label->setBounds(0, 0, 0, 0);  // Make it invisible
        return label;
    }

    void positionComboBoxText(juce::ComboBox&, juce::Label& label) override
    {
        label.setBounds(0, 0, 0, 0);  // Keep label hidden
    }

private:
    float uiScale = 1.0f;
};

//==============================================================================
// The clip-type column (clip type, EXTREME, BOOST, PROFILE) as four matching
// pills: one shape, outline and type, so the stack reads as a group. Each
// outline takes its control's accent (textColourOffId on the buttons), so
// PROFILE's amber error state reaches its border too. A pill flagged with
// hasEndZones keeps its label clear of the end zones the profile arrows sit in.
class ClipColumnLookAndFeel : public ComboBoxLookAndFeel
{
public:
    static inline const juce::Identifier hasEndZones { "hasEndZones" };
    static int endZoneWidth(int pillHeight) { return juce::roundToInt(pillHeight * 0.68f); }
    static juce::Font pillFont(int pillHeight) { return juce::Font(pillHeight * 0.56f, juce::Font::bold); }

    void drawComboBox(juce::Graphics& g, int width, int height, bool,
                      int, int, int, int, juce::ComboBox& box) override
    {
        drawPill(g, { 0.0f, 0.0f, (float) width, (float) height }, juce::Colour(0xFF1A1A1A),
                 box.findColour(juce::ComboBox::outlineColourId));
        g.setColour(box.findColour(juce::ComboBox::textColourId));
        g.setFont(pillFont(height));
        g.drawFittedText(getInitials(box), textArea(box, width, height), juce::Justification::centred, 1, 0.7f);
    }

    void drawButtonBackground(juce::Graphics& g, juce::Button& button, const juce::Colour& background,
                              bool highlighted, bool down) override
    {
        // JUCE passes buttonOnColourId here while the button is toggled on.
        auto fill = background;
        if (down || highlighted)
            fill = fill.brighter(down ? 0.3f : 0.15f);
        drawPill(g, button.getLocalBounds().toFloat(), fill,
                 button.findColour(juce::TextButton::textColourOffId));
    }

    juce::Font getTextButtonFont(juce::TextButton&, int buttonHeight) override { return pillFont(buttonHeight); }

    void drawButtonText(juce::Graphics& g, juce::TextButton& button, bool, bool) override
    {
        g.setFont(pillFont(button.getHeight()));
        g.setColour(button.findColour(button.getToggleState() ? juce::TextButton::textColourOnId
                                                              : juce::TextButton::textColourOffId)
                        .withMultipliedAlpha(button.isEnabled() ? 1.0f : 0.5f));
        g.drawFittedText(button.getButtonText(), textArea(button, button.getWidth(), button.getHeight()),
                         juce::Justification::centred, 1, 0.7f);
    }

private:
    static void drawPill(juce::Graphics& g, juce::Rectangle<float> bounds, juce::Colour fill, juce::Colour outline)
    {
        const auto r = bounds.reduced(0.5f);
        g.setColour(fill);
        g.fillRoundedRectangle(r, r.getHeight() * 0.5f);
        g.setColour(outline);
        g.drawRoundedRectangle(r, r.getHeight() * 0.5f, 1.0f);
    }

    static juce::Rectangle<int> textArea(juce::Component& pill, int width, int height)
    {
        const bool zones = pill.getProperties().getWithDefault(hasEndZones, false);
        return juce::Rectangle<int>(width, height).reduced(zones ? endZoneWidth(height) : height / 2, 0);
    }
};

//==============================================================================
// The browse arrows, laid over the ends of the PROFILE pill: a small filled
// triangle in each end zone, inked like the pill's text so it stays legible
// when the pill lights up. Hovering tints the end, clipped to the pill's
// rounded cap, which is what shows the ends are buttons of their own.
class ProfileArrowButton : public juce::Button
{
public:
    ProfileArrowButton(bool isForward, juce::Button& pillToDrawOn)
        : juce::Button(isForward ? "Next profile" : "Previous profile"), forward(isForward), pill(pillToDrawOn) {}

    void paintButton(juce::Graphics& g, bool highlighted, bool down) override
    {
        const auto b = getLocalBounds().toFloat();
        const auto ink = pill.findColour(pill.getToggleState() ? juce::TextButton::textColourOnId
                                                               : juce::TextButton::textColourOffId);
        if (isEnabled() && (highlighted || down))
        {
            // The whole pill in this end's coordinates; the component bounds clip it to the cap.
            const auto pillArea = (forward ? b.withLeft(b.getRight() - (float) pill.getWidth())
                                           : b.withWidth((float) pill.getWidth())).reduced(1.0f);
            g.setColour(ink.withAlpha(down ? 0.3f : 0.15f));
            g.fillRoundedRectangle(pillArea, pillArea.getHeight() * 0.5f);
        }

        const float h = b.getHeight() * 0.4f;
        const float w = h * 0.8f;
        // Nudged towards the outer end, so the triangle sits in the cap's curve,
        // clear of the label.
        const float nudge = b.getHeight() * 0.08f;
        const float cx = b.getCentreX() + (forward ? nudge : -nudge);
        const float cy = b.getCentreY();
        const float back = forward ? cx - w * 0.5f : cx + w * 0.5f;
        const float tip  = forward ? cx + w * 0.5f : cx - w * 0.5f;

        juce::Path triangle;
        triangle.addTriangle(back, cy - h * 0.5f, tip, cy, back, cy + h * 0.5f);
        g.setColour(ink.withAlpha(! isEnabled() ? 0.3f : (highlighted || down ? 1.0f : 0.8f)));
        g.fillPath(triangle);
    }

private:
    bool forward;
    juce::Button& pill;
};

// Back / forward through Randomize history: a neon triangle in an outlined cap,
// matching the Randomize button. Dimmed while there is nowhere to go.
class RollArrowButton : public juce::Button
{
public:
    explicit RollArrowButton(bool isForward)
        : juce::Button(isForward ? "Next roll" : "Previous roll"), forward(isForward)
    {
        setTooltip(isForward ? "Forward to the next roll" : "Back to the previous roll");
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
    }

    void paintButton(juce::Graphics& g, bool highlighted, bool down) override
    {
        const juce::Colour neon(0xFFFF0044);
        const auto b = getLocalBounds().toFloat().reduced(0.5f);
        const float alpha = ! isEnabled() ? 0.3f : (highlighted || down ? 1.0f : 0.8f);
        g.setColour(down ? neon.withAlpha(0.35f) : juce::Colours::black);
        g.fillRoundedRectangle(b, 3.0f);
        g.setColour(neon.withAlpha(alpha));
        g.drawRoundedRectangle(b, 3.0f, 1.0f);

        const float h = b.getHeight() * 0.45f;
        const float w = h * 0.8f;
        const float cx = b.getCentreX(), cy = b.getCentreY();
        const float back = forward ? cx - w * 0.5f : cx + w * 0.5f;
        const float tip  = forward ? cx + w * 0.5f : cx - w * 0.5f;
        juce::Path triangle;
        triangle.addTriangle(back, cy - h * 0.5f, tip, cy, back, cy + h * 0.5f);
        g.fillPath(triangle);
    }

private:
    bool forward;
};

//==============================================================================
// The CLIP / NAM switch in the empty label slot under the clip column: which
// engine plays, the clip type or the loaded profile. Two halves in one track,
// the playing one filled. With no profile loaded NAM is greyed and a click opens
// the profile menu instead (the editor decides; this only draws).
class ProfileEngineSwitch : public juce::Button
{
public:
    ProfileEngineSwitch() : juce::Button("Engine") { setTooltip("CLIP / NAM: play the clip type or the loaded profile"); }

    // nam: the profile plays. available: a profile is loaded (or loading).
    void setState(bool nam, bool available, juce::Colour accent)
    {
        if (nam == namPlays && available == profileAvailable && accent == accentColour)
            return;
        namPlays = nam;
        profileAvailable = available;
        accentColour = accent;
        repaint();
    }

    void paintButton(juce::Graphics& g, bool highlighted, bool down) override
    {
        const auto b = getLocalBounds().toFloat();
        const float h = juce::jmin(b.getHeight(), juce::jmax(9.0f, b.getWidth() * 0.26f));
        const auto track = b.withSizeKeepingCentre(b.getWidth(), h).reduced(0.5f);
        const float radius = track.getHeight() * 0.5f;

        g.setColour(juce::Colour(0xFF1A1A1A));
        g.fillRoundedRectangle(track, radius);

        const auto left = track.withWidth(track.getWidth() * 0.5f);
        const auto right = track.withLeft(left.getRight());
        const auto thumb = (namPlays ? right : left).reduced(1.0f);
        g.setColour(accentColour.withMultipliedBrightness(down ? 1.2f : (highlighted ? 1.1f : 1.0f)));
        g.fillRoundedRectangle(thumb, thumb.getHeight() * 0.5f);

        g.setColour(accentColour.withAlpha(highlighted || down ? 1.0f : 0.8f));
        g.drawRoundedRectangle(track, radius, 1.0f);

        g.setFont(juce::Font(track.getHeight() * 0.62f, juce::Font::bold));
        const auto ink = [&](bool playing, bool usable)
        {
            if (playing)
                return juce::Colours::white;
            return accentColour.withAlpha(usable ? 0.75f : 0.3f);
        };
        g.setColour(ink(! namPlays, true));
        g.drawFittedText("CLIP", left.toNearestInt(), juce::Justification::centred, 1, 0.7f);
        g.setColour(ink(namPlays, profileAvailable));
        g.drawFittedText("NAM", right.toNearestInt(), juce::Justification::centred, 1, 0.7f);
    }

private:
    bool namPlays = false;
    bool profileAvailable = false;
    juce::Colour accentColour { 0xFFFF0044 };
};

//==============================================================================
// The card that names the profile while you step through the library: over the
// scope when it is showing, otherwise a bubble above the PROFILE pill. Purely a
// display; it never takes the mouse, so the XY pad and the EQ keep working
// under it. Timing lives in ProfileCardAnimation; the editor's 60 Hz tick calls
// tick(), and the card repaints only while something moves or changes.
class ProfileCard : public juce::Component
{
public:
    struct Content
    {
        juce::String name;     // the profile, or what to do when there is none
        juce::String detail;   // its folder and place in the library: "FENDER  |  3 / 24"
        juce::String status;   // "LOADING..." or the load error
        bool attention = false;
    };

    ProfileCard()
    {
        setInterceptsMouseClicks(false, false);
        setVisible(false);
    }

    // Where the card sits, in the parent's coordinates, and how far it slides in.
    // A bubble points down at pointerX (parent coordinates); over the scope it
    // has no pointer.
    void setGeometry(juce::Rectangle<int> cardInParent, int travelPx, bool isBubble, int pointerX, float uiScale)
    {
        travel = travelPx;
        bubble = isBubble;
        scale = uiScale;
        const int pad = juce::roundToInt(16.0f * scale);
        setBounds(cardInParent.expanded(travel + pad, pad));
        card = cardInParent.translated(-getX(), -getY()).toFloat();
        pointer = static_cast<float>(pointerX - getX());
        repaint();
    }

    void show(const Content& content, int direction, double now)
    {
        if (animation.isActive(now))
            previous = current;
        current = content;
        animation.trigger(direction, now);
        lastNow = now;
        toFront(false);
        setVisible(true);
        repaint();
    }

    // The status line of the profile it names, as its load progresses.
    void setStatus(const juce::String& status, bool attention, double now)
    {
        if (status == current.status && attention == current.attention)
            return;
        current.status = status;
        current.attention = attention;
        lastNow = now;
        repaint();
    }

    void keepAlive(double now) { animation.keepAlive(now); }

    void tick(double now)
    {
        if (! animation.isActive(now))
        {
            if (isVisible())
                setVisible(false);
            return;
        }
        const bool moving = animation.isMoving(now) || animation.isMoving(lastNow);
        lastNow = now;
        if (moving)
            repaint();
    }

    const Content& getContent() const noexcept { return current; }

    void paint(juce::Graphics& g) override
    {
        const float alpha = animation.getCardAlpha(lastNow);
        if (alpha <= 0.0f || card.isEmpty())
            return;

        const auto accent = juce::Colour(0xFFFF0044);
        const auto box = card.translated(animation.getCardOffset(lastNow) * static_cast<float>(travel), 0.0f);
        const float corner = 6.0f * scale;

        // One outline: the rounded box, plus for the bubble a tab pointing down at
        // the pill, traced into the bottom edge so no border line crosses its base.
        juce::Path shape;
        if (bubble)
        {
            const float tw = 7.0f * scale;
            const float px = juce::jlimit(box.getX() + corner + tw, box.getRight() - corner - tw,
                                          pointer + (box.getX() - card.getX()));
            const float l = box.getX(), t = box.getY(), r = box.getRight(), b = box.getBottom();
            shape.startNewSubPath(l + corner, t);
            shape.lineTo(r - corner, t);
            shape.quadraticTo(r, t, r, t + corner);
            shape.lineTo(r, b - corner);
            shape.quadraticTo(r, b, r - corner, b);
            shape.lineTo(px + tw, b);
            shape.lineTo(px, b + tw);
            shape.lineTo(px - tw, b);
            shape.lineTo(l + corner, b);
            shape.quadraticTo(l, b, l, b - corner);
            shape.lineTo(l, t + corner);
            shape.quadraticTo(l, t, l + corner, t);
            shape.closeSubPath();
        }
        else
        {
            shape.addRoundedRectangle(box, corner);
        }

        juce::DropShadow(accent.withAlpha(0.35f * alpha), juce::roundToInt(14.0f * scale), {})
            .drawForPath(g, shape);
        // Over the scope the grid may show faintly through; the bubble sits on
        // controls, which would only clutter the text, so it is opaque.
        g.setColour(juce::Colour(0xFF101010).withAlpha((bubble ? 1.0f : 0.94f) * alpha));
        g.fillPath(shape);
        g.setColour(accent.withAlpha(alpha));
        g.strokePath(shape, juce::PathStrokeType(1.5f * scale, juce::PathStrokeType::mitered));

        // The names, clipped to the card so a sliding one leaves at its edge.
        const auto inner = box.reduced(10.0f * scale, 4.0f * scale);
        juce::Graphics::ScopedSaveState clip(g);
        g.reduceClipRegion(inner.toNearestInt());

        const float progress = animation.getNameProgress(lastNow);
        const float shift = inner.getWidth() * 0.35f * static_cast<float>(animation.getNameDirection());
        if (animation.isNameSliding(lastNow))
            drawContent(g, previous, inner.translated(-shift * progress, 0.0f), alpha * (1.0f - progress));
        const float incomingAlpha = animation.isNameSliding(lastNow) ? progress : 1.0f;
        drawContent(g, current, inner.translated(shift * (1.0f - progress), 0.0f), alpha * incomingAlpha);
    }

private:
    void drawContent(juce::Graphics& g, const Content& content, juce::Rectangle<float> area, float alpha) const
    {
        if (alpha <= 0.0f)
            return;
        const float nameH = area.getHeight() * (bubble ? 0.52f : 0.56f);
        auto nameArea = area.removeFromTop(nameH);

        g.setColour(juce::Colours::white.withAlpha(alpha));
        g.setFont(Fonts::getOrbitron(nameH * 0.62f, true));
        g.drawFittedText(content.name.toUpperCase(), nameArea.toNearestInt(), juce::Justification::centredBottom, 1, 0.6f);

        juce::String line = content.detail;
        if (content.status.isNotEmpty())
            line = line.isEmpty() ? content.status : line + "  |  " + content.status;
        const auto colour = content.attention ? juce::Colour(0xFFFFAA00) : juce::Colour(0xFFFF2244);
        g.setColour(colour.withAlpha(alpha));
        g.setFont(Fonts::getOrbitron(area.getHeight() * 0.58f, false));
        g.drawFittedText(line.toUpperCase(), area.toNearestInt(), juce::Justification::centredTop, 1, 0.6f);
    }

    ProfileCardAnimation animation;
    Content current, previous;
    juce::Rectangle<float> card;
    float pointer = 0.0f;
    float scale = 1.0f;
    int travel = 0;
    bool bubble = false;
    double lastNow = 0.0;
};

class PluginEditor : public juce::AudioProcessorEditor, public juce::Timer,
                     public juce::FileDragAndDropTarget
{
public:
    explicit PluginEditor(PluginProcessor&);
    ~PluginEditor() override;

   #if defined (DISTORTION_UI_SNAPSHOT) && DISTORTION_UI_SNAPSHOT
    // Snapshot-harness hook (absent from plugin builds). Points the settings /
    // preset root somewhere the harness owns, so a headless render is driven by
    // state it wrote rather than by whatever this machine happens to have saved.
    // Without it the editor reads the real settings.xml and the fold state can
    // silently contradict the size the harness asked for — an expanded layout
    // squeezed into a collapsed window, which reads as a layout regression that
    // is not actually there. Pass an invalid File to restore the default root.
    static void setDataRootOverride(const juce::File& dir);

    // Shows the profile card as an arrow click would: for the loaded profile when
    // there is one, else for the first library step (the empty-library hint when
    // the library is empty).
    void showProfileCardForSnapshot(int direction);
    // Opens the Settings panel as the gear button does.
    void showSettingsForSnapshot() { showSettingsOverlay(); }
    // XY Morph overlay on, pad held at (x, y) in 0..1.
    void showXyTouchForSnapshot(float x, float y)
    {
        applyScopeOverlayMode(1);
        xyMorphPad.holdForSnapshot(x, y);
    }
    // The hint a .nam drag over the window shows.
    void showProfileDropHintForSnapshot() { profileDragOver = true; repaint(); }
   #endif

    // .nam files, or folders of them, dropped anywhere on the window are imported
    // and the first is loaded, as "Load profile..." does.
    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void fileDragEnter(const juce::StringArray&, int, int) override;
    void fileDragExit(const juce::StringArray&) override;
    void filesDropped(const juce::StringArray& files, int, int) override;

    // Product data root and the settings file inside it. Static and free of
    // side effects (neither creates a directory), so tests can pin the
    // editor<->processor consent contract against diag::settingsFile() without
    // constructing an editor or touching the real app-data folder.
    static juce::File getDataRoot();
    static juce::File getSettingsFile();

    //==============================================================================
    void paint(juce::Graphics&) override;
    void paintOverChildren(juce::Graphics&) override;
    void timerCallback() override;
    void resized() override;
    void mouseUp(const juce::MouseEvent& e) override;

private:

    PluginProcessor& audioProcessor;
    Oscilloscope oscilloscope;
    XYMorphPad xyMorphPad;  // XY Morph pad overlay on oscilloscope
    GraphicEqOverlay graphicEqOverlay;  // Free-draw EQ overlay on oscilloscope (shares the slot)
    GainReductionMeter gainReductionMeter;
    PhaseCorrelationMeter phaseCorrelationMeter;
    CheckboxLookAndFeel checkboxLookAndFeel;
    ComboBoxLookAndFeel comboBoxLookAndFeel;  // Neon red styling for dropdowns
    ClipColumnLookAndFeel clipColumnLookAndFeel;  // The clip-type column's matching pills
    LogoTitle logoTitle;  // Logo image title
    juce::Label versionLabel;  // Build version display at bottom left

    // UI Components
    CustomKnob inputGainSlider, distortionAmountSlider, outputGainSlider, shapeSlider, distMixSlider, toneSlider;
    juce::Label inputGainLabel, distortionAmountLabel, outputGainLabel, shapeLabel, distMixLabel, toneLabel;
    // The v2.3 input filter: its knob, with the mode picker in the label slot. Takes
    // Shape's slot while Settings > Legacy Filter is on (updateInputStageControls).
    CustomKnob legacyFilterSlider;
    juce::Label legacyFilterLabel;     // setupSlider needs one; never shown, the picker has the slot
    CyclingComboBox legacyFilterModeBox;
    std::atomic<float>* legacyFilterSwitch = nullptr;  // looked up once; read by updateInputStageControls
    bool showingLegacyFilter = false;  // what the slot shows now; Shape until the switch says otherwise

    CustomKnob lfoRateSlider, lfoDepthSlider;
    juce::Label lfoRateLabel, lfoDepthLabel;
    CyclingComboBox lfoWaveformComboBox;
    juce::Label lfoWaveformLabel;
    CyclingComboBox lfoDestinationComboBox;
    juce::Label lfoDestinationLabel;
    LockIcon lfoDestinationLock;
    juce::TextButton lfoBpmSyncButton;
    juce::ComboBox lfoBpmDivisionComboBox;
    juce::Label lfoBpmDivisionLabel;
    juce::TextButton lfoInvertButton;

    CustomKnob waveshaperSlider;
    juce::Label waveshaperLabel;

    CustomKnob compPeakReductionSlider, compMakeupGainSlider;
    juce::Label compPeakReductionLabel, compMakeupGainLabel;
    CyclingComboBox compRatioComboBox;
    juce::Label compRatioLabel;
    juce::ToggleButton compEnableToggle;

    // Collapsible compression section
    bool isCompressionExpanded = true;  // Default: expanded
    CollapsibleTabHeader compressionTabHeader{"COMPRESSION"};

    // Collapsible LFO section
    bool isLFOExpanded = true;  // Default: expanded
    CollapsibleTabHeader lfoTabHeader{"LFO"};
    juce::ToggleButton lfoEnableToggle;

    CustomKnob subGuardSlider;
    juce::Label subGuardLabel;

    CyclingComboBox clipTypeComboBox;
    juce::Label clipTypeLabel;

    juce::TextButton extremeButton;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> extremeAttachment;

    juce::TextButton cleanBoostButton;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> cleanBoostAttachment;

    // NAM profile (prototype). The last pill in the clip-type column; opens a menu
    // to load, browse or clear a .nam profile, which replaces the clip type.
    // Always reads PROFILE: lit while a loaded one plays, amber when it needs attention.
    // The arrows over its two ends step through the profile library, and the card
    // names what each step loads.
    juce::TextButton profileButton;
    ProfileArrowButton profilePrevButton { false, profileButton };
    ProfileArrowButton profileNextButton { true, profileButton };
    ProfileEngineSwitch profileEngineSwitch;   // CLIP / NAM, under the column
    ProfileCard profileCard;
    juce::File profileCardFile;       // the profile the card names; its status line follows that load
    juce::File profileImportFolder;   // where "Load profile..." opens: the folder last imported from
    juce::File pendingLastProfile;    // chosen here; becomes lastProfile in settings once it loads
    std::unique_ptr<juce::FileChooser> profileChooser;
    juce::Component::SafePointer<juce::DialogWindow> profileSearchDialog;   // "Find profiles", if open
    juce::String shownProfileState;   // what the button last showed; the 60 Hz tick only repaints on change

    // Custom button class for randomize with right-click menu
    class RandomizeButton : public juce::TextButton
    {
    public:
        std::function<void()> onRightClick;

        void mouseUp(const juce::MouseEvent& e) override
        {
            if (e.mods.isPopupMenu() && onRightClick)
                onRightClick();
            else
                juce::TextButton::mouseUp(e);
        }
    };

    RandomizeButton randomizeButton;
    // Under Randomize: back / forward through the history, and Mutate (a small step
    // from the current sound). See rollRandom / stepRandomizeHistory.
    RollArrowButton rollBackButton { false };
    RollArrowButton rollForwardButton { true };
    juce::TextButton mutateButton;

    // Global mix slider (plugin wet/dry)
    juce::Slider globalMixSlider;
    juce::Label globalMixLabel;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> globalMixAttachment;

    // Preset selector (Save/Delete live inside the dropdown)
    juce::ComboBox presetSelector;

    // Lock icons for each parameter
    LockIcon inputGainLock, outputGainLock, distortionAmountLock, shapeLock, legacyFilterLock;
    LockIcon distMixLock, lfoRateLock, lfoDepthLock, lfoEnableLock;
    LockIcon compPeakReductionLock, compMakeupGainLock;
    LockIcon subGuardLock, clipTypeLock, compRatioLock, compEnableLock;

    // Lock toggles for randomization
    std::map<juce::String, bool> parameterLocks;

    // Parameter attachments
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> inputGainAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> distortionAmountAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> outputGainAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> shapeAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> legacyFilterAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> legacyFilterModeAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> distMixAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> toneAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> subGuardAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> clipTypeAttachment;
    // UI texture: authored 1:1 against the 960x564 expanded layout (metal at the
    // title strip, red glass across the scope, metal + knob cutouts below), so it
    // is drawn to the full bounds rather than tiled or letterboxed. The source is
    // stored at exactly 960x564 — the largest the window ever gets at 100% scale —
    // so every scale setting downsamples and none upscale.
    juce::Image backgroundImage;
    juce::Image extremeTextureImage;         // intensified cracks, faded in on EXTREME
    juce::Image scaledTexture;      // backgroundImage resampled to scaledTextureSize
    juce::Image scaledExtremeTexture;        // extremeTextureImage at the same size
    juce::Rectangle<int> scaledTextureSize;  // bounds scaledTexture was built for

    // EXTREME crack crossfade. The layer spans the whole canvas — cracks cross the
    // title strip and knob band as well as the scope — so the editor drives the
    // fade and pushes the eased value down to the scope, keeping them in step.
    static constexpr float kExtremeFadeSeconds = 0.28f;
    std::atomic<float>* extremeParam = nullptr;
    float extremePhase = 0.0f;   // linear ramp
    float extremeMix   = 0.0f;   // eased value used as the layer's opacity
    float extremeSurface = 1.0f; // whole-surface opacity, eased down while EXTREME is in
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> lfoRateAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> lfoDepthAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> lfoWaveformAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> lfoDestinationAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> lfoEnableAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> lfoBpmSyncAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> lfoBpmDivisionAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> lfoInvertAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> waveshaperAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> compPeakReductionAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> compMakeupGainAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> compRatioAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> compEnableAttachment;

    // Helper methods
    void setupSlider(CustomKnob& slider,
        juce::Label& label,
        const juce::String& text,
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>& attachment,
        const juce::String& paramID);

    void randomizeAllParameters() { rollRandom(false); }
    // Randomize (mutate = false) or Mutate (a step toward a fresh roll), recorded in
    // the processor's RandomizeHistory.
    void rollRandom(bool mutate);
    void stepRandomizeHistory(int delta);
    RandomizeHistory::Snapshot captureRandomizeSnapshot() const;
    void applyRandomizeSnapshot(const RandomizeHistory::Snapshot& snapshot, int direction);
    void setParameterPlain(const juce::String& id, float plainValue);
    void updateRandomizeHistoryButtons();
    // Shows Shape or the legacy filter in the slot beside Input Gain, as the
    // legacyFilter switch says, and names the LFO's matching target.
    void updateInputStageControls();
    bool isParameterLocked(const juce::String& paramID) const;
    void toggleParameterLock(const juce::String& paramID);
    void updateLockIcons();
    void setupKnobRightClick(juce::Component& component, const juce::String& paramID);
    void updateCompressionVisibility();
    void updateLFOVisibility();
    void updateModulationHighlight();
    void morphDistortionParameters(float x, float y);  // XY Morph Pad callback

    // Preset management methods
    void savePreset(const juce::String& presetName);
    void loadPreset(const juce::String& presetName);
    void loadFactoryPreset(const juce::String& presetName);
    void deletePreset(const juce::String& presetName);
    void refreshPresetList();
    static juce::File getPresetDirectory();

    // Settings overlay
    std::unique_ptr<SettingsOverlay> settingsOverlay;
    // Shows every component's tooltip while Settings > Tooltips is on (default on);
    // JUCE shows none without one. Null while off.
    std::unique_ptr<juce::TooltipWindow> tooltipWindow;
    // First-run consent notice (in-canvas; replaces the old native AlertWindow)
    std::unique_ptr<FirstRunNotice> firstRunNotice;
    GearButton settingsButton;
    ScopeButton scopeButton;  // Toolbar duplicate of the Settings oscilloscope toggle
    XyButton xyButton;        // Toolbar quick-toggle for the XY Morph overlay
    EqButton eqButton;        // Toolbar quick-toggle for the Graphic EQ overlay
    MonoButton monoButton;    // Appears only while a mono source is detected, or Mono Input is on
    float monoPulsePhase = 0.0f;
    SettingsState settingsState;

    void showSettingsOverlay();
    void hideSettingsOverlay();
    void showFirstRunNotice();
    void hideFirstRunNotice();
    void applyOscilloscopeEnabled(bool enabled);
    void applyScopeOverlayMode(int mode);       // 0=Off, 1=XY Morph, 2=Graphic EQ
    void updateScopeOverlays(float alpha);      // sync both overlays to mode + fold alpha
    void applyWindowScale(int scalePercent);
    void applyTooltips(bool enabled);
    void rebuildScaledTextureIfNeeded();
    void advanceExtremeFade();
    void updateMonoIndicator();
    void showProfileMenu();
    void updateProfileIndicator();
    // Loads the profile `delta` steps away in the library and shows the card.
    void stepProfile(int delta);
    // Copies the usable files into the library, loads the first of them and
    // reports any it couldn't take.
    void importAndLoadProfiles(const juce::Array<juce::File>& files);
    // Linked profile folders (settings' profileFolders): browsed in place.
    void linkProfileFolders(const juce::Array<juce::File>& folders);
    void unlinkProfileFolder(const juce::File& folder);
    // "Find profiles on this computer": the search window, optionally opening on
    // its intro. Opened only from a click, never on its own (see showProfileMenu).
    void showProfileSearch(bool withIntro);
    // The PROFILE menu offers the search at its top until it has run or a folder is linked.
    bool shouldOfferProfileSearch() const;
    bool profileDragOver = false;   // a profile drag is over the window: paint the drop hint
    void loadLibraryProfile(const juce::File& file, int direction, ProfileLibrary::Position position = {});
    // direction: +1/-1 from the arrows, 0 from the menu. An invalid file shows the
    // empty-library hint.
    void showProfileCard(const juce::File& file, int direction, ProfileLibrary::Position position = {});
    void layoutProfileCard();
    void advanceProfileCard();
    // Records a profile chosen here as the one new instances start with, once it
    // has actually loaded.
    void rememberLastProfile();
    // Writes one attribute into settings.xml, keeping the rest of the file.
    static void writeSettingsAttribute(const juce::String& name, const juce::String& value);
    void loadSettings();
    void saveSettings();
   #if defined (DISTORTION_UI_SNAPSHOT) && DISTORTION_UI_SNAPSHOT
    static juce::File dataRootOverride;
   #endif
    void updateExpansionBackdrop();

    // Toolbar oscilloscope view toggle + smooth compact<->full window fold animation
    void toggleOscilloscopeMode();
    void toggleXyMorphOverlay();    // toolbar XY button: overlay mode XY <-> Off
    void toggleGraphicEqOverlay();  // toolbar EQ button: overlay mode EQ <-> Off
    void startFoldAnimation();
    void stepFoldAnimation();
    void finishFoldAnimation();
    bool allowFoldAnimation = false;  // suppress animation during construction
    bool foldAnimating = false;
    double foldStartMs = 0.0;
    static constexpr double foldDurationMs = 280.0;

    // Dedicated 60Hz timer for the fold animation so its cadence is independent
    // of the editor's 60Hz UI timer (smoother stepping during the collapse/expand).
    struct FoldAnimTimer : juce::Timer
    {
        PluginEditor& owner;
        explicit FoldAnimTimer (PluginEditor& o) : owner (o) {}
        void timerCallback() override { owner.stepFoldAnimation(); }
    };
    FoldAnimTimer foldAnimTimer { *this };

    // Opaque panel drawn over the parameter row when a tab is expanded in compact mode
    struct ExpansionBackdrop : juce::Component
    {
        void paint(juce::Graphics& g) override
        {
            g.setColour(juce::Colour(0xff141414));
            g.fillAll();
            g.setColour(juce::Colour(0xFFFF2244).withAlpha(0.25f));
            g.drawRect(getLocalBounds().toFloat().reduced(0.5f), 1.0f);
        }
    } expansionBackdrop;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginEditor)
};
