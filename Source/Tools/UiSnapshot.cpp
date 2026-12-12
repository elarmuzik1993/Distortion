/*
  ==============================================================================

    Offline UI Snapshot Harness

    A headless console tool that builds the real PluginEditor and paints it into
    an image, with no DAW and no standalone window. Host chrome (the standalone's
    menu bar and "audio input is muted" banner) otherwise shifts and clips the
    editor, which makes screenshots an unreliable way to check layout.

    Because the editor is driven purely by setSize() here, this renders exactly
    the geometry a host would give it at each window-scale setting.

    Examples:
      DistortionUiSnapshot --out shots
      DistortionUiSnapshot --scale 70 --out shots
      DistortionUiSnapshot --signal --out shots   # scope shows a waveform
      DistortionUiSnapshot --profile drive.nam    # a NAM profile loaded
      DistortionUiSnapshot --profile drive.nam --profile-card   # the browser's name card
      DistortionUiSnapshot --profile drive.nam --engine-clip    # profile held, switch on CLIP

  ==============================================================================
*/

#include <JuceHeader.h>
#include "../PluginProcessor.h"
#include "../PluginEditor.h"

#include <iostream>

namespace
{
// The editor's design size; every scale setting is this times a percentage.
constexpr float kBaseWidth  = 960.0f;
constexpr float kBaseHeight = 564.0f;

// The editor reads its fold state, window scale and overlay mode from
// settings.xml. Left pointing at the user's AppData that makes a render depend
// on whatever this machine last saved: ask for --collapsed on a machine whose
// saved state is expanded and the editor lays out expanded, then gets sized to
// the collapsed height — every panel overlaps the knob row and it looks like a
// layout regression that does not exist. So the harness writes the state it
// wants into a scratch root and renders from that; the real settings are never
// read or touched.
juce::File writeScratchSettings(const juce::File& root, bool collapsed, int scalePercent, int overlay)
{
    root.createDirectory();

    juce::XmlElement xml("Settings");
    xml.setAttribute("oscilloscope", collapsed ? 0 : 1);
    xml.setAttribute("windowScale", scalePercent);
    xml.setAttribute("oscilloscopeStereo", 1);
    xml.setAttribute("scopeOverlay", overlay);   // 0 = none, 2 = Graphic EQ (--eq)
    xml.setAttribute("tooltips", 0);
    xml.setAttribute("bugReports", 0);     // headless: never queue a report

    auto settings = root.getChildFile("settings.xml");
    xml.writeTo(settings);
    return settings;
}

// Runs a fixed tone through the processor so the oscilloscope has something to
// draw. Opt-in (--signal): with no signal the harness stays a pure layout gate
// whose renders do not depend on DSP behaviour, which is what makes it usable
// for spotting layout regressions.
//
// The tone is deliberately above the Sub Guard crossover (50-200 Hz). Below it
// the low band is routed around the distortion, so a bass tone would render as
// a clean sine and advertise a character the plugin did not apply.
void feedScope(PluginProcessor& proc)
{
    constexpr double sampleRate = 44100.0;
    constexpr int    blockSize  = 512;
    // The scope FIFO holds 2048 samples and is fed one per SCOPE_UPDATE_DECIMATION
    // (2) input samples, so 8 blocks fill it. 32 blocks is ~0.37 s: well past the
    // parameter smoothing ramps and the compressor's attack, so what lands in the
    // FIFO is steady state rather than the onset transient.
    constexpr int    numBlocks  = 32;
    constexpr double freqHz     = 220.0;
    constexpr float  amplitude  = 0.7f;
    // A small offset keeps the two stereo traces distinguishable in the render.
    constexpr double rightPhaseOffset = 0.25;

    // NOTE: the parameters are left at their defaults, which means distortionAmount
    // is 0 and compEnabled false, so processBlock takes the true-bypass branch and
    // the scope shows a clean sine. That is a deliberate choice for the docs image
    // - a driven render was tried and the undriven waveform reads better - but it
    // does mean this render shows the signal path, not the distortion character.
    juce::AudioBuffer<float> buffer(2, blockSize);
    juce::MidiBuffer midi;

    const double phaseStep = juce::MathConstants<double>::twoPi * freqHz / sampleRate;
    double phase = 0.0;

    for (int b = 0; b < numBlocks; ++b)
    {
        for (int i = 0; i < blockSize; ++i)
        {
            buffer.setSample(0, i, amplitude * (float) std::sin(phase));
            buffer.setSample(1, i, amplitude * (float) std::sin(phase + rightPhaseOffset));
            phase += phaseStep;
        }

        // processBlock writes its output over the input, which is fine: the next
        // block is regenerated from the running phase, not read back.
        proc.processBlock(buffer, midi);
    }
}

bool snapshot(PluginProcessor& proc, int width, int height, const juce::File& out,
              bool extreme = false, bool withSignal = false, bool profileCard = false,
              bool settings = false, bool xyTouch = false, bool dropHint = false)
{
    PluginEditor editor(proc);
    editor.setSize(width, height);

    if (extreme)
    {
        if (auto* p = proc.parameters.getParameter("extremeEnabled"))
            p->setValueNotifyingHost(1.0f);

        // The crack crossfade is driven by the scope's timer, so let the message
        // loop run past the fade duration before capturing the settled frame.
        juce::MessageManager::getInstance()->runDispatchLoopUntil(600);
    }

    if (withSignal)
    {
        feedScope(proc);

        // The scope pulls from the FIFO on its own 30 Hz timer, so the message
        // loop has to run for the samples to reach the component. fillScopeBuffer
        // early-returns on an empty FIFO without clearing, so the later ticks in
        // this window leave the trace intact.
        //
        // 600ms, not one tick: the centre line's signalPresence fade is smoothed
        // at 0.15 per tick, so a short window captures it mid-fade. Same reason
        // the EXTREME crossfade above waits - the harness captures settled state.
        juce::MessageManager::getInstance()->runDispatchLoopUntil(600);
    }

    // The profile button picks up the loaded profile on the editor's UI tick.
    if (proc.isProfileLoaded())
        juce::MessageManager::getInstance()->runDispatchLoopUntil(100);

    // Last, so the card is captured settled: in after its slide, well before it
    // starts to fade.
    if (profileCard)
    {
        editor.showProfileCardForSnapshot(1);
        juce::MessageManager::getInstance()->runDispatchLoopUntil(400);
    }

    // XY Morph pad held at a fixed point, captured with its trail settled.
    if (xyTouch)
    {
        editor.showXyTouchForSnapshot(0.65f, 0.7f);
        juce::MessageManager::getInstance()->runDispatchLoopUntil(400);
    }

    // The hint a .nam drag over the window shows.
    if (dropHint)
        editor.showProfileDropHintForSnapshot();

    // The Settings panel over the editor, as its gear button opens it.
    if (settings)
    {
        editor.showSettingsForSnapshot();
        juce::MessageManager::getInstance()->runDispatchLoopUntil(400);
    }

    // Lay out and paint synchronously into an offscreen image.
    juce::Image image(juce::Image::ARGB, width, height, true);
    {
        juce::Graphics g(image);
        editor.paintEntireComponent(g, true);
    }

    out.deleteFile();
    juce::PNGImageFormat png;
    std::unique_ptr<juce::FileOutputStream> stream(out.createOutputStream());
    if (stream == nullptr)
        return false;

    const bool ok = png.writeImageToStream(image, *stream);
    std::cout << "  " << out.getFileName() << "  " << width << "x" << height
              << (ok ? "  ok" : "  FAILED") << "\n";
    return ok;
}
} // namespace

//==============================================================================
int main(int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI juceInit;

    for (int i = 1; i < argc; ++i)
    {
        const juce::String t(argv[i]);
        if (t == "--help" || t == "-h")
        {
            std::cout <<
                "Offline UI snapshot harness for Sledge Distortion (Monolit Beatz)\n\n"
                "  --out <dir>      output directory (default ui-shots)\n"
                "  --scale <pct>    render one window scale: 70, 80, 90 or 100 (default all)\n"
                "  --collapsed      scope folded away\n"
                "  --extreme        EXTREME mode engaged\n"
                "  --signal         feed a signal so the scope shows a waveform\n"
                "  --shape <v>      set Shape (-100..100) before rendering\n"
                "  --legacy         Legacy Filter mode, Low Pass at 800 Hz (the knob slot shows the filter)\n"
                "  --profile <f>    load a NAM profile (copied into a scratch library, under its folder's name)\n"
                "  --profile-card   show the profile browser's name card\n"
                "  --engine-clip    with --profile: the CLIP / NAM switch on CLIP (profile parked)\n"
                "  --settings       open the Settings panel\n"
                "  --xy-touch       XY Morph pad held (puck, crosshair, readout)\n"
                "  --drop-hint      a .nam file dragged over the window\n"
                "  --eq             Graphic EQ overlay with a drawn curve (low cut, notch, air)\n"
                "  --profile-search the Find profiles window: its intro, a search's results and an empty search\n";
            return 0;
        }
    }

    juce::String outDir = "ui-shots";
    int onlyScale = 0;
    bool collapsed = false;
    bool extreme = false;
    bool signal = false;
    float shapeValue = 0.0f;
    bool hasShape = false, legacy = false, profileCard = false, engineClip = false, settings = false, xyTouch = false, dropHint = false, eq = false, profileSearch = false;
    juce::String profilePath;
    for (int i = 1; i < argc; ++i)
    {
        const juce::String t(argv[i]);
        if (t == "--out" && i + 1 < argc)        outDir    = argv[++i];
        else if (t == "--profile" && i + 1 < argc) profilePath = argv[++i];
        else if (t == "--scale" && i + 1 < argc) onlyScale = juce::String(argv[++i]).getIntValue();
        else if (t == "--collapsed")             collapsed = true;
        else if (t == "--extreme")               extreme   = true;
        else if (t == "--signal")                signal    = true;
        else if (t == "--shape" && i + 1 < argc) { shapeValue = juce::String(argv[++i]).getFloatValue(); hasShape = true; }
        else if (t == "--legacy")                legacy    = true;
        else if (t == "--profile-card")          profileCard = true;
        else if (t == "--engine-clip")           engineClip = true;
        else if (t == "--settings")              settings  = true;
        else if (t == "--xy-touch")              xyTouch   = true;
        else if (t == "--drop-hint")             dropHint  = true;
        else if (t == "--eq")                    eq        = true;
        else if (t == "--profile-search")        profileSearch = true;
    }

    // Collapsed (scope folded away) is the other fold state. The harness drives it
    // through a scratch settings root rather than the machine's saved state, so
    // --collapsed alone is enough and nothing here depends on the real AppData.
    const float baseHeight = collapsed ? 180.0f : kBaseHeight;

    auto scratchRoot = juce::File::getSpecialLocation(juce::File::tempDirectory)
                           .getChildFile("DistortionUiSnapshot");
    scratchRoot.deleteRecursively();
    PluginEditor::setDataRootOverride(scratchRoot);

    auto dir = juce::File::getCurrentWorkingDirectory().getChildFile(outDir);
    dir.createDirectory();

    // The "Find profiles" window on its own: its intro, then the results
    // of a real search over a scratch disk.
    if (profileSearch)
    {
        const auto disk = scratchRoot.getChildFile("disk");
        for (const auto* path : { "Users/me/AppData/Roaming/TONE3000/Library/Cali.nam",
                                  "Users/me/Desktop/NAM Packs/Amps/a.nam", "Users/me/Desktop/NAM Packs/Amps/b.nam",
                                  "Users/me/Desktop/NAM Packs/Pedals/c.nam",
                                  "Users/me/Documents/Two notes/Captures/d.nam", "Users/me/Downloads/e.nam" })
        {
            const auto f = disk.getChildFile(path);
            f.getParentDirectory().createDirectory();
            f.replaceWithText("{}");
        }
        ProfileLibrary::SearchOptions options;
        options.roots = { disk };
        options.knownFirst = { disk.getChildFile("Users/me/AppData/Roaming/TONE3000/Library") };
        const auto home = disk.getChildFile("Users/me");
        options.neverCollapseTo = { home, home.getChildFile("Desktop"), home.getChildFile("Documents"),
                                    home.getChildFile("Downloads") };

        auto render = [&](ProfileSearchContent& content, const juce::String& name)
        {
            juce::Image image(juce::Image::ARGB, content.getWidth(), content.getHeight(), true);
            {
                juce::Graphics g(image);
                g.fillAll(juce::Colour(0xFF111111));   // the dialog's background
                content.paintEntireComponent(g, true);
            }
            const auto out = dir.getChildFile(name);
            out.deleteFile();
            std::unique_ptr<juce::FileOutputStream> stream(out.createOutputStream());
            juce::PNGImageFormat png;
            const bool ok = stream != nullptr && png.writeImageToStream(image, *stream);
            std::cout << "  " << name << (ok ? "  ok" : "  FAILED") << "\n";
            return ok;
        };
        bool ok = true;
        {
            ProfileSearchContent intro(options, true, nullptr);
            ok &= render(intro, "profile-search-intro.png");
        }
        {
            ProfileSearchContent results(options, false, nullptr);
            juce::MessageManager::getInstance()->runDispatchLoopUntil(800);   // the search finishes
            ok &= render(results, "profile-search-results.png");
        }
        {
            auto nothing = options;
            nothing.roots = { scratchRoot.getChildFile("empty") };
            nothing.knownFirst = {};
            nothing.roots[0].createDirectory();
            ProfileSearchContent empty(nothing, false, nullptr);
            juce::MessageManager::getInstance()->runDispatchLoopUntil(800);
            ok &= render(empty, "profile-search-empty.png");
        }
        scratchRoot.deleteRecursively();
        std::cout << (ok ? "OK -> " : "FAILED -> ") << dir.getFullPathName() << "\n";
        return ok ? 0 : 1;
    }

    PluginProcessor proc;
    proc.setRateAndBufferSizeDetails(44100.0, 512);
    proc.prepareToPlay(44100.0, 512);

    auto setParam = [&proc](const char* id, float v)
    {
        if (auto* p = proc.parameters.getParameter(id))
            p->setValueNotifyingHost(p->convertTo0to1(v));
    };
    if (hasShape) setParam("shape", shapeValue);
    if (eq)
    {
        // A curve that shows both ends and the middle: high-pass (80 Hz), low cut, 1 kHz notch,
        // air lift, low-pass (10 kHz); the end dots show their cutoff markers.
        GraphicEqCurve::Bands target {};
        target[0] = -12.0f;
        for (int i = 1; i <= 3; ++i) target[(size_t) i] = -24.0f;
        target[4] = -12.0f;
        target[17] = -24.0f;
        for (int i = 26; i <= 29; ++i) target[(size_t) i] = 6.0f;
        target[30] = -6.0f;
        for (int i = 0; i < DSPConstants::EQ_NUM_BANDS; ++i)
            if (auto* p = proc.parameters.getParameter(PluginProcessor::eqBandParamId(i)))
                p->setValueNotifyingHost(p->convertTo0to1(target[(size_t) i]));
    }
    if (legacy)   { setParam("legacyFilter", 1.0f); setParam("filterMode", 1.0f); setParam("highPassFreq", 800.0f); }

    // The profile library lives in the scratch root too, so the card's position
    // ("1 / 1") never depends on what this machine has collected.
    proc.setProfileLibraryRoot(scratchRoot.getChildFile("Profiles"));
    juce::File profileFile;
    if (profilePath.isNotEmpty())
    {
        // Copied under its own folder's name, as the factory set and packs sit in a
        // library, so the card and menu tidy its name as they would there.
        const auto source = juce::File::getCurrentWorkingDirectory().getChildFile(profilePath);
        const auto target = proc.getProfileLibrary().getRoot()
                                .getChildFile(source.getParentDirectory().getFileName())
                                .getChildFile(source.getFileName());
        if (target.getParentDirectory().createDirectory().wasOk() && source.copyFileTo(target))
            profileFile = target;
    }

    if (profilePath.isNotEmpty() && ! proc.loadProfileBlocking(profileFile))
    {
        std::cout << "Profile failed to load: " << proc.getProfileStatus().error << "\n";
        return 1;
    }
    if (engineClip)
        proc.setProfileEnabled(false);

    const int scales[] = { 70, 80, 90, 100 };
    bool allOk = true;

    for (int pct : scales)
    {
        if (onlyScale != 0 && pct != onlyScale)
            continue;

        const int w = juce::roundToInt(kBaseWidth * pct / 100.0f);
        const int h = juce::roundToInt(baseHeight * pct / 100.0f);

        // Rewritten per scale: the editor applies windowScale from settings in its
        // constructor, so matching it to the size requested below keeps the two
        // from disagreeing.
        writeScratchSettings(scratchRoot, collapsed, pct, eq ? 2 : 0);

        juce::String name = juce::String(collapsed ? "collapsed-" : "scale-") + juce::String(pct);
        if (extreme)
            name += "-extreme";
        if (signal)
            name += "-signal";
        if (hasShape)
            name += "-shape" + juce::String(shapeValue, 0);
        if (legacy)
            name += "-legacy";
        if (profilePath.isNotEmpty())
            name += "-profile";
        if (engineClip)
            name += "-clip";
        if (profileCard)
            name += "-card";
        if (settings)
            name += "-settings";
        if (xyTouch)
            name += "-xy";
        if (dropHint)
            name += "-drop";
        if (eq)
            name += "-eq";
        allOk &= snapshot(proc, w, h, dir.getChildFile(name + ".png"), extreme, signal, profileCard, settings, xyTouch, dropHint);
    }

    scratchRoot.deleteRecursively();

    std::cout << (allOk ? "OK" : "FAILED") << " -> " << dir.getFullPathName() << "\n";
    return allOk ? 0 : 1;
}
