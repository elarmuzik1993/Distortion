#include "PluginEditor.h"
#include "PluginProcessor.h"
#include "GitVersion.h"
#include "FactoryPresets.h"
#include "Diagnostics/AppPaths.h"

PluginEditor::PluginEditor(PluginProcessor& p)
    : AudioProcessorEditor(&p), audioProcessor(p), oscilloscope(p), gainReductionMeter(p), phaseCorrelationMeter(p)
{
    // paint() fills the full bounds with black before drawing — tell JUCE so it
    // skips the pre-paint clear. On X11 this removes a brief flash of the parent
    // window's background that can appear between size-change and child repaints
    // during the fold animation.
    setOpaque (true);

    // Font scale factor (672/960 = 0.7)
    const float fs = 672.0f / 960.0f;

    addAndMakeVisible(oscilloscope);

    // XY Morph Pad overlay (on top of oscilloscope; draws its puck while in use)
    addAndMakeVisible(xyMorphPad);
    xyMorphPad.onPositionChanged = [this](float x, float y)
    {
        morphDistortionParameters(x, y);
    };
    xyMorphPad.getReadout = [this]
    {
        juce::String text;
        if (auto* drive = audioProcessor.parameters.getRawParameterValue("distortionAmount"))
            text << "DRIVE " << juce::roundToInt(drive->load()) << "%";
        if (auto* shape = audioProcessor.parameters.getParameter("shape"))
            text << "   SHAPE " << shape->getCurrentValueAsText();
        return text;
    };

    // Free-draw Graphic EQ overlay — shares the scope slot with the XY pad; the
    // Settings "Overlay" selector decides which one is interactive. Reads/writes
    // the eqThird0..30 APVTS params so the curve automates and saves with presets.
    addChildComponent(graphicEqOverlay);
    graphicEqOverlay.getBandDb = [this](int i) -> float
    {
        if (auto* param = audioProcessor.parameters.getParameter(PluginProcessor::eqBandParamId(i)))
            return param->convertFrom0to1(param->getValue());
        return 0.0f;
    };
    graphicEqOverlay.onBandChanged = [this](int i, float db)
    {
        if (auto* param = audioProcessor.parameters.getParameter(PluginProcessor::eqBandParamId(i)))
            param->setValueNotifyingHost(param->convertTo0to1(db));
    };
    graphicEqOverlay.onGestureBegin = [this](int i)
    {
        if (auto* param = audioProcessor.parameters.getParameter(PluginProcessor::eqBandParamId(i)))
            param->beginChangeGesture();
    };
    graphicEqOverlay.onGestureEnd = [this](int i)
    {
        if (auto* param = audioProcessor.parameters.getParameter(PluginProcessor::eqBandParamId(i)))
            param->endChangeGesture();
    };
    graphicEqOverlay.getSampleRate = [this]() { return audioProcessor.getSampleRate(); };
    // eqEnabled is stored as "1 = active"; the overlay speaks in terms of bypass.
    graphicEqOverlay.getBypassed = [this]() -> bool
    {
        if (auto* param = audioProcessor.parameters.getParameter("eqEnabled"))
            return param->getValue() < 0.5f;   // enabled < 0.5 => bypassed
        return false;
    };
    graphicEqOverlay.onBypassToggle = [this](bool bypass)
    {
        if (auto* param = audioProcessor.parameters.getParameter("eqEnabled"))
            param->setValueNotifyingHost(bypass ? 0.0f : 1.0f);
    };

    addAndMakeVisible(gainReductionMeter);
    addAndMakeVisible(phaseCorrelationMeter);

    // Setup logo title
    addAndMakeVisible(logoTitle);

    // Setup version label (bottom left corner)
    addAndMakeVisible(versionLabel);
    versionLabel.setText(GIT_VERSION_STRING, juce::dontSendNotification);
    versionLabel.setFont(juce::Font(10.0f * fs));
    versionLabel.setColour(juce::Label::textColourId, juce::Colour(0x88, 0x88, 0x88));  // Gray text
    versionLabel.setJustificationType(juce::Justification::left);

    // Note: setSize moved to end of constructor so all components exist when resized() fires
    setResizable(false, false);

    // Load UI texture from Resources folder
    backgroundImage = juce::ImageCache::getFromMemory(
        BinaryData::ui_texture_png,
        BinaryData::ui_texture_pngSize
    );

    // Intensified crack layer, crossfaded in while EXTREME is on. Same canvas and
    // registration as the base texture, so one geometry serves both.
    extremeTextureImage = juce::ImageCache::getFromMemory(
        BinaryData::ui_texture_extreme_png,
        BinaryData::ui_texture_extreme_pngSize
    );

    // Cached once so the 60Hz tick doesn't repeat a parameter-map lookup.
    extremeParam = audioProcessor.parameters.getRawParameterValue("extremeEnabled");


    setupSlider(inputGainSlider, inputGainLabel, "Input Gain",
        inputGainAttachment, "inputGain");
    setupSlider(distortionAmountSlider, distortionAmountLabel, "Drive",
        distortionAmountAttachment, "distortionAmount");
    setupSlider(distMixSlider, distMixLabel, "Blend",
        distMixAttachment, "distMix");
    setupSlider(toneSlider, toneLabel, "Tone",
        toneAttachment, "tone");
    setupSlider(outputGainSlider, outputGainLabel, "Output Gain",
        outputGainAttachment, "outputGain");
    setupSlider(shapeSlider, shapeLabel, "Shape", shapeAttachment, "shape");
    shapeSlider.setBipolar(true);
    shapeSlider.setDoubleClickReturnValue(true, 0.0);  // Flat (setupSlider defaults to 50)
    // setupSlider installed an integer text function; Shape reads "Bark 60" / "Flat" / "Scoop 60".
    shapeSlider.textFromValueFunction = [](double v) { return ShapeFilter::toText((float) v); };
    shapeSlider.valueFromTextFunction = [](const juce::String& t) { return (double) ShapeFilter::fromText(t); };
    shapeSlider.updateText();

    // The v2.3 input filter, laid out as v2.3 had it: the knob with the mode picker in
    // its label slot. Shape's slot shows it while Settings > Legacy Filter is on;
    // updateInputStageControls (constructor + timerCallback) swaps the two.
    setupSlider(legacyFilterSlider, legacyFilterLabel, "Filter", legacyFilterAttachment, "highPassFreq");
    legacyFilterSlider.setDoubleClickReturnValue(true, DSPConstants::DEFAULT_HIPASS_FREQ);
    legacyFilterSlider.textFromValueFunction = [](double v) { return juce::String(juce::roundToInt(v)) + " Hz"; };
    legacyFilterSlider.updateText();
    legacyFilterSlider.setVisible(false);
    legacyFilterLabel.setVisible(false);
    addChildComponent(legacyFilterModeBox);
    legacyFilterModeBox.setLookAndFeel(&comboBoxLookAndFeel);
    legacyFilterModeBox.addItem("High Pass", 1);
    legacyFilterModeBox.addItem("Low Pass", 2);
    legacyFilterModeBox.addItem("Band Pass", 3);
    legacyFilterModeAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(
        audioProcessor.parameters, "filterMode", legacyFilterModeBox);
    legacyFilterSwitch = audioProcessor.parameters.getRawParameterValue("legacyFilter");
    setupSlider(lfoRateSlider, lfoRateLabel, "LFO Rate",
        lfoRateAttachment, "lfoRate");
    setupSlider(lfoDepthSlider, lfoDepthLabel, "LFO Depth",
        lfoDepthAttachment, "lfoDepth");

    // Setup LFO waveform selector
    addAndMakeVisible(lfoWaveformComboBox);
    lfoWaveformComboBox.setLookAndFeel(&comboBoxLookAndFeel);  // Apply neon red styling
    lfoWaveformComboBox.addItem("Sine", 1);
    lfoWaveformComboBox.addItem("Triangle", 2);
    lfoWaveformComboBox.addItem("Square", 3);
    lfoWaveformComboBox.addItem("Saw", 4);
    lfoWaveformComboBox.addItem("Random", 5);

    lfoWaveformAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(
        audioProcessor.parameters, "lfoWaveform", lfoWaveformComboBox);

    addAndMakeVisible(lfoWaveformLabel);
    lfoWaveformLabel.setText("Wave", juce::dontSendNotification);
    lfoWaveformLabel.setJustificationType(juce::Justification::centred);
    lfoWaveformLabel.setColour(juce::Label::textColourId, juce::Colours::white);
    lfoWaveformLabel.setFont(juce::Font(10.0f * fs, juce::Font::bold));

    // LFO Destination Selector
    addAndMakeVisible(lfoDestinationComboBox);
    lfoDestinationComboBox.setLookAndFeel(&comboBoxLookAndFeel);
    lfoDestinationComboBox.addItem("Drive", 1);
    lfoDestinationComboBox.addItem("Tone", 2);
    lfoDestinationComboBox.addItem("Shape", 3);
    lfoDestinationComboBox.addItem("Blend", 4);
    lfoDestinationComboBox.addItem("Out Gain", 5);

    lfoDestinationAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(
        audioProcessor.parameters, "lfoDestination", lfoDestinationComboBox);

    addAndMakeVisible(lfoDestinationLabel);
    lfoDestinationLabel.setText("Target", juce::dontSendNotification);
    lfoDestinationLabel.setJustificationType(juce::Justification::centred);
    lfoDestinationLabel.setColour(juce::Label::textColourId, juce::Colours::white);
    lfoDestinationLabel.setFont(juce::Font(10.0f * fs, juce::Font::bold));

    // Add destination lock icon
    addAndMakeVisible(lfoDestinationLock);

    // BPM sync toggle button
    addAndMakeVisible(lfoBpmSyncButton);
    lfoBpmSyncButton.setButtonText("SYNC");
    lfoBpmSyncButton.setClickingTogglesState(true);
    lfoBpmSyncButton.setColour(juce::TextButton::buttonColourId, juce::Colour(0xFF1A1A1A));
    lfoBpmSyncButton.setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xFFFF0044));
    lfoBpmSyncButton.setColour(juce::TextButton::textColourOffId, juce::Colour(0xFFFF0044));
    lfoBpmSyncButton.setColour(juce::TextButton::textColourOnId, juce::Colours::white);
    lfoBpmSyncAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        audioProcessor.parameters, "lfoBpmSync", lfoBpmSyncButton);
    lfoBpmSyncButton.onStateChange = [this]() { updateLFOVisibility(); };

    // LFO polarity invert button
    addAndMakeVisible(lfoInvertButton);
    lfoInvertButton.setButtonText("INV");
    lfoInvertButton.setClickingTogglesState(true);
    lfoInvertButton.setColour(juce::TextButton::buttonColourId,  juce::Colour(0xFF1A1A1A));
    lfoInvertButton.setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xFFFF0044));
    lfoInvertButton.setColour(juce::TextButton::textColourOffId, juce::Colour(0xFFFF0044));
    lfoInvertButton.setColour(juce::TextButton::textColourOnId,  juce::Colours::white);
    lfoInvertAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        audioProcessor.parameters, "lfoInvert", lfoInvertButton);

    // BPM division dropdown
    addAndMakeVisible(lfoBpmDivisionComboBox);
    lfoBpmDivisionComboBox.setLookAndFeel(&comboBoxLookAndFeel);
    lfoBpmDivisionComboBox.addItem("1/1",   1);
    lfoBpmDivisionComboBox.addItem("1/2",   2);
    lfoBpmDivisionComboBox.addItem("1/4",   3);
    lfoBpmDivisionComboBox.addItem("1/8",   4);
    lfoBpmDivisionComboBox.addItem("1/16",  5);
    lfoBpmDivisionComboBox.addItem("1/32",  6);
    lfoBpmDivisionComboBox.addItem("1/4T",  7);
    lfoBpmDivisionComboBox.addItem("1/8T",  8);
    lfoBpmDivisionComboBox.addItem("1/16T", 9);
    lfoBpmDivisionAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(
        audioProcessor.parameters, "lfoBpmDivision", lfoBpmDivisionComboBox);

    addAndMakeVisible(lfoBpmDivisionLabel);
    lfoBpmDivisionLabel.setText("Division", juce::dontSendNotification);
    lfoBpmDivisionLabel.setJustificationType(juce::Justification::centred);
    lfoBpmDivisionLabel.setColour(juce::Label::textColourId, juce::Colours::white);
    lfoBpmDivisionLabel.setFont(juce::Font(10.0f * fs, juce::Font::bold));

    // Setup waveshaper mix knob
    setupSlider(waveshaperSlider, waveshaperLabel, "Harmonics",
        waveshaperAttachment, "waveshaperMix");

    // Setup compressor knobs
    setupSlider(compPeakReductionSlider, compPeakReductionLabel, "Peak Reduction",
        compPeakReductionAttachment, "compPeakReduction");
    setupSlider(compMakeupGainSlider, compMakeupGainLabel, "Makeup Gain",
        compMakeupGainAttachment, "compMakeupGain");

    // Setup Compress/Limit dropdown
    addAndMakeVisible(compRatioComboBox);
    compRatioComboBox.setLookAndFeel(&comboBoxLookAndFeel);  // Apply neon red styling
    compRatioComboBox.addItem("Compress", 1);  // 3:1 ratio
    compRatioComboBox.addItem("Limit", 2);     // 12:1 ratio

    compRatioAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(
        audioProcessor.parameters, "compRatio", compRatioComboBox);

    addAndMakeVisible(compRatioLabel);
    compRatioLabel.setText("Mode", juce::dontSendNotification);
    compRatioLabel.setJustificationType(juce::Justification::centred);
    compRatioLabel.setColour(juce::Label::textColourId, juce::Colours::white);
    compRatioLabel.setFont(juce::Font(10.0f * fs, juce::Font::bold));

    // Setup compression enable toggle
    addAndMakeVisible(compEnableToggle);
    compEnableToggle.setButtonText("COMP");
    compEnableToggle.setLookAndFeel(&checkboxLookAndFeel);

    compEnableAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        audioProcessor.parameters, "compEnabled", compEnableToggle);

    // Setup collapsible compression tab header
    addAndMakeVisible(compressionTabHeader);
    compressionTabHeader.onToggle = [this](bool expanded)
    {
        isCompressionExpanded = expanded;
        updateCompressionVisibility();
        resized();
        updateExpansionBackdrop();
    };

    // Setup LFO enable toggle
    addAndMakeVisible(lfoEnableToggle);
    lfoEnableToggle.setButtonText("LFO");
    lfoEnableToggle.setLookAndFeel(&checkboxLookAndFeel);

    lfoEnableAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        audioProcessor.parameters, "lfoEnabled", lfoEnableToggle);

    // Setup collapsible LFO tab header
    addAndMakeVisible(lfoTabHeader);
    lfoTabHeader.onToggle = [this](bool expanded)
    {
        isLFOExpanded = expanded;
        updateLFOVisibility();
        resized();
        updateExpansionBackdrop();
    };

    // Add LFO lock icon
    addAndMakeVisible(lfoEnableLock);

    // Setup Sub Guard knob with snap behavior
    setupSlider(subGuardSlider, subGuardLabel, "Sub Guard", subGuardAttachment, "subGuardFreq");

    // Custom text display with mode indicators
    subGuardSlider.textFromValueFunction = [](double v) {
        // Check for OFF position first
        if (v <= 1.0) return juce::String("OFF");

        // Normal frequency display with snap points
        juce::String text = juce::String(static_cast<int>(v)) + " Hz";
        if (std::abs(v - 60.0) <= 8.0) text = "60Hz PRESERVE";
        else if (std::abs(v - 100.0) <= 8.0) text = "100Hz CONTROL";
        else if (std::abs(v - 150.0) <= 8.0) text = "150Hz AGGRO";
        return text;
    };

    // Snap to OFF and the preset frequencies when the value changes. Randomize lands on
    // the same points (SubGuardKnob::snap), so a roll never needs this second write.
    subGuardSlider.onValueChange = [this]() {
        const float v = (float) subGuardSlider.getValue();
        const float snapped = SubGuardKnob::snap(v);
        if (! juce::exactlyEqual(snapped, v))
            subGuardSlider.setValue(snapped);
    };

    addAndMakeVisible(clipTypeComboBox);
    clipTypeComboBox.setLookAndFeel(&clipColumnLookAndFeel);
    clipTypeComboBox.addItem("Brutal Fuzz", 1);
    clipTypeComboBox.addItem("Tube Overdrive", 2);
    clipTypeComboBox.addItem("Bit Crusher", 3);
    clipTypeComboBox.addItem("Tape Saturation", 4);
    clipTypeComboBox.addItem("Transformer", 5);
    clipTypeComboBox.addItem("Diode Clipper", 6);
    clipTypeComboBox.addItem("Decimator", 7);

    clipTypeAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(
        audioProcessor.parameters, "clipType", clipTypeComboBox);

    addAndMakeVisible(extremeButton);
    extremeButton.setButtonText("EXTREME");
    extremeButton.setLookAndFeel(&clipColumnLookAndFeel);
    extremeButton.setClickingTogglesState(true);
    extremeButton.setColour(juce::TextButton::buttonColourId, juce::Colour(0xFF1A1A1A));
    extremeButton.setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xFFFF0044));
    extremeButton.setColour(juce::TextButton::textColourOffId, juce::Colour(0xFFFF0044));
    extremeButton.setColour(juce::TextButton::textColourOnId, juce::Colours::white);
    extremeAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        audioProcessor.parameters, "extremeEnabled", extremeButton);

    addAndMakeVisible(cleanBoostButton);
    cleanBoostButton.setButtonText("BOOST");
    cleanBoostButton.setLookAndFeel(&clipColumnLookAndFeel);
    cleanBoostButton.setClickingTogglesState(true);
    cleanBoostButton.setColour(juce::TextButton::buttonColourId, juce::Colour(0xFF1A1A1A));
    cleanBoostButton.setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xFFFF0044));
    cleanBoostButton.setColour(juce::TextButton::textColourOffId, juce::Colour(0xFFFF0044));
    cleanBoostButton.setColour(juce::TextButton::textColourOnId, juce::Colours::white);
    cleanBoostAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        audioProcessor.parameters, "cleanBoost", cleanBoostButton);

    addAndMakeVisible(profileButton);
    profileButton.setButtonText("PROFILE");
    profileButton.setLookAndFeel(&clipColumnLookAndFeel);
    profileButton.getProperties().set(ClipColumnLookAndFeel::hasEndZones, true);   // the arrows' ends
    profileButton.setColour(juce::TextButton::buttonColourId, juce::Colour(0xFF1A1A1A));
    profileButton.setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xFFFF0044));
    profileButton.setColour(juce::TextButton::textColourOffId, juce::Colour(0xFFFF0044));
    profileButton.setColour(juce::TextButton::textColourOnId, juce::Colours::white);
    profileButton.onClick = [this]() { showProfileMenu(); };
    addAndMakeVisible(profilePrevButton);
    addAndMakeVisible(profileNextButton);
    profilePrevButton.onClick = [this]() { stepProfile(-1); };
    profileNextButton.onClick = [this]() { stepProfile(1); };
    // CLIP / NAM: flips which engine plays. With nothing loaded, NAM brings back
    // the last profile (the one last cleared here, else the last one chosen in an
    // editor), else the default factory profile; with none on disk, it opens the
    // profile menu.
    addAndMakeVisible(profileEngineSwitch);
    profileEngineSwitch.onClick = [this]()
    {
        const auto status = audioProcessor.getProfileStatus();
        if (status.name.isEmpty() && ! status.loading)
        {
            juce::String lastChosen;
            if (auto xml = juce::parseXML(getSettingsFile()))
                lastChosen = xml->getStringAttribute("lastProfile");
            const auto resume = ProfileLibrary::profileToResume(audioProcessor.getLastClearedProfile(), lastChosen,
                                                                audioProcessor.getProfileLibrary().defaultProfile());
            if (resume.existsAsFile())
                loadLibraryProfile(resume, 0);
            else
                showProfileMenu();
            return;
        }
        audioProcessor.setProfileEnabled(! audioProcessor.isProfileEnabled());
        updateProfileIndicator();
    };

    // Setup preset selector
    addAndMakeVisible(presetSelector);
    presetSelector.setLookAndFeel(&comboBoxLookAndFeel);  // Apply neon red styling
    presetSelector.setTextWhenNothingSelected("Select Preset...");
    presetSelector.onChange = [this]()
    {
        int selectedId = presetSelector.getSelectedId();

        // Handle Save action item
        if (selectedId == 9990)
        {
            presetSelector.setSelectedId(0, juce::dontSendNotification);

            auto* w = new juce::AlertWindow("Save Preset", "Enter preset name:", juce::AlertWindow::NoIcon);
            w->addTextEditor("presetName", "", "Preset Name:");
            w->addButton("OK", 1, juce::KeyPress(juce::KeyPress::returnKey));
            w->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));

            juce::Component::SafePointer<PluginEditor> safeThis (this);
            w->enterModalState(true, juce::ModalCallbackFunction::create([safeThis, w](int result)
            {
                // Read the editor contents from w (always valid until we delete it),
                // but only touch editor state if the editor still exists — the user
                // may have closed the plugin while this modal was open.
                if (result == 1 && safeThis != nullptr)
                {
                    juce::String presetName = w->getTextEditorContents("presetName");
                    if (presetName.isNotEmpty())
                    {
                        safeThis->savePreset(presetName);
                        safeThis->audioProcessor.parameters.state.setProperty("currentPresetName", presetName, nullptr);
                        safeThis->refreshPresetList();
                    }
                }
                delete w;
            }));
            return;
        }

        // Handle Delete action item
        if (selectedId == 9991)
        {
            presetSelector.setSelectedId(0, juce::dontSendNotification);

            // Build a popup of deletable user presets
            auto presetDir = getPresetDirectory();
            auto presetFiles = presetDir.findChildFiles(juce::File::findFiles, false, "*.xml");

            if (presetFiles.isEmpty()) return;

            juce::PopupMenu deleteMenu;
            for (int i = 0; i < presetFiles.size(); ++i)
                deleteMenu.addItem(i + 1, presetFiles[i].getFileNameWithoutExtension());

            juce::Component::SafePointer<PluginEditor> safeThis (this);
            deleteMenu.showMenuAsync(juce::PopupMenu::Options(), [safeThis, presetFiles](int result)
            {
                if (result > 0 && safeThis != nullptr)
                {
                    juce::String presetName = presetFiles[result - 1].getFileNameWithoutExtension();

                    auto options = juce::MessageBoxOptions()
                        .withIconType(juce::MessageBoxIconType::WarningIcon)
                        .withTitle("Delete Preset")
                        .withMessage("Are you sure you want to delete '" + presetName + "'?")
                        .withButton("OK")
                        .withButton("Cancel");

                    juce::AlertWindow::showAsync(options, [safeThis, presetName](int r)
                    {
                        if (r == 1 && safeThis != nullptr)
                        {
                            safeThis->deletePreset(presetName);
                            safeThis->refreshPresetList();
                        }
                    });
                }
            });
            return;
        }

        // Normal preset selection
        if (selectedId > 0)
        {
            juce::String presetName = presetSelector.getText();

            if (FactoryPresets::isFactory(presetName))
                loadFactoryPreset(presetName);
            else
                loadPreset(presetName);

            // Persist the selected preset name so the DAW session can restore it
            audioProcessor.parameters.state.setProperty("currentPresetName", presetName, nullptr);
        }
    };

    // Load presets
    refreshPresetList();

    // Setup global mix slider (plugin wet/dry)
    addAndMakeVisible(globalMixSlider);
    globalMixSlider.setSliderStyle(juce::Slider::LinearHorizontal);
    globalMixSlider.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
    globalMixSlider.setColour(juce::Slider::trackColourId, juce::Colour(0xFFFF0044));
    globalMixSlider.setColour(juce::Slider::thumbColourId, juce::Colours::white);
    globalMixSlider.setColour(juce::Slider::backgroundColourId, juce::Colour(0xFF333333));
    globalMixAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
        audioProcessor.parameters, "globalMix", globalMixSlider);

    addAndMakeVisible(globalMixLabel);
    globalMixLabel.setText("MIX", juce::dontSendNotification);
    globalMixLabel.setJustificationType(juce::Justification::centredRight);
    globalMixLabel.setColour(juce::Label::textColourId, juce::Colour(0xFFAAAAAA));

    // Setup randomize button
    addAndMakeVisible(randomizeButton);
    randomizeButton.setButtonText("Randomize");
    randomizeButton.onClick = [this]() { randomizeAllParameters(); };

    // Apply neon red styling
    randomizeButton.setColour(juce::TextButton::buttonColourId, juce::Colours::black);
    randomizeButton.setColour(juce::TextButton::textColourOffId, juce::Colour(0xFF, 0x00, 0x44));  // Neon red text
    randomizeButton.setColour(juce::TextButton::textColourOnId, juce::Colours::white);  // White when pressed
    randomizeButton.setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xFF, 0x00, 0x44));  // Neon red when pressed
    randomizeButton.setColour(juce::ComboBox::outlineColourId, juce::Colour(0xFF, 0x00, 0x44));  // Neon red outline

    // History arrows and Mutate, in the strip under Randomize.
    addAndMakeVisible(rollBackButton);
    addAndMakeVisible(rollForwardButton);
    rollBackButton.onClick = [this]() { stepRandomizeHistory(-1); };
    rollForwardButton.onClick = [this]() { stepRandomizeHistory(+1); };
    addAndMakeVisible(mutateButton);
    mutateButton.setButtonText("Mutate");
    mutateButton.setTooltip("A small random step from the current sound");

    // Tooltips for the main controls, shown while Settings > Tooltips is on (the
    // default). Short: what the control does, not how it is built.
    inputGainSlider.setTooltip("Input Gain: how hot the signal hits the drive");
    distortionAmountSlider.setTooltip("Drive: how much distortion, from clean to full");
    outputGainSlider.setTooltip("Output: the final level");
    shapeSlider.setTooltip("Shape: Bark (mid push) to the left, Scoop (mid cut) to the right");
    distMixSlider.setTooltip("Blend: the distorted signal against the clean one, inside the drive");
    toneSlider.setTooltip("Tone: rolls off the top end");
    subGuardSlider.setTooltip("Sub Guard: keeps the lows below this frequency clean (OFF at the left)");
    waveshaperSlider.setTooltip("Harmonics: adds a second saturator for extra overtones");
    clipTypeComboBox.setTooltip("Clip type: the character of the distortion (click to step, double-click for the list)");
    extremeButton.setTooltip("EXTREME: pushes the drive a further 9 dB");
    cleanBoostButton.setTooltip("BOOST: a clean, brighter lift in front of the drive");
    profileButton.setTooltip("PROFILE: play a NAM amp or pedal capture; the arrows browse your profiles");
    randomizeButton.setTooltip("Randomize: a new sound (right-click to lock controls)");
    globalMixSlider.setTooltip("Mix: the whole effect against the dry signal");
    presetSelector.setTooltip("Presets");
    lfoRateSlider.setTooltip("LFO Rate (a note value with SYNC on)");
    lfoDepthSlider.setTooltip("LFO Depth: how far the LFO moves its target");
    lfoDestinationComboBox.setTooltip("LFO target: the control the LFO moves");
    lfoBpmSyncButton.setTooltip("SYNC: lock the LFO to the host tempo");
    lfoInvertButton.setTooltip("INV: flip the LFO upside down");
    compPeakReductionSlider.setTooltip("Peak Reduction: how hard the compressor works");
    compMakeupGainSlider.setTooltip("Makeup Gain: level after the compressor");
    compRatioComboBox.setTooltip("Compress or Limit");
    settingsButton.setTooltip("Settings");
    scopeButton.setTooltip("Show or hide the oscilloscope");
    xyButton.setTooltip("XY Morph: drag on the scope to morph the drive");
    eqButton.setTooltip("Graphic EQ: draw a curve on the scope");
    mutateButton.onClick = [this]() { rollRandom(true); };
    mutateButton.setMouseCursor(juce::MouseCursor::PointingHandCursor);
    mutateButton.setColour(juce::TextButton::buttonColourId, juce::Colours::black);
    mutateButton.setColour(juce::TextButton::textColourOffId, juce::Colour(0xFF, 0x00, 0x44));
    mutateButton.setColour(juce::TextButton::textColourOnId, juce::Colours::white);
    mutateButton.setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xFF, 0x00, 0x44));
    mutateButton.setColour(juce::ComboBox::outlineColourId, juce::Colour(0xFF, 0x00, 0x44));
    updateRandomizeHistoryButtons();   // the history outlives the editor; a reopened window picks it up

    // Add right-click menu for lock management
    randomizeButton.setMouseCursor(juce::MouseCursor::PointingHandCursor);
    randomizeButton.onRightClick = [this]()
    {
        juce::PopupMenu menu;

        // Add lock/unlock options for each parameter
        menu.addSectionHeader("Lock/Unlock Parameters");
        menu.addSeparator();

        // Main parameters
        menu.addItem("Input Gain", true, isParameterLocked("inputGain"),
                     [this]() { toggleParameterLock("inputGain"); });
        menu.addItem("Output Gain", true, isParameterLocked("outputGain"),
                     [this]() { toggleParameterLock("outputGain"); });
        menu.addItem("Drive", true, isParameterLocked("distortionAmount"),
                     [this]() { toggleParameterLock("distortionAmount"); });
        if (showingLegacyFilter)   // the knob slot locks whatever it shows
        {
            menu.addItem("Filter Frequency", true, isParameterLocked("highPassFreq"),
                         [this]() { toggleParameterLock("highPassFreq"); });
            menu.addItem("Filter Mode", true, isParameterLocked("filterMode"),
                         [this]() { toggleParameterLock("filterMode"); });
        }
        else
        {
            menu.addItem("Shape", true, isParameterLocked("shape"), [this]() { toggleParameterLock("shape"); });
        }
        menu.addItem("Sub Guard", true, isParameterLocked("subGuardFreq"),
                     [this]() { toggleParameterLock("subGuardFreq"); });
        menu.addItem("Clip Type", true, isParameterLocked("clipType"),
                     [this]() { toggleParameterLock("clipType"); });
        menu.addItem("NAM Profile", true, isParameterLocked("namProfile"),
                     [this]() { toggleParameterLock("namProfile"); });
        menu.addItem("Blend", true, isParameterLocked("distMix"),
                     [this]() { toggleParameterLock("distMix"); });
        menu.addItem("Tone", true, isParameterLocked("tone"),
                     [this]() { toggleParameterLock("tone"); });
        menu.addItem("Harmonics", true, isParameterLocked("waveshaperMix"),
                     [this]() { toggleParameterLock("waveshaperMix"); });

        menu.addSeparator();
        menu.addSectionHeader("LFO");
        menu.addItem("LFO Rate", true, isParameterLocked("lfoRate"),
                     [this]() { toggleParameterLock("lfoRate"); });
        menu.addItem("LFO Depth", true, isParameterLocked("lfoDepth"),
                     [this]() { toggleParameterLock("lfoDepth"); });
        menu.addItem("LFO Waveform", true, isParameterLocked("lfoWaveform"),
                     [this]() { toggleParameterLock("lfoWaveform"); });
        menu.addItem("LFO Destination", true, isParameterLocked("lfoDestination"),
                     [this]() { toggleParameterLock("lfoDestination"); });
        menu.addItem("LFO Enable", true, isParameterLocked("lfoEnabled"),
                     [this]() { toggleParameterLock("lfoEnabled"); });
        menu.addItem("LFO Invert", true, isParameterLocked("lfoInvert"),
                     [this]() { toggleParameterLock("lfoInvert"); });

        menu.addSeparator();
        menu.addSectionHeader("Compression");
        menu.addItem("Peak Reduction", true, isParameterLocked("compPeakReduction"),
                     [this]() { toggleParameterLock("compPeakReduction"); });
        menu.addItem("Makeup Gain", true, isParameterLocked("compMakeupGain"),
                     [this]() { toggleParameterLock("compMakeupGain"); });
        menu.addItem("Comp Ratio", true, isParameterLocked("compRatio"),
                     [this]() { toggleParameterLock("compRatio"); });
        menu.addItem("Comp Enable", true, isParameterLocked("compEnabled"),
                     [this]() { toggleParameterLock("compEnabled"); });

        menu.addSeparator();
        menu.addSectionHeader("Character");
        menu.addItem("Extreme", true, isParameterLocked("extremeEnabled"),
                     [this]() { toggleParameterLock("extremeEnabled"); });
        menu.addItem("Clean Boost", true, isParameterLocked("cleanBoost"),
                     [this]() { toggleParameterLock("cleanBoost"); });
        menu.addItem("EQ Curve", true, isParameterLocked(Randomizer::eqCurveLock),
                     [this]() { toggleParameterLock(Randomizer::eqCurveLock); });

        menu.addSeparator();
        menu.addItem("Lock All", [this]()
        {
            for (auto& pair : parameterLocks)
                pair.second = true;
        });
        menu.addItem("Unlock All", [this]()
        {
            for (auto& pair : parameterLocks)
                pair.second = false;
        });

        menu.showMenuAsync(juce::PopupMenu::Options());
    };

    // Initialize all parameter locks to unlocked (false)
    parameterLocks["inputGain"] = false;
    parameterLocks["outputGain"] = false;
    parameterLocks["distortionAmount"] = false;
    parameterLocks["shape"] = false;
    parameterLocks["highPassFreq"] = false;
    parameterLocks["filterMode"] = false;
    parameterLocks["subGuardFreq"] = false;
    parameterLocks["clipType"] = false;
    parameterLocks["namProfile"] = false;   // not a parameter: the profile Randomize loads on NAM
    parameterLocks[Randomizer::eqCurveLock] = false;   // the 31 EQ dots, as one
    parameterLocks["distMix"] = false;
    parameterLocks["tone"] = false;
    parameterLocks["waveshaperMix"] = false;
    parameterLocks["lfoRate"] = false;
    parameterLocks["lfoDepth"] = false;
    parameterLocks["lfoEnabled"] = false;
    parameterLocks["lfoInvert"] = false;
    parameterLocks["lfoWaveform"] = false;
    parameterLocks["lfoDestination"] = false;
    parameterLocks["compPeakReduction"] = false;
    parameterLocks["compMakeupGain"] = false;
    parameterLocks["compRatio"] = false;
    parameterLocks["compEnabled"] = false;
    parameterLocks["extremeEnabled"] = false;
    parameterLocks["cleanBoost"] = false;

    // Add lock icons
    addAndMakeVisible(inputGainLock);
    addAndMakeVisible(outputGainLock);
    addAndMakeVisible(distortionAmountLock);
    addAndMakeVisible(shapeLock);
    addChildComponent(legacyFilterLock);   // shown with the legacy filter
    addAndMakeVisible(distMixLock);
    addAndMakeVisible(lfoRateLock);
    addAndMakeVisible(lfoDepthLock);
    addAndMakeVisible(compPeakReductionLock);
    addAndMakeVisible(compMakeupGainLock);
    addAndMakeVisible(subGuardLock);
    addAndMakeVisible(clipTypeLock);
    addAndMakeVisible(compRatioLock);
    addAndMakeVisible(compEnableLock);

    // Setup right-click handlers for all controls
    setupKnobRightClick(inputGainSlider, "inputGain");
    setupKnobRightClick(outputGainSlider, "outputGain");
    setupKnobRightClick(distortionAmountSlider, "distortionAmount");
    setupKnobRightClick(shapeSlider, "shape");
    setupKnobRightClick(legacyFilterSlider, "highPassFreq");
    setupKnobRightClick(legacyFilterModeBox, "filterMode");
    setupKnobRightClick(distMixSlider, "distMix");
    setupKnobRightClick(lfoRateSlider, "lfoRate");
    setupKnobRightClick(lfoDepthSlider, "lfoDepth");
    setupKnobRightClick(compPeakReductionSlider, "compPeakReduction");
    setupKnobRightClick(compMakeupGainSlider, "compMakeupGain");
    setupKnobRightClick(subGuardSlider, "subGuardFreq");
    setupKnobRightClick(clipTypeComboBox, "clipType");
    setupKnobRightClick(compRatioComboBox, "compRatio");
    setupKnobRightClick(compEnableToggle, "compEnabled");
    setupKnobRightClick(lfoEnableToggle, "lfoEnabled");
    setupKnobRightClick(lfoDestinationComboBox, "lfoDestination");

    // Initialize section visibility
    updateCompressionVisibility();
    updateLFOVisibility();

    // Expansion backdrop — starts hidden, appears when a tab is expanded in compact mode
    addChildComponent(expansionBackdrop);

    // Setup settings (gear) button
    addAndMakeVisible(settingsButton);
    settingsButton.onClick = [this]() { showSettingsOverlay(); };

    // Setup oscilloscope view toggle (compact <-> full) — duplicates the Settings toggle
    addAndMakeVisible(scopeButton);
    scopeButton.onClick = [this]() { toggleOscilloscopeMode(); };

    // Toolbar quick-toggles for the scope overlays — mirror the Settings
    // "Overlay" selector's XY / EQ positions (mutually exclusive).
    addAndMakeVisible(xyButton);
    xyButton.onClick = [this]() { toggleXyMorphOverlay(); };

    addAndMakeVisible(eqButton);
    eqButton.onClick = [this]() { toggleGraphicEqOverlay(); };

    // Always present, like the other toolbar buttons: dim when it has nothing to
    // say, pulsing when a mono source is detected, lit when on. A control that
    // comes and goes is one you cannot find when you want it. Clicking it flips
    // the parameter, so the fix is one click from where the problem shows.
    addAndMakeVisible(monoButton);
    monoButton.onClick = [this]()
    {
        if (auto* param = audioProcessor.parameters.getParameter("monoInput"))
            param->setValueNotifyingHost(monoButton.isActive() ? 0.0f : 1.0f);
    };

    // Above everything added so far; show() brings it to the front again.
    addChildComponent(profileCard);

    // Load UI settings — capture first-run state before loading
    const bool settingsFileExisted = getSettingsFile().existsAsFile();
    loadSettings();
    if (auto xml = juce::parseXML(getSettingsFile()))
    {
        const auto folder = xml->getStringAttribute("profileImportFolder");
        if (juce::File::isAbsolutePath(folder))
            profileImportFolder = juce::File(folder);
    }
    // Sync oversampling setting to processor (in case it was saved as non-default)
    audioProcessor.requestOversamplingRebuild(settingsState.oversamplingMode);
    applyOscilloscopeEnabled(settingsState.oscilloscopeEnabled);
    applyScopeOverlayMode(settingsState.scopeOverlayMode);
    scopeButton.setFullMode(settingsState.oscilloscopeEnabled);
    oscilloscope.setStereoMode(settingsState.oscilloscopeStereo);
    oscilloscope.setScopeLength(settingsState.scopeLength);

    // Set window size AFTER all components are added so resized() can position them all
    setSize(672, 395);
    applyWindowScale(settingsState.windowScalePercent);
    applyTooltips(settingsState.tooltipsEnabled);

    // Decide Shape vs the legacy filter now, so the first frame is right (no flicker).
    updateInputStageControls();

    // Start timer for LFO modulation visual feedback (60Hz)
    startTimerHz(60);

    // Construction-time sizing is done; allow animated folds from now on
    allowFoldAnimation = true;

    // First-run: settings file didn't exist before this session — show a one-time
    // consent notice and write the file so it won't show again.
    if (!settingsFileExisted)
    {
        showFirstRunNotice();
        saveSettings();
    }

    // Linked profile folders: settings may have changed in another instance's editor.
    if (auto xml = juce::parseXML(getSettingsFile()))
        audioProcessor.setLinkedProfileFolders(ProfileLibrary::parseFolderList(xml->getStringAttribute("profileFolders")));

    // The profile search is offered in the PROFILE menu, not by opening a window
    // here: a top-level window an editor opens by itself is unwelcome in a host,
    // and it took pluginval's Linux editor test down with an X11 BadAtom.
}

PluginEditor::~PluginEditor()
{
    stopTimer();
    foldAnimTimer.stopTimer();

    // A top-level window; it must not outlive the editor.
    delete profileSearchDialog.getComponent();

    // Destroy settings overlay before LookAndFeel instances
    settingsOverlay.reset();
    firstRunNotice.reset();

    // Reset LookAndFeel to nullptr before destruction to prevent crash
    // Components must not reference a LookAndFeel that may be destroyed before them
    compEnableToggle.setLookAndFeel(nullptr);
    lfoEnableToggle.setLookAndFeel(nullptr);
    clipTypeComboBox.setLookAndFeel(nullptr);
    extremeButton.setLookAndFeel(nullptr);
    cleanBoostButton.setLookAndFeel(nullptr);
    profileButton.setLookAndFeel(nullptr);
    compRatioComboBox.setLookAndFeel(nullptr);
    lfoWaveformComboBox.setLookAndFeel(nullptr);
    legacyFilterModeBox.setLookAndFeel(nullptr);
    lfoDestinationComboBox.setLookAndFeel(nullptr);
    lfoBpmDivisionComboBox.setLookAndFeel(nullptr);
    presetSelector.setLookAndFeel(nullptr);
}

//==============================================================================
void PluginEditor::setupSlider(CustomKnob& slider,
    juce::Label& label,
    const juce::String& text,
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>& attachment,
    const juce::String& paramID)
{

    // Add mouse wheel and double-click sensitivity
    slider.setMouseDragSensitivity(150);
    slider.setDoubleClickReturnValue(true, 50.0f); // Double-click returns to 50

    addAndMakeVisible(slider);


    if (audioProcessor.parameters.getParameter(paramID) != nullptr)
    {
        attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
            audioProcessor.parameters, paramID, slider);
        slider.textFromValueFunction = [](double value)
            {
                return juce::String(static_cast<int>(value));
            };
        slider.updateText();
    }
    else
    {
        jassertfalse; // Parameter not found - check your parameter IDs
    }

    // Configure label with neon red color
    label.setText(text, juce::dontSendNotification);
    label.setJustificationType(juce::Justification::centred);
    label.setColour(juce::Label::textColourId, juce::Colours::white);  // White text
    label.setColour(juce::Label::backgroundColourId, juce::Colours::transparentWhite);
    // Use base scale factor (fonts get repositioned in resized() anyway)
    const float fontScale = std::max(getWidth() / 960.0f, 672.0f / 960.0f);
    label.setFont(juce::Font(12.0f * fontScale, juce::Font::bold));

    addAndMakeVisible(label);
}

//==============================================================================
// Opacity the UI texture is composited at, over the black fill and under the
// neon frame. The artwork is already mostly low-alpha; this is the single knob
// for how present it reads. 1.0f draws it exactly as authored.
static constexpr float kTextureOpacity = 1.00f;

// How far the whole texture surface eases back once EXTREME is fully in, applied
// to the base artwork and the crack layer together. Stacking a second full-opacity
// layer on top of the base is what made the intensified state read as saturated;
// pulling the surface back keeps it busier without getting brighter.
static constexpr float kExtremeSurfaceDim = 0.26f;

// Alpha contrast applied to the copy the oscilloscope composites over its own
// backdrop. The artwork's red *fill* is low-alpha but vivid (a≈25, RGB≈163,0,0)
// while the cracks are high-alpha but dark (a≈221, RGB≈33,0,0). Drawn as-authored
// over the backdrop the fill hazes the whole band red; a gamma above 1 collapses
// the fill toward nothing while leaving the cracks essentially untouched.
static constexpr float kScopeAlphaGamma = 1.80f;

// Alpha lift for the EXTREME crack layer. Mirror image of the above: the resting
// state is curved *down* to stay clean, the engaged state is curved *up* to read
// as an event. The shatter artwork averages ~22% alpha, so composited as authored
// over a dark UI it stays subdued — a gamma below 1 makes the panel go red-hot
// without touching the resting look. Raise toward 1.0 for a subtler EXTREME.
static constexpr float kExtremeAlphaGamma = 0.55f;

// Re-curve an image's alpha channel. JUCE stores ARGB premultiplied, so each
// pixel is unpremultiplied before its alpha is remapped and premultiplied after.
static juce::Image withAlphaGamma(const juce::Image& source, float gamma)
{
    if (! source.isValid())
        return source;

    juce::uint8 lut[256];
    for (int i = 0; i < 256; ++i)
        lut[i] = (juce::uint8) juce::roundToInt(255.0f * std::pow(i / 255.0f, gamma));

    juce::Image out = source.createCopy();
    juce::Image::BitmapData data(out, juce::Image::BitmapData::readWrite);

    for (int y = 0; y < data.height; ++y)
    {
        for (int x = 0; x < data.width; ++x)
        {
            auto* px = reinterpret_cast<juce::PixelARGB*>(data.getPixelPointer(x, y));
            px->unpremultiply();
            px->setAlpha(lut[px->getAlpha()]);
            px->premultiply();
        }
    }

    return out;
}

void PluginEditor::rebuildScaledTextureIfNeeded()
{
    if (! backgroundImage.isValid() || getWidth() <= 0)
        return;

    // The texture is authored 1:1 against the *expanded* 960x564 layout, so it is
    // always scaled to the expanded size for the current window scale. The
    // collapsed strip blits sub-regions out of this same image, which keeps the
    // metal bands pinned to the title and control rows at identical scale.
    // Derived from width alone: width tracks the scale setting in both fold
    // states, so this stays correct without depending on the current height.
    const int w = getWidth();
    const int h = juce::roundToInt(w * 564.0f / 960.0f);

    if (scaledTexture.isValid() && scaledTextureSize == juce::Rectangle<int>(w, h))
        return;

    scaledTexture = backgroundImage.rescaled(w, h, juce::Graphics::highResamplingQuality);
    scaledExtremeTexture = extremeTextureImage.isValid()
        ? withAlphaGamma(extremeTextureImage.rescaled(w, h, juce::Graphics::highResamplingQuality),
                         kExtremeAlphaGamma)
        : juce::Image();
    scaledTextureSize = juce::Rectangle<int>(w, h);

    // The scope composites over its own backdrop rather than sitting behind it,
    // so the *base* layer gets the alpha curve; the metal bands keep the raw
    // artwork, which already matches the reference.
    //
    // The EXTREME layer carries its own lift (kExtremeAlphaGamma, applied above)
    // rather than this curve. Applying the resting curve here would gut it: the
    // shatter's fill sits around alpha 25, which the curve drops to ~4, so the
    // layer would composite at ~1.5% and never read.
    oscilloscope.setTextureLayers(withAlphaGamma(scaledTexture, kScopeAlphaGamma),
                                  scaledExtremeTexture,
                                  kTextureOpacity);
}

void PluginEditor::advanceExtremeFade()
{
    if (extremeParam == nullptr)
        return;

    const float target = extremeParam->load() > 0.5f ? 1.0f : 0.0f;
    if (juce::exactlyEqual(extremePhase, target))
        return;

    const float step = 1.0f / juce::jmax(1.0f, kExtremeFadeSeconds * 60.0f);
    extremePhase = target > extremePhase ? juce::jmin(target, extremePhase + step)
                                         : juce::jmax(target, extremePhase - step);

    // Quintic ease-in-out, matching the fold animation's curve.
    const float t = extremePhase;
    extremeMix = t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f);

    extremeSurface = 1.0f - kExtremeSurfaceDim * extremeMix;

    oscilloscope.setExtremeMix(extremeMix);
    oscilloscope.setTextureSurface(extremeSurface);
    repaint();   // only while the fade is in flight; settled states cost nothing
}

void PluginEditor::paint(juce::Graphics& g)
{
    // Black background
    g.fillAll(juce::Colours::black);

    rebuildScaledTextureIfNeeded();

    if (scaledTexture.isValid())
    {
        const int w = getWidth();
        const int texH = scaledTextureSize.getHeight();

        // Draws the base artwork, then the EXTREME crack layer over it at the
        // crossfade's current opacity. Both share a canvas and registration, so
        // the same geometry serves each; the scope paints its own slices on top
        // of its backdrop and is skipped here.
        auto drawLayers = [&] (int dx, int dy, int dw, int dh,
                               int sx, int sy, int sw, int sh)
        {
            g.setOpacity(kTextureOpacity * extremeSurface);
            g.drawImage(scaledTexture, dx, dy, dw, dh, sx, sy, sw, sh);

            if (extremeMix > 0.001f && scaledExtremeTexture.isValid())
            {
                g.setOpacity(kTextureOpacity * extremeSurface * extremeMix);
                g.drawImage(scaledExtremeTexture, dx, dy, dw, dh, sx, sy, sw, sh);
            }

            g.setOpacity(1.0f);
        };

        // Key off the fold state, not the measured height: a host (the standalone
        // included) can hand the editor a height a few pixels off the nominal
        // 564-per-960, and inferring the state from pixels flips the branch.
        if (settingsState.oscilloscopeEnabled)
        {
            // Expanded: the artwork maps straight onto the window it was drawn for.
            drawLayers(0, 0, w, getHeight(), 0, 0, w, texH);
        }
        else
        {
            // Collapsed (scope folded away): draw only the two metal bands, taken
            // from the rows they occupy when expanded, so they stay welded to the
            // title strip and the control row. The red glass band belongs to the
            // scope and is omitted along with it.
            const float s = w / 960.0f;
            const int titleH  = juce::roundToInt(50.0f * s);
            const int bottomH = juce::roundToInt(130.0f * s);

            drawLayers(0, 0, w, titleH, 0, 0, w, titleH);
            drawLayers(0, getHeight() - bottomH, w, bottomH,
                       0, texH - bottomH,        w, bottomH);
        }
    }

    // The neon frame is drawn in paintOverChildren(), not here — see below.
}

void PluginEditor::paintOverChildren(juce::Graphics& g)
{
    // Solid neon red frame, consistent width on all 4 sides.
    //
    // Drawn over the children rather than in paint(): several components reach
    // into the 1.5px border and would otherwise erase parts of it. The scope sits
    // at (int) 1.5f == 1, so it covered the left stroke's anti-aliased column for
    // its whole height, and the JUCE badge blanked the frame outright along the
    // bottom-right. Painting last makes the frame independent of child bounds.
    g.setColour(juce::Colour(0xFF, 0x00, 0x44));  // Fully opaque neon red
    g.drawRect(getLocalBounds().toFloat(), 1.5f);  // 1.5px solid frame

    // A profile drag over the window: dim it and say what a drop does.
    if (profileDragOver)
    {
        const float s = getWidth() / 960.0f;
        const auto area = getLocalBounds().toFloat();
        g.setColour(juce::Colours::black.withAlpha(0.6f));
        g.fillRect(area);
        g.setColour(juce::Colour(0xFF, 0x00, 0x44));
        g.drawRoundedRectangle(area.reduced(10.0f * s), 8.0f * s, 3.0f * s);
        g.setColour(juce::Colours::white);
        g.setFont(juce::Font(22.0f * s, juce::Font::bold));
        g.drawText("DROP TO LOAD PROFILE", area, juce::Justification::centred);
    }
}

bool PluginEditor::isInterestedInFileDrag(const juce::StringArray& files)
{
    for (const auto& path : files)
        if (ProfileLibrary::mayHoldProfiles(path))
            return true;
    return false;
}

void PluginEditor::fileDragEnter(const juce::StringArray&, int, int)
{
    profileDragOver = true;
    repaint();
}

void PluginEditor::fileDragExit(const juce::StringArray&)
{
    profileDragOver = false;
    repaint();
}

void PluginEditor::filesDropped(const juce::StringArray& files, int, int)
{
    profileDragOver = false;
    repaint();
    const auto profiles = ProfileLibrary::collectProfiles(files);
    if (profiles.isEmpty())
    {
        juce::AlertWindow::showAsync(juce::MessageBoxOptions()
                                         .withIconType(juce::MessageBoxIconType::WarningIcon)
                                         .withTitle("No profile loaded")
                                         .withMessage("Nothing dropped was a .nam profile.")
                                         .withButton("OK")
                                         .withAssociatedComponent(this),
                                     nullptr);
        return;
    }
    importAndLoadProfiles(profiles);
}

void PluginEditor::resized()
{
    // ========== PROPORTIONAL SCALING ==========
    // Base design is 960x564, scale everything proportionally to actual size
    const float s = getWidth() / 960.0f;
    auto S = [s](int v) -> int { return juce::roundToInt(v * s); };

    // ========== LAYOUT CONSTANTS (scaled) ==========
    const int titleHeight = S(50);
    const int bottomControlsHeight = S(130);
    const int margin = S(20);
    const float borderWidth = 1.5f * s;

    // ========== LOGO TITLE ==========
    logoTitle.setBounds(0, 0, getWidth(), titleHeight);

    // ========== VERSION LABEL (bottom left corner) ==========
    versionLabel.setBounds(margin, getHeight() - S(20), S(100), S(16));
    versionLabel.setFont(juce::Font(10.0f * s));

    // ========== OSCILLOSCOPE (below title, above controls, inset by border) ==========
    const int phaseH = S(16);
    const int scopeH = juce::jmax(0, getHeight() - titleHeight - bottomControlsHeight - phaseH);
    oscilloscope.setBounds((int)borderWidth, titleHeight,
                          getWidth() - (int)(borderWidth * 2), scopeH);
    xyMorphPad.setBounds(oscilloscope.getBounds());
    graphicEqOverlay.setBounds(oscilloscope.getBounds());
    phaseCorrelationMeter.setBounds((int)borderWidth, oscilloscope.getBottom(),
                                    getWidth() - (int)(borderWidth * 2), phaseH);

    const int labelHeight = S(20);

    // ========== TEXT SCALING ==========
    // Label fonts are otherwise only set in the constructor, against the fixed
    // 672/960 factor, so they kept that size while the layout scaled with the
    // window. At reduced scale the text outgrew its slot and JUCE ellipsed it
    // ("Peak Redu...", "Distortion A..."). Re-apply them here against s - the
    // same 0.7 factor keeps every font its current size at 100% - and allow a
    // horizontal squeeze so a slightly wide string compresses instead of losing
    // its tail.
    const float fontScale = (672.0f / 960.0f) * s;
    const juce::Font knobLabelFont(12.0f * fontScale, juce::Font::bold);
    const juce::Font subLabelFont (10.0f * fontScale, juce::Font::bold);

    for (auto* l : { &subGuardLabel, &inputGainLabel, &shapeLabel, &distMixLabel,
                     &distortionAmountLabel, &toneLabel, &waveshaperLabel, &outputGainLabel,
                     &lfoRateLabel, &lfoDepthLabel,
                     &compPeakReductionLabel, &compMakeupGainLabel })
    {
        l->setFont(knobLabelFont);
        l->setMinimumHorizontalScale(0.6f);
        // JUCE labels reserve a 5px border each side; under a 45px knob that is a
        // third of the slot spent on nothing, and it is what still clipped
        // "Peak Reduction" at reduced scale. The text is centred, so drop it.
        l->setBorderSize(juce::BorderSize<int>(0));
    }

    for (auto* l : { &lfoWaveformLabel, &lfoDestinationLabel,
                     &lfoBpmDivisionLabel, &compRatioLabel })
    {
        l->setFont(subLabelFont);
        l->setMinimumHorizontalScale(0.6f);
        l->setBorderSize(juce::BorderSize<int>(0));
    }

    // Combo boxes draw their own text through the look-and-feel, which cannot
    // see the layout scale on its own.
    comboBoxLookAndFeel.setUiScale(s);

    // Calculate available space for controls (overlaid on oscilloscope)
    auto bounds = getLocalBounds().reduced(margin);
    auto titleArea = bounds.removeFromTop(titleHeight);

    // ========== PRESET SELECTOR + RANDOMIZE + SETTINGS (TOP-LEFT) ==========
    const int presetSelectorWidth = S(150);
    const int presetSpacing = S(5);
    const int presetHeight = S(24);

    // Top row sits on the logo's centre line. logoTitle spans 0..titleHeight of the
    // *unreduced* editor, while titleArea comes from bounds.reduced(margin) and so
    // starts margin px lower - centring inside titleArea would drop the whole row
    // below the logo. Centre against the logo's band instead.
    const int presetY = (titleHeight - presetHeight) / 2;
    const int presetX = titleArea.getX();

    // Preset selector (Save/Delete are inside the dropdown)
    presetSelector.setBounds(presetX, presetY, presetSelectorWidth, presetHeight);

    // Randomize + Settings buttons - right after preset selector
    const int randomizeX = presetX + presetSelectorWidth + presetSpacing;
    const int randomizeButtonWidth = S(80);
    randomizeButton.setBounds(randomizeX, presetY, randomizeButtonWidth, presetHeight);

    const int settingsBtnSize = S(24);
    settingsButton.setBounds(randomizeX + randomizeButtonWidth + presetSpacing,
                             presetY, settingsBtnSize, settingsBtnSize);

    scopeButton.setBounds(settingsButton.getRight() + presetSpacing,
                          presetY, settingsBtnSize, settingsBtnSize);

    xyButton.setBounds(scopeButton.getRight() + presetSpacing,
                       presetY, settingsBtnSize, settingsBtnSize);

    eqButton.setBounds(xyButton.getRight() + presetSpacing,
                       presetY, settingsBtnSize, settingsBtnSize);



    // Global Mix slider - directly below preset selector
    const int mixLabelWidth = S(28);
    const int mixSliderY = presetY + presetHeight + S(2);
    const int mixSliderHeight = S(16);
    globalMixLabel.setBounds(presetX, mixSliderY, mixLabelWidth, mixSliderHeight);
    globalMixLabel.setFont(juce::Font(9.0f * s, juce::Font::bold));
    globalMixSlider.setBounds(presetX + mixLabelWidth, mixSliderY,
                              presetSelectorWidth - mixLabelWidth, mixSliderHeight);

    // Under Randomize: back, forward, Mutate, on the MIX slider's row.
    const int rollArrowWidth = S(20);
    rollBackButton.setBounds(randomizeX, mixSliderY, rollArrowWidth, mixSliderHeight);
    rollForwardButton.setBounds(rollBackButton.getRight() + S(2), mixSliderY, rollArrowWidth, mixSliderHeight);
    mutateButton.setBounds(rollForwardButton.getRight() + S(4), mixSliderY,
                           randomizeX + randomizeButtonWidth - rollForwardButton.getRight() - S(4) + S(16),
                           mixSliderHeight);

    // ========== LFO & COMPRESSION TABS (TOP-RIGHT) ==========
    const int tabHeaderHeight = S(25);
    const int tabChevronWidth = S(30);
    const int toggleSize = S(24);

    // Compression tab (far right)
    const int compTabTextWidth = S(120);
    const int compTabTotalWidth = compTabTextWidth + tabChevronWidth;
    const int compTabX = getWidth() - margin - compTabTotalWidth;
    compressionTabHeader.setBounds(compTabX, presetY, compTabTotalWidth, tabHeaderHeight);
    compressionTabHeader.setExpanded(isCompressionExpanded);

    // COMP Enable Toggle - to the left of compression tab
    compEnableToggle.setBounds(compTabX - toggleSize - S(4), presetY, toggleSize, toggleSize);
    compEnableLock.setBounds(compTabX - toggleSize - S(4) + toggleSize - S(12), presetY, S(12), S(12));

    // LFO tab (left of compression toggle)
    const int lfoTabTextWidth = S(50);
    const int lfoTabTotalWidth = lfoTabTextWidth + tabChevronWidth;
    const int lfoTabX = compTabX - toggleSize - S(4) - S(10) - lfoTabTotalWidth;
    lfoTabHeader.setBounds(lfoTabX, presetY, lfoTabTotalWidth, tabHeaderHeight);
    lfoTabHeader.setExpanded(isLFOExpanded);

    // LFO Enable Toggle - to the left of LFO tab
    lfoEnableToggle.setBounds(lfoTabX - toggleSize - S(4), presetY, toggleSize, toggleSize);

    // Mono indicator. Anchored to the right-hand group rather than following the
    // icon row: the icon row butts straight into the MONOLIT logo, and a fifth
    // button there is drawn underneath it. This sits in the gap between the logo
    // and the LFO toggle. The slot is laid out even while the button is hidden, so
    // nothing shuffles when a mono source is detected.
    monoButton.setBounds(lfoEnableToggle.getX() - presetSpacing - settingsBtnSize,
                         presetY, settingsBtnSize, settingsBtnSize);
    lfoEnableLock.setBounds(lfoTabX - toggleSize - S(4) + toggleSize - S(12), presetY, S(12), S(12));

    auto contentArea = bounds;

    // ========== EXPANDED LFO & COMPRESSION SECTIONS (RIGHT-ALIGNED BELOW TABS) ==========
    const int sKnob = S(45);  // Smaller knobs for sections
    const int sSpacing = S(6);
    const int expandedSectionHeight = sKnob + S(18); // knob + label
    const int actualWindowHeight = getHeight();

    // Panel contents hang below the tab headers: the original 8px gap plus a 5px
    // drop that lowers the knobs (and the labels/dropdowns that ride with them)
    // without touching the headers themselves.
    const int expandedY = presetY + presetHeight + S(8) + S(5);

    // Calculate section height for oscilloscope positioning
    const bool anyExpanded = isLFOExpanded || isCompressionExpanded;
    const int topSectionHeight = anyExpanded ? expandedSectionHeight : 0;
    contentArea.removeFromTop(topSectionHeight);

    // Dividing point between LFO and Compression areas (shifted right to prevent overlap)
    const int dividerX = (lfoTabX + lfoTabTotalWidth + compTabX - toggleSize - S(4)) / 2 + S(15);

    // Only layout LFO controls if expanded
    if (isLFOExpanded)
    {
        const int dropW = S(55);
        const int dropH = S(16);
        const int gap = S(8);

        const int lfoControlsWidth = sKnob + sSpacing + sKnob + sSpacing + dropW;
        int lx = dividerX - gap - lfoControlsWidth;

        lfoRateSlider.setBounds(lx, expandedY, sKnob, sKnob);
        lfoRateLabel.setBounds(lx, expandedY + sKnob, sKnob, S(13));
        lfoRateLock.setBounds(lx + sKnob - S(12) - S(2), expandedY + S(2), S(12), S(12));
        // Division dropdown overlaps the rate knob area when BPM sync is ON
        lfoBpmDivisionComboBox.setBounds(lx, expandedY + (sKnob - S(16)) / 2, sKnob, S(16));
        lfoBpmDivisionLabel.setBounds(lx, expandedY + sKnob, sKnob, S(13));
        // SYNC toggle button sits below the rate label row, always in the rate column
        lfoBpmSyncButton.setBounds(lx, expandedY + sKnob + S(13), sKnob, S(13));
        lx += sKnob + sSpacing;

        lfoDepthSlider.setBounds(lx, expandedY, sKnob, sKnob);
        lfoDepthLabel.setBounds(lx, expandedY + sKnob, sKnob, S(13));
        lfoDepthLock.setBounds(lx + sKnob - S(12) - S(2), expandedY + S(2), S(12), S(12));
        lfoInvertButton.setBounds(lx, expandedY + sKnob + S(13), sKnob, S(13));
        lx += sKnob + sSpacing;

        // Wave dropdown on top
        lfoWaveformComboBox.setBounds(lx, expandedY + S(2), dropW, dropH);
        lfoWaveformLabel.setBounds(lx, expandedY + S(2) + dropH, dropW, S(11));

        // Target dropdown directly below Wave
        lfoDestinationComboBox.setBounds(lx, expandedY + S(2) + dropH + S(12), dropW, dropH);
        lfoDestinationLabel.setBounds(lx, expandedY + S(2) + dropH + S(12) + dropH, dropW, S(11));
        lfoDestinationLock.setBounds(lx + dropW - S(10), expandedY + S(2) + dropH + S(12), S(10), S(10));
    }

    // Only layout compression controls if expanded
    if (isCompressionExpanded)
    {
        const int dropW = S(50);
        const int meterW = S(22);
        const int meterH = S(60);

        int cx = dividerX;

        compPeakReductionSlider.setBounds(cx, expandedY, sKnob, sKnob);
        compPeakReductionLabel.setBounds(cx, expandedY + sKnob, sKnob, S(13));
        compPeakReductionLock.setBounds(cx + sKnob - S(12) - S(2), expandedY + S(2), S(12), S(12));
        cx += sKnob + sSpacing;

        compMakeupGainSlider.setBounds(cx, expandedY, sKnob, sKnob);
        compMakeupGainLabel.setBounds(cx, expandedY + sKnob, sKnob, S(13));
        compMakeupGainLock.setBounds(cx + sKnob - S(12) - S(2), expandedY + S(2), S(12), S(12));
        cx += sKnob + sSpacing;

        compRatioComboBox.setBounds(cx, expandedY + S(10), dropW, S(16));
        compRatioLabel.setBounds(cx, expandedY + S(28), dropW, S(12));
        compRatioLock.setBounds(cx + dropW - S(12), expandedY + S(10), S(12), S(12));
        cx += dropW + sSpacing;

        gainReductionMeter.setBounds(cx, expandedY + S(2), meterW, meterH);
    }
    // ===========================================================

    // ========== SINGLE ROW LAYOUT AT BOTTOM ==========
    const int knobSize = S(67);
    const int controlSpacing = S(8);
    const int bottomMargin = S(20);
    const int rowY = actualWindowHeight - bottomMargin - knobSize - labelHeight - S(10) + 2;

    const int clipTypeColumnWidth = S(50);
    const int totalControlsWidth = knobSize * 8 + clipTypeColumnWidth + controlSpacing * 8;
    int currentX = (getWidth() - totalControlsWidth) / 2;

    const int lockSize = S(16);
    const int lockInset = S(5);

    // Sub Guard Knob
    subGuardSlider.setBounds(currentX, rowY, knobSize, knobSize);
    subGuardLabel.setBounds(currentX, rowY + knobSize + lockInset, knobSize, labelHeight);
    subGuardLock.setBounds(currentX + knobSize - lockSize - lockInset, rowY + lockInset, lockSize, lockSize);
    currentX += knobSize + controlSpacing;

    // Input Gain
    inputGainSlider.setBounds(currentX, rowY, knobSize, knobSize);
    inputGainLabel.setBounds(currentX, rowY + knobSize + lockInset, knobSize, labelHeight);
    inputGainLock.setBounds(currentX + knobSize - lockSize - lockInset, rowY + lockInset, lockSize, lockSize);
    currentX += knobSize + controlSpacing;

    // Shape (bipolar Bark <-> Scoop), or the legacy filter while it has the slot.
    shapeSlider.setBounds(currentX, rowY, knobSize, knobSize);
    shapeLabel.setBounds(currentX, rowY + knobSize + lockInset, knobSize, labelHeight);
    shapeLock.setBounds(currentX + knobSize - lockSize - lockInset, rowY + lockInset, lockSize, lockSize);
    // The legacy filter takes the same slot, its mode picker where the label is.
    legacyFilterSlider.setBounds(shapeSlider.getBounds());
    legacyFilterModeBox.setBounds(shapeLabel.getBounds());
    legacyFilterLock.setBounds(shapeLock.getBounds());
    currentX += knobSize + controlSpacing;

    // Blend (distMix)
    distMixSlider.setBounds(currentX, rowY, knobSize, knobSize);
    distMixLabel.setBounds(currentX, rowY + knobSize + lockInset, knobSize, labelHeight);
    distMixLock.setBounds(currentX + knobSize - lockSize - lockInset, rowY + lockInset, lockSize, lockSize);
    currentX += knobSize + controlSpacing;

    // Distortion Amount
    distortionAmountSlider.setBounds(currentX, rowY, knobSize, knobSize);
    distortionAmountLabel.setBounds(currentX, rowY + knobSize + lockInset, knobSize, labelHeight);
    distortionAmountLock.setBounds(currentX + knobSize - lockSize - lockInset, rowY + lockInset, lockSize, lockSize);
    currentX += knobSize + controlSpacing;

    // Clip-type column: clip type, EXTREME, BOOST and PROFILE as four matching
    // pills the full column wide, the stack on the knobs either side (3 px below
    // their centre, set by eye). The CLIP / NAM switch takes the label slot. The profile
    // arrows sit over PROFILE's ends, not in the gaps beside it, where the left
    // one ran into the Distortion Amount label.
    const int pillH = S(14);
    const int pillGap = S(3);
    int pillY = rowY + (knobSize - (pillH * 4 + pillGap * 3)) / 2 + S(3);
    for (auto* pill : std::initializer_list<juce::Component*> { &clipTypeComboBox, &extremeButton,
                                                               &cleanBoostButton, &profileButton })
    {
        pill->setBounds(currentX, pillY, clipTypeColumnWidth, pillH);
        pillY += pillH + pillGap;
    }
    clipTypeLabel.setBounds(currentX, rowY + knobSize + lockInset, clipTypeColumnWidth, labelHeight);
    profileEngineSwitch.setBounds(clipTypeLabel.getBounds());
    clipTypeLock.setBounds(clipTypeComboBox.getRight() - S(4) - S(12),
                           clipTypeComboBox.getY() + (pillH - S(12)) / 2, S(12), S(12));
    const int arrowW = ClipColumnLookAndFeel::endZoneWidth(pillH);
    profilePrevButton.setBounds(profileButton.getBounds().withWidth(arrowW));
    profileNextButton.setBounds(profileButton.getBounds().withLeft(profileButton.getRight() - arrowW));
    layoutProfileCard();
    currentX += clipTypeColumnWidth + controlSpacing;

    // Tone
    toneSlider.setBounds(currentX, rowY, knobSize, knobSize);
    toneLabel.setBounds(currentX, rowY + knobSize + lockInset, knobSize, labelHeight);
    currentX += knobSize + controlSpacing;

    // Harmonics (waveshaperMix)
    waveshaperSlider.setBounds(currentX, rowY, knobSize, knobSize);
    waveshaperLabel.setBounds(currentX, rowY + knobSize + lockInset, knobSize, labelHeight);
    currentX += knobSize + controlSpacing;

    // Output Gain
    outputGainSlider.setBounds(currentX, rowY, knobSize, knobSize);
    outputGainLabel.setBounds(currentX, rowY + knobSize + lockInset, knobSize, labelHeight);
    outputGainLock.setBounds(currentX + knobSize - lockSize - lockInset, rowY + lockInset, lockSize, lockSize);

    // Expansion backdrop (compact mode only)
    updateExpansionBackdrop();

    // Settings overlay covers entire editor
    if (settingsOverlay)
        settingsOverlay->setBounds(getLocalBounds());

    // First-run notice also covers the entire editor
    if (firstRunNotice)
        firstRunNotice->setBounds(getLocalBounds());
}

bool PluginEditor::isParameterLocked(const juce::String& paramID) const
{
    auto it = parameterLocks.find(paramID);
    return (it != parameterLocks.end()) ? it->second : false;
}

void PluginEditor::toggleParameterLock(const juce::String& paramID)
{
    parameterLocks[paramID] = !parameterLocks[paramID];
    updateLockIcons();
}

void PluginEditor::updateLockIcons()
{
    inputGainLock.setLocked(isParameterLocked("inputGain"));
    outputGainLock.setLocked(isParameterLocked("outputGain"));
    distortionAmountLock.setLocked(isParameterLocked("distortionAmount"));
    shapeLock.setLocked(isParameterLocked("shape"));
    legacyFilterLock.setLocked(isParameterLocked("highPassFreq"));
    distMixLock.setLocked(isParameterLocked("distMix"));
    lfoRateLock.setLocked(isParameterLocked("lfoRate"));
    lfoDepthLock.setLocked(isParameterLocked("lfoDepth"));
    lfoEnableLock.setLocked(isParameterLocked("lfoEnabled"));
    lfoDestinationLock.setLocked(isParameterLocked("lfoDestination"));
    compPeakReductionLock.setLocked(isParameterLocked("compPeakReduction"));
    compMakeupGainLock.setLocked(isParameterLocked("compMakeupGain"));
    subGuardLock.setLocked(isParameterLocked("subGuardFreq"));
    clipTypeLock.setLocked(isParameterLocked("clipType"));
    compRatioLock.setLocked(isParameterLocked("compRatio"));
    compEnableLock.setLocked(isParameterLocked("compEnabled"));
}

void PluginEditor::setupKnobRightClick(juce::Component& component, const juce::String& paramID)
{
    component.setMouseCursor(juce::MouseCursor::PointingHandCursor);
    component.addMouseListener(this, false);

    // Store parameter ID in component properties for later retrieval
    component.getProperties().set("paramID", paramID);
}

void PluginEditor::mouseUp(const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
    {
        // Check if the event came from a component with a paramID property
        if (auto* comp = e.eventComponent)
        {
            if (comp->getProperties().contains("paramID"))
            {
                juce::String paramID = comp->getProperties()["paramID"].toString();
                toggleParameterLock(paramID);
                e.eventComponent->repaint();
            }
        }
    }
}

void PluginEditor::updateCompressionVisibility()
{
    const bool visible = isCompressionExpanded;

    // 2 knobs + labels
    compPeakReductionSlider.setVisible(visible);
    compPeakReductionLabel.setVisible(visible);
    compMakeupGainSlider.setVisible(visible);
    compMakeupGainLabel.setVisible(visible);

    // Dropdown, meter
    compRatioComboBox.setVisible(visible);
    compRatioLabel.setVisible(visible);
    gainReductionMeter.setVisible(visible);

    // Lock icons (toggle + lock always visible, handled separately)
    compPeakReductionLock.setVisible(visible);
    compMakeupGainLock.setVisible(visible);
    compRatioLock.setVisible(visible);
}

void PluginEditor::updateLFOVisibility()
{
    static const juce::StringArray kDivNames {
        "1/1", "1/2", "1/4", "1/8", "1/16", "1/32", "1/4T", "1/8T", "1/16T"
    };

    const bool visible = isLFOExpanded;
    const bool bpmSync = visible &&
        audioProcessor.parameters.getParameter("lfoBpmSync")->getValue() > 0.5f;

    // Rate knob always shown when expanded; division combo retired — knob controls it when sync is on.
    lfoRateSlider.setVisible(visible);
    lfoRateLabel.setVisible(visible);
    lfoBpmDivisionComboBox.setVisible(false);
    lfoBpmDivisionLabel.setVisible(false);

    // Swap attachment: division index (0-8, step 1) when sync on; Hz rate when sync off.
    lfoRateAttachment.reset();
    if (bpmSync)
    {
        lfoRateAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
            audioProcessor.parameters, "lfoBpmDivision", lfoRateSlider);
        lfoRateSlider.textFromValueFunction = [](double v) {
            return kDivNames[juce::jlimit(0, 8, (int)std::round(v))];
        };
        lfoRateSlider.onValueChange = [this, &kDivNames = kDivNames]() {
            const int idx = juce::jlimit(0, 8, (int)std::round(lfoRateSlider.getValue()));
            lfoRateLabel.setText(kDivNames[idx], juce::dontSendNotification);
        };
        // Show current division immediately
        const int idx = juce::jlimit(0, 8, (int)std::round(lfoRateSlider.getValue()));
        lfoRateLabel.setText(kDivNames[idx], juce::dontSendNotification);
    }
    else
    {
        lfoRateAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
            audioProcessor.parameters, "lfoRate", lfoRateSlider);
        lfoRateSlider.textFromValueFunction = [](double value) {
            return juce::String(static_cast<int>(value));
        };
        lfoRateSlider.onValueChange = nullptr;
        lfoRateLabel.setText("Rate", juce::dontSendNotification);
    }
    lfoRateSlider.updateText();

    lfoDepthSlider.setVisible(visible);
    lfoDepthLabel.setVisible(visible);
    lfoInvertButton.setVisible(visible);

    lfoWaveformComboBox.setVisible(visible);
    lfoWaveformLabel.setVisible(visible);
    lfoDestinationComboBox.setVisible(visible);
    lfoDestinationLabel.setVisible(visible);
    lfoDestinationLock.setVisible(visible);

    lfoBpmSyncButton.setVisible(visible);

    lfoRateLock.setVisible(visible && !bpmSync);
    lfoDepthLock.setVisible(visible);
}

void PluginEditor::updateModulationHighlight()
{
    const bool lfoEnabled = audioProcessor.parameters.getParameter("lfoEnabled")->getValue() > 0.5f;
    const float lfoDepth = audioProcessor.parameters.getParameter("lfoDepth")->getValue();
    const float lfoRate = audioProcessor.parameters.getParameter("lfoRate")->getValue();

    if (!lfoEnabled || lfoDepth < 0.01f)
    {
        // LFO disabled or no depth - reset all arcs
        distortionAmountSlider.setLFOArc(false, 0.0f, 0.0f);
        toneSlider.setLFOArc(false, 0.0f, 0.0f);
        shapeSlider.setLFOArc(false, 0.0f, 0.0f);
        legacyFilterSlider.setLFOArc(false, 0.0f, 0.0f);
        distMixSlider.setLFOArc(false, 0.0f, 0.0f);
        outputGainSlider.setLFOArc(false, 0.0f, 0.0f);
        return;
    }

    // Get current destination
    const int destination = static_cast<int>(
        audioProcessor.parameters.getParameter("lfoDestination")->getValue() * 4.0f + 0.5f);

    // Read LFO phase directly from audio thread
    // With 60Hz timer and 10Hz max rate, we get at least 6 frames per cycle — smooth enough
    auto* rateParam = audioProcessor.parameters.getParameter("lfoRate");
    float lfoRateHz = rateParam->convertFrom0to1(lfoRate);

    float lfoPhase;
    if (lfoRateHz < 0.01f)
        lfoPhase = 0.25f;  // Static arc at max positive swing
    else
        lfoPhase = audioProcessor.lfoPhaseForUI.load(std::memory_order_relaxed);

    const bool lfoInverted = audioProcessor.parameters.getParameter("lfoInvert")->getValue() > 0.5f;
    const float depthNorm = lfoInverted ? -lfoDepth : lfoDepth;

    // Set arc on the targeted knob, clear others
    distortionAmountSlider.setLFOArc(destination == 0, lfoPhase, depthNorm);
    toneSlider.setLFOArc(destination == 1, lfoPhase, depthNorm);
    // Shape's LFO swings ±SHAPE_LFO_RANGE of a 200-wide range, not the full knob.
    constexpr float shapeArcScale = DSPConstants::SHAPE_LFO_RANGE
                                  / (DSPConstants::SHAPE_MAX - DSPConstants::SHAPE_MIN);
    shapeSlider.setLFOArc(destination == 2, lfoPhase, depthNorm * shapeArcScale);
    // The legacy cutoff swings ±1.5 of the knob's ~10 octaves (approximate: the skew
    // is not exactly logarithmic).
    legacyFilterSlider.setLFOArc(destination == 2, lfoPhase, depthNorm * 0.15f);
    distMixSlider.setLFOArc(destination == 3, lfoPhase, depthNorm);
    outputGainSlider.setLFOArc(destination == 4, lfoPhase, depthNorm);
}

void PluginEditor::updateInputStageControls()
{
    // Settings > Legacy Filter, a session, a preset or automation can flip the switch;
    // the slot follows it. Shape is what the constructor left showing.
    const bool legacy = legacyFilterSwitch->load() > 0.5f;
    if (legacy == showingLegacyFilter)
        return;
    showingLegacyFilter = legacy;

    shapeSlider.setVisible(! legacy);
    shapeLabel.setVisible(! legacy);
    shapeLock.setVisible(! legacy);
    legacyFilterSlider.setVisible(legacy);
    legacyFilterModeBox.setVisible(legacy);
    legacyFilterLock.setVisible(legacy);

    // LFO destination 2 sweeps whatever has the knob; name it after that. Re-selecting
    // the same id refreshes the shown text without touching the parameter.
    lfoDestinationComboBox.changeItemText(3, legacy ? "Filter" : "Shape");
    lfoDestinationComboBox.setSelectedId(lfoDestinationComboBox.getSelectedId(), juce::dontSendNotification);
}

void PluginEditor::timerCallback()
{
    // Fold animation runs on its own dedicated 60Hz timer (foldAnimTimer)
    // so the editor's 60Hz UI tick does not gate its frame rate.

    // Update LFO modulation indicator
    updateModulationHighlight();

    updateInputStageControls();

    // Advance the EXTREME crack crossfade (self-limiting: repaints only while the
    // fade is actually moving).
    advanceExtremeFade();

    updateMonoIndicator();
    updateProfileIndicator();
    advanceProfileCard();
    rememberLastProfile();
}

void PluginEditor::showProfileMenu()
{
    const auto status = audioProcessor.getProfileStatus();
    const bool loaded = status.name.isNotEmpty();
    const auto library = audioProcessor.getProfileLibrary();

    juce::PopupMenu menu;
    if (loaded)
    {
        const auto folder = status.loadedPath.isNotEmpty() ? juce::File(status.loadedPath).getParentDirectory().getFileName()
                                                            : juce::String();
        menu.addSectionHeader("Profile: " + ProfileLibrary::displayName(status.name, folder));
        menu.addSeparator();
    }
    else if (status.loading)
    {
        menu.addItem("Loading " + juce::File(status.path).getFileName() + "...", false, false, nullptr);
        menu.addSeparator();
    }
    if (status.error.isNotEmpty())
    {
        // A menu is as wide as its widest line, so a full path stretched it across
        // the screen: name the file as the browser does and cap the length.
        auto error = status.path.isNotEmpty()
                         ? status.error.replace(juce::File(status.path).getFullPathName(),
                                                library.displayPath(juce::File(status.path)))
                         : status.error;
        constexpr int maxErrorChars = 70;
        if (error.length() > maxErrorChars)
            error = error.substring(0, maxErrorChars - 3).trimEnd() + "...";
        menu.addItem(error, false, false, nullptr);
        menu.addSeparator();
    }

    const bool offerSearch = shouldOfferProfileSearch();
    if (offerSearch)
    {
        menu.addSectionHeader("Already have NAM profiles?");
        menu.addItem("Find them on this computer...", [this]() { showProfileSearch(false); });
        menu.addSeparator();
    }

    menu.addItem("Load profile...", [this]()
    {
        const auto startDir = profileImportFolder.isDirectory()
                                ? profileImportFolder
                                : juce::File::getSpecialLocation(juce::File::userHomeDirectory);
        profileChooser = std::make_unique<juce::FileChooser>("Load NAM profiles", startDir, "*.nam");
        profileChooser->launchAsync(juce::FileBrowserComponent::openMode
                                        | juce::FileBrowserComponent::canSelectFiles
                                        | juce::FileBrowserComponent::canSelectMultipleItems,
            [this](const juce::FileChooser& chooser) { importAndLoadProfiles(chooser.getResults()); });
    });
    menu.addItem("Get more profiles at TONE3000 (free)...", [] { ProfileLibrary::openMoreProfilesPage(); });

    // The library, then each linked folder, in the order the arrows step through them.
    // Each source nests by folder (ProfileLibrary::menuTree) with tidied names; a
    // folder holding the playing profile is ticked, so it can be found.
    const auto files = library.list();
    const auto linkedFolders = library.effectiveLinkedFolders();
    struct Source
    {
        juce::Array<juce::File> files;
        juce::StringArray paths;   // relative to the source's root
    };
    std::vector<Source> sources((size_t) linkedFolders.size() + 1);   // [0] the library, then each folder
    for (const auto& file : files)
    {
        const int source = library.sourceOf(file);
        const auto& base = source >= 0 ? linkedFolders[source] : library.getRoot();
        auto& into = sources[(size_t) (source >= 0 ? source + 1 : 0)];
        into.files.add(file);
        into.paths.add(file.getRelativePathFrom(base).replaceCharacter('\\', '/'));
    }
    const auto current = status.path;
    std::function<bool(juce::PopupMenu&, const std::vector<ProfileLibrary::MenuNode>&, const Source&)> addNodes =
        [&](juce::PopupMenu& into, const std::vector<ProfileLibrary::MenuNode>& nodes, const Source& source)
    {
        bool holdsCurrent = false;
        for (const auto& node : nodes)
        {
            if (node.isFolder())
            {
                juce::PopupMenu sub;
                const bool ticked = addNodes(sub, node.children, source);
                into.addSubMenu(node.label, sub, true, nullptr, ticked);
                holdsCurrent = holdsCurrent || ticked;
                continue;
            }
            const auto file = source.files[node.index];
            const bool playing = file.getFullPathName() == current;
            into.addItem(node.label, true, playing, [this, file]() { loadLibraryProfile(file, 0); });
            holdsCurrent = holdsCurrent || playing;
        }
        return holdsCurrent;
    };
    // A source whose profiles all sit in one folder (the factory set) shows that
    // folder as a header rather than one more submenu to open.
    const auto fillSource = [&](juce::PopupMenu& into, const Source& source)
    {
        const auto tree = ProfileLibrary::menuTree(source.paths);
        if (tree.size() == 1 && tree.front().isFolder())
        {
            into.addSectionHeader(tree.front().label);
            addNodes(into, tree.front().children, source);
        }
        else
            addNodes(into, tree, source);
    };
    juce::PopupMenu libraryMenu;
    fillSource(libraryMenu, sources[0]);
    juce::OwnedArray<juce::PopupMenu> folderMenus;
    for (int i = 0; i < linkedFolders.size(); ++i)
    {
        folderMenus.add(new juce::PopupMenu());
        fillSource(*folderMenus.getLast(), sources[(size_t) i + 1]);
    }
    if (libraryMenu.getNumItems() == 0)
    {
        libraryMenu.addItem("Empty: profiles you load are added here", false, false, nullptr);
        libraryMenu.addItem("Get profiles at TONE3000 (free)...", [] { ProfileLibrary::openMoreProfilesPage(); });
    }
    menu.addSubMenu("Library", libraryMenu, true, nullptr, sources[0].files.contains(juce::File(current)));
    // A folder whose profiles are all copies of ones listed above lists nothing;
    // say so instead of calling it empty. Counted only when a folder needs it.
    std::vector<int> hiddenCopies;
    bool hiddenCounted = false;
    for (int i = 0; i < linkedFolders.size(); ++i)
    {
        const auto folder = linkedFolders[i];
        auto& sub = *folderMenus[i];
        if (sub.getNumItems() == 0)
        {
            juce::String label = "Folder not found";
            if (folder.isDirectory())
            {
                if (! hiddenCounted)
                {
                    hiddenCopies = library.copiesHiddenPerLinkedFolder();
                    hiddenCounted = true;
                }
                const int copies = (size_t) i < hiddenCopies.size() ? hiddenCopies[(size_t) i] : 0;
                label = copies == 0 ? juce::String("No profiles here")
                      : copies == 1 ? juce::String("Its profile is already listed above")
                                    : "All " + juce::String(copies) + " already listed above";
            }
            sub.addItem(label, false, false, nullptr);
        }
        sub.addSeparator();
        sub.addItem("Show folder", folder.isDirectory(), false, [folder]() { folder.startAsProcess(); });
        sub.addItem("Remove from Sledge", [this, folder]() { unlinkProfileFolder(folder); });
        menu.addSubMenu(ProfileLibrary::folderLabel(folder), sub, true, nullptr,
                        sources[(size_t) i + 1].files.contains(juce::File(current)));
    }

    menu.addSeparator();
    menu.addItem("Add profile folder...", [this]()
    {
        profileChooser = std::make_unique<juce::FileChooser>("Add a folder of NAM profiles",
                                                             juce::File::getSpecialLocation(juce::File::userHomeDirectory));
        profileChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
            [this](const juce::FileChooser& chooser)
            {
                if (chooser.getResult().isDirectory())
                    linkProfileFolders({ chooser.getResult() });
            });
    });
    if (! offerSearch)
        menu.addItem("Find profiles on this computer...", [this]() { showProfileSearch(false); });
    menu.addItem("Show library folder", [library]()
    {
        const auto root = library.getRoot();
        if (root.createDirectory().wasOk())
            root.startAsProcess();
    });

    menu.addSeparator();
    menu.addItem("Clear profile", loaded || status.path.isNotEmpty(), false,
                 [this]() { audioProcessor.clearProfile(); });

    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&profileButton));
}

void PluginEditor::importAndLoadProfiles(const juce::Array<juce::File>& files)
{
    for (const auto& file : files)
        if (file.existsAsFile())
            profileImportFolder = file.getParentDirectory();
    if (profileImportFolder.isDirectory())
        writeSettingsAttribute("profileImportFolder", profileImportFolder.getFullPathName());

    // Files that aren't usable profiles stay out of the library, and anything that
    // didn't go in cleanly is reported rather than dropped.
    const auto result = audioProcessor.getProfileLibrary().importAll(files, [](const juce::File& file)
    {
        juce::String error;
        return NamProfile::check(file, error) ? juce::String() : error;
    });
    if (! result.loadable.isEmpty())
        loadLibraryProfile(result.loadable.getFirst(), 0);
    if (! result.problems.isEmpty() || ! result.alreadyThere.isEmpty())
    {
        const bool noneLoaded = result.loadable.isEmpty();
        juce::StringArray lines(result.problems);
        lines.addArray(result.alreadyThere);
        juce::AlertWindow::showAsync(juce::MessageBoxOptions()
                                         .withIconType(result.problems.isEmpty() ? juce::MessageBoxIconType::InfoIcon
                                                                                 : juce::MessageBoxIconType::WarningIcon)
                                         .withTitle(noneLoaded                  ? "No profile loaded"
                                                    : ! result.problems.isEmpty() ? "Some profiles were not imported"
                                                                                  : "Already in your library")
                                         .withMessage(lines.joinIntoString("\n"))
                                         .withButton("OK")
                                         .withAssociatedComponent(this),
                                     nullptr);
    }
}

void PluginEditor::linkProfileFolders(const juce::Array<juce::File>& folders)
{
    // A folder whose profiles are all already listed (a copy of the factory set,
    // a download already imported) would only add an empty-looking submenu, so it
    // is not linked; each one skipped is named. Folders are judged one after
    // another, so two that hold the same profiles link only the first.
    const auto root = audioProcessor.getProfileLibrary().getRoot();
    auto linked = audioProcessor.getLinkedProfileFolders();
    juce::StringArray skipped;
    for (const auto& folder : folders)
    {
        const auto preview = ProfileLibrary(root, linked).previewLink(folder);
        const auto name = ProfileLibrary::folderLabel(folder);
        if (preview.worthLinking())
            linked.add(folder);
        else if (preview.covered)
            skipped.add(name + " is already in Sledge.");
        else
            skipped.add(preview.profiles == 1 ? "The profile in " + name + " is already in Sledge."
                                              : "All " + juce::String(preview.profiles) + " profiles in " + name
                                                    + " are already in Sledge.");
    }
    if (linked != audioProcessor.getLinkedProfileFolders())
    {
        writeSettingsAttribute("profileFolders", ProfileLibrary::formatFolderList(linked));
        audioProcessor.setLinkedProfileFolders(linked);
    }
    if (! skipped.isEmpty())
        juce::AlertWindow::showAsync(juce::MessageBoxOptions()
                                         .withIconType(juce::MessageBoxIconType::InfoIcon)
                                         .withTitle(skipped.size() == folders.size() ? "Nothing new to add"
                                                                                     : "Some folders not added")
                                         .withMessage(skipped.joinIntoString("\n"))
                                         .withButton("OK")
                                         .withAssociatedComponent(this),
                                     nullptr);
}

void PluginEditor::unlinkProfileFolder(const juce::File& folder)
{
    auto linked = audioProcessor.getLinkedProfileFolders();
    linked.removeAllInstancesOf(folder);
    writeSettingsAttribute("profileFolders", ProfileLibrary::formatFolderList(linked));
    audioProcessor.setLinkedProfileFolders(linked);
}

void PluginEditor::showProfileSearch(bool withIntro)
{
    if (profileSearchDialog != nullptr)
    {
        profileSearchDialog->toFront(true);
        return;
    }
    writeSettingsAttribute("profileSearchOffered", "1");   // the menu stops offering it
    juce::Component::SafePointer<PluginEditor> safe(this);
    const auto library = audioProcessor.getProfileLibrary();
    auto* content = new ProfileSearchContent(library.computerSearchOptions(), withIntro,
        [safe](const juce::Array<juce::File>& folders)
        {
            if (safe != nullptr)
                safe->linkProfileFolders(folders);
        },
        // On the search thread, with its own copy of the library: offer only
        // folders that would add a profile, as linking itself demands.
        [library](const juce::File& folder) { return library.previewLink(folder).worthLinking(); });
    juce::DialogWindow::LaunchOptions opts;
    opts.content.setOwned(content);
    opts.dialogTitle = "Find NAM profiles";
    opts.dialogBackgroundColour = juce::Colour(0xFF111111);
    opts.escapeKeyTriggersCloseButton = true;
    opts.useNativeTitleBar = false;
    opts.resizable = false;
    opts.componentToCentreAround = this;
    if (auto* dw = opts.launchAsync())
    {
        profileSearchDialog = dw;
        dw->toFront(true);
    }
}

bool PluginEditor::shouldOfferProfileSearch() const
{
    if (! audioProcessor.getLinkedProfileFolders().isEmpty())
        return false;
    const auto xml = juce::parseXML(getSettingsFile());
    return xml == nullptr || ! xml->getBoolAttribute("profileSearchOffered", false);
}

void PluginEditor::loadLibraryProfile(const juce::File& file, int direction,
                                      ProfileLibrary::Position position)
{
    const auto status = audioProcessor.getProfileStatus();
    // Already loaded or on its way (a one-profile library, a repeated pick): just
    // say so, rather than loading it again. Not while an error shows: then a click
    // retries the file that failed, or reloads the one still playing, which clears it.
    const bool held = status.error.isEmpty() && file.getFullPathName() == status.currentPath();
    if (! held)
        audioProcessor.loadProfileAsync(file);
    pendingLastProfile = file;
    showProfileCard(file, direction, position);
}

void PluginEditor::rememberLastProfile()
{
    if (pendingLastProfile == juce::File())
        return;
    const auto status = audioProcessor.getProfileStatus();
    if (status.loading && status.path == pendingLastProfile.getFullPathName())
        return;   // still on its way
    // Loaded: new instances start with it. Failed (the old profile plays on), or
    // replaced by a session or a clear meanwhile: nothing to remember.
    if (status.loadedPath == pendingLastProfile.getFullPathName())
        writeSettingsAttribute("lastProfile", status.loadedPath);
    pendingLastProfile = juce::File();
}

void PluginEditor::writeSettingsAttribute(const juce::String& name, const juce::String& value)
{
    auto root = getDataRoot();
    if (! root.isDirectory())
        root.createDirectory();
    const auto file = getSettingsFile();
    auto xml = juce::parseXML(file);
    if (xml == nullptr || ! xml->hasTagName("Settings"))
        xml = std::make_unique<juce::XmlElement>("Settings");
    xml->setAttribute(name, value);
    xml->writeTo(file);
}

void PluginEditor::stepProfile(int delta)
{
    const auto status = audioProcessor.getProfileStatus();
    const juce::File current = status.path.isNotEmpty() ? juce::File(status.path) : juce::File();
    ProfileLibrary::Position position;
    const auto next = audioProcessor.getProfileLibrary().step(current, delta, &position);
    if (next == juce::File())
    {
        showProfileCard({}, delta);
        return;
    }
    loadLibraryProfile(next, delta, position);
}

void PluginEditor::showProfileCard(const juce::File& file, int direction, ProfileLibrary::Position position)
{
    ProfileCard::Content content;
    if (file == juce::File())
    {
        content.name = "Library empty";
        content.detail = "Load profiles from the PROFILE menu";
    }
    else
    {
        const auto library = audioProcessor.getProfileLibrary();
        const auto parent = file.getParentDirectory().getFileName();
        content.name = ProfileLibrary::displayName(file.getFileName(), parent);
        // Callers that have just read the library pass the position; others look it up.
        if (position.index < 0)
            position = library.positionOf(file);
        if (position.index >= 0)
        {
            content.detail = juce::String(position.index + 1) + " / " + juce::String(position.count);
            // The folder it sits in (the menu's last step), not the whole path, which
            // ran past the card ("Factory/viciousaudio/Von Werlhof XXX 808").
            const auto path = library.displayPath(file);
            if (path.containsChar('/'))
                content.detail = path.upToLastOccurrenceOf("/", false, false).fromLastOccurrenceOf("/", false, false)
                               + "  |  " + content.detail;
        }
    }
    profileCardFile = file;
    layoutProfileCard();
    profileCard.show(content, direction, juce::Time::getMillisecondCounterHiRes() * 0.001);
    advanceProfileCard();
}

void PluginEditor::layoutProfileCard()
{
    const float s = getWidth() / 960.0f;
    auto S = [s](int v) -> int { return juce::roundToInt(v * s); };

    // Over the scope while it shows; folded away, a bubble above the pill.
    if (oscilloscope.isVisible() && oscilloscope.getHeight() >= S(100))
    {
        const auto scope = oscilloscope.getBounds();
        const auto card = juce::Rectangle<int>(juce::jmin(S(360), scope.getWidth() - S(40)), S(74))
                              .withCentre(scope.getCentre());
        profileCard.setGeometry(card, S(36), false, 0, s);
    }
    else
    {
        const auto pill = profileButton.getBounds();
        const int w = S(230), h = S(50);
        auto card = juce::Rectangle<int>(pill.getCentreX() - w / 2, pill.getY() - S(10) - h, w, h);
        card = card.constrainedWithin(getLocalBounds().reduced(S(4)));
        profileCard.setGeometry(card, S(24), true, pill.getCentreX(), s);
    }
}

void PluginEditor::advanceProfileCard()
{
    const double now = juce::Time::getMillisecondCounterHiRes() * 0.001;
    if (profileCard.isVisible() && profileCardFile != juce::File())
    {
        // The status line follows the load of the profile the card names, and the
        // card stays up until that load is done.
        const auto status = audioProcessor.getProfileStatus();
        if (status.path == profileCardFile.getFullPathName())
        {
            if (status.loading)
                profileCard.keepAlive(now);
            profileCard.setStatus(status.loading ? "Loading..." : status.error,
                                  ! status.loading && status.error.isNotEmpty(), now);
        }
    }
    profileCard.tick(now);
}

void PluginEditor::updateProfileIndicator()
{
    const auto status = audioProcessor.getProfileStatus();
    const bool loaded = status.name.isNotEmpty();
    const bool available = loaded || status.loading;
    // The CLIP / NAM switch: a loaded profile plays only while it is on NAM.
    const bool plays = loaded && audioProcessor.isProfileEnabled();
    const bool switchOnNam = available && audioProcessor.isProfileEnabled();
    const bool needsAttention = status.error.isNotEmpty();

    const juce::String state = juce::String(int(plays)) + "|" + juce::String(int(needsAttention))
                             + "|" + juce::String(int(switchOnNam)) + "|" + juce::String(int(available));
    if (state == shownProfileState)
        return;
    shownProfileState = state;

    // The pill always reads PROFILE and lights up while a loaded profile is the
    // one playing; the card names it.
    const auto accent = needsAttention ? juce::Colour(0xFFFFAA00) : juce::Colour(0xFFFF0044);
    profileButton.setColour(juce::TextButton::buttonOnColourId, accent);
    profileButton.setColour(juce::TextButton::textColourOffId, accent);
    profileButton.setToggleState(plays, juce::dontSendNotification);
    profilePrevButton.repaint();   // the arrows take the pill's ink
    profileNextButton.repaint();
    profileEngineSwitch.setState(switchOnNam, available, accent);

    // The profile replaces the clip type, so the clip-type controls step back.
    clipTypeComboBox.setEnabled(! plays);
    clipTypeComboBox.setAlpha(plays ? 0.4f : 1.0f);
}

void PluginEditor::updateMonoIndicator()
{
    auto* param = audioProcessor.parameters.getRawParameterValue("monoInput");
    const bool on = param != nullptr && param->load() > 0.5f;
    const bool detected = audioProcessor.monoSourceDetected.load(std::memory_order_relaxed);

    const bool wantsAttention = detected && ! on;
    monoButton.setState(on, wantsAttention);

    if (wantsAttention)
    {
        // ~1.1s cycle on the 60Hz tick. Triangle rather than a sine so the bright
        // point is brief and the icon reads as blinking for attention.
        monoPulsePhase += 1.0f / 66.0f;
        if (monoPulsePhase >= 1.0f)
            monoPulsePhase -= 1.0f;
        monoButton.setPulsePhase(1.0f - std::abs(monoPulsePhase * 2.0f - 1.0f));
    }
    else
    {
        monoPulsePhase = 0.0f;
    }
}

void PluginEditor::morphDistortionParameters(float x, float y)
{
    // Helper lambda to set parameters (respecting locks)
    auto setParam = [this](const juce::String& paramID, float value)
    {
        if (isParameterLocked(paramID)) return;  // Respect locks

        if (auto* param = audioProcessor.parameters.getParameter(paramID))
        {
            param->setValueNotifyingHost(param->convertTo0to1(value));
        }
    };

    // Morph formulas based on XY position
    // X = distortion intensity/character (left=subtle, right=aggressive)
    // Y = voicing via Shape (bottom=Bark, centre=Flat, top=Scoop)

    // Distortion Amount: X drives it heavily, Y adds slight boost
    // Range: 0-100
    setParam("distortionAmount", x * 80.0f + y * 20.0f);

    // Input Gain: X drives input harder (30-70 range for headroom)
    setParam("inputGain", 30.0f + x * 40.0f);

    // Shape: Y controls voicing (bottom = Bark, centre = Flat, top = Scoop)
    setParam("shape", -60.0f + y * 120.0f);

    // Blend (distMix): Both axes contribute (50-100%)
    setParam("distMix", 50.0f + x * 25.0f + y * 25.0f);

    // Harmonics (waveshaperMix): X is main driver (0-80%)
    setParam("waveshaperMix", x * 60.0f + y * 20.0f);

    // Output Gain: Compensate for increased distortion (70-30 inverse)
    setParam("outputGain", 70.0f - x * 30.0f - y * 10.0f);
}

void PluginEditor::setParameterPlain(const juce::String& id, float plainValue)
{
    if (auto* param = audioProcessor.parameters.getParameter(id))
    {
        const float normalised = param->convertTo0to1(plainValue);
        if (std::abs(param->getValue() - normalised) < 1.0e-6f)
            return;
        // A gesture per change, so hosts record a roll as automation cleanly.
        param->beginChangeGesture();
        param->setValueNotifyingHost(normalised);
        param->endChangeGesture();
    }
}

RandomizeHistory::Snapshot PluginEditor::captureRandomizeSnapshot() const
{
    RandomizeHistory::Snapshot snapshot;
    for (const auto& id : Randomizer::allIds())
        if (auto* param = audioProcessor.parameters.getParameter(id))
            snapshot.values[id] = param->getValue();
    // The profile heard (or on its way), never a file that failed to load: Randomize
    // picks a different one from it, and back / forward return to it.
    if (audioProcessor.isProfileEnabled())
        snapshot.profilePath = audioProcessor.getProfileStatus().currentPath();
    return snapshot;
}

void PluginEditor::applyRandomizeSnapshot(const RandomizeHistory::Snapshot& snapshot, int direction)
{
    // Locks hold here too: back / forward never move a locked control.
    for (const auto& [id, normalised] : snapshot.values)
    {
        if (isParameterLocked(Randomizer::lockKeyFor(id)))
            continue;
        if (auto* param = audioProcessor.parameters.getParameter(id))
            setParameterPlain(id, param->convertFrom0to1(normalised));
    }

    // The profile comes back only on the NAM engine, so history never flips engines.
    const auto now = captureRandomizeSnapshot();
    if (snapshot.profilePath.isNotEmpty() && now.profilePath.isNotEmpty()
        && snapshot.profilePath != now.profilePath && ! isParameterLocked("namProfile"))
    {
        const juce::File file(snapshot.profilePath);
        if (file.existsAsFile())
            loadLibraryProfile(file, direction);
    }
}

void PluginEditor::rollRandom(bool mutate)
{
    juce::Random random(juce::Time::currentTimeMillis());
    const auto before = captureRandomizeSnapshot();

    // The engine stays as it is; whichever one plays rolls. On NAM (a profile loaded or on
    // its way, switch on NAM) the hidden clip type stays put, and a full roll loads a
    // different profile from the library through the same path as the browser arrows,
    // so the card names it. Mutate never changes the profile.
    const bool onNam = before.profilePath.isNotEmpty();

    Randomizer::Options options;
    options.isLocked = [this](const juce::String& key) { return isParameterLocked(key); };
    options.legacySlot = showingLegacyFilter;
    options.rollClipType = ! onNam;

    auto targets = Randomizer::roll(random, options);
    if (mutate)
    {
        targets = Randomizer::mutate(targets, [this](const juce::String& id)
        {
            auto* param = audioProcessor.parameters.getParameter(id);
            return param != nullptr ? param->convertFrom0to1(param->getValue()) : 0.0f;
        }, random);
    }
    for (const auto& t : targets)
        setParameterPlain(t.id, t.value);

    auto after = captureRandomizeSnapshot();
    if (onNam && ! mutate && ! isParameterLocked("namProfile"))
    {
        ProfileLibrary::Position where;
        const auto pick = audioProcessor.getProfileLibrary().pickRandom(juce::File(before.profilePath), random, &where);
        if (pick != juce::File())   // an emptied library keeps what is loaded
        {
            loadLibraryProfile(pick, 1, where);
            after.profilePath = pick.getFullPathName();
        }
    }

    audioProcessor.getRandomizeHistory().record(before, after);
    updateRandomizeHistoryButtons();
}

void PluginEditor::stepRandomizeHistory(int delta)
{
    auto& history = audioProcessor.getRandomizeHistory();
    const auto current = captureRandomizeSnapshot();
    if (const auto* target = delta < 0 ? history.goBack(current) : history.goForward(current))
    {
        const auto restore = *target;   // copy: applying can't reach the history, but stay safe
        applyRandomizeSnapshot(restore, delta);
    }
    updateRandomizeHistoryButtons();
}

void PluginEditor::updateRandomizeHistoryButtons()
{
    const auto& history = audioProcessor.getRandomizeHistory();
    rollBackButton.setEnabled(history.canGoBack());
    rollForwardButton.setEnabled(history.canGoForward());
}

#if defined (DISTORTION_UI_SNAPSHOT) && DISTORTION_UI_SNAPSHOT
juce::File PluginEditor::dataRootOverride;

void PluginEditor::setDataRootOverride(const juce::File& dir)
{
    dataRootOverride = dir;
}

void PluginEditor::showProfileCardForSnapshot(int direction)
{
    const auto status = audioProcessor.getProfileStatus();
    if (status.path.isNotEmpty())
        showProfileCard(juce::File(status.path), direction);
    else
        stepProfile(direction);
}
#endif

juce::File PluginEditor::getDataRoot()
{
    // Single source of truth for the product folder: diag::productDir(). The
    // processor reads consent from diag::settingsFile() inside this same root,
    // so deriving the literals twice would let the two silently drift apart and
    // break consent persistence with nothing failing loudly.
    auto root = diag::productDir();

   #if defined (DISTORTION_UI_SNAPSHOT) && DISTORTION_UI_SNAPSHOT
    // Snapshot harness only; never set in a plugin build. getSettingsFile() hangs
    // off this same root, so redirecting here moves settings.xml with it.
    if (dataRootOverride != juce::File())
        root = dataRootOverride;
   #endif

    return root;
}

juce::File PluginEditor::getPresetDirectory()
{
    auto presetDir = getDataRoot().getChildFile("Presets");

    // Create directory if it doesn't exist
    if (!presetDir.exists())
        presetDir.createDirectory();

    return presetDir;
}

void PluginEditor::savePreset(const juce::String& presetName)
{
    // Create XML document
    juce::XmlElement preset("Preset");
    preset.setAttribute("name", presetName);

    // Save all parameter values
    auto state = audioProcessor.parameters.copyState();
    // Stamp the schema version so presets migrate the same way host state does.
    state.setProperty(PluginProcessor::stateVersionAttribute,
                      PluginProcessor::currentStateVersion, nullptr);
    // Presets don't carry a profile yet; drop any session path a preset loaded earlier left behind.
    state.removeProperty(PluginProcessor::profilePathAttribute, nullptr);
    state.removeProperty(PluginProcessor::profileFingerprintAttribute, nullptr);
    auto stateXml = state.createXml();
    if (stateXml != nullptr)
        preset.addChildElement(stateXml.release());

    // Save lock states
    auto* locksXml = new juce::XmlElement("ParameterLocks");
    for (const auto& pair : parameterLocks)
    {
        locksXml->setAttribute(pair.first, pair.second);
    }
    preset.addChildElement(locksXml);

    // Save to file
    auto presetFile = getPresetDirectory().getChildFile(presetName + ".xml");
    preset.writeTo(presetFile);
}

void PluginEditor::loadPreset(const juce::String& presetName)
{
    auto presetFile = getPresetDirectory().getChildFile(presetName + ".xml");

    if (presetFile.existsAsFile())
    {
        auto xml = juce::parseXML(presetFile);
        if (xml != nullptr)
        {
            // Load parameter values - first child is the parameter state
            auto* stateXml = xml->getFirstChildElement();
            if (stateXml != nullptr && stateXml->getTagName() != "ParameterLocks")
            {
                juce::ValueTree state = juce::ValueTree::fromXml(*stateXml);
                audioProcessor.parameters.replaceState(state);
                audioProcessor.migrateState(*stateXml);
            }

            // Load lock states
            auto* locksXml = xml->getChildByName("ParameterLocks");
            if (locksXml != nullptr)
            {
                // Restore all lock states from preset
                for (auto& pair : parameterLocks)
                {
                    pair.second = locksXml->getBoolAttribute(pair.first, false);
                }
            }
            else
            {
                // No lock data in preset - clear all locks
                for (auto& pair : parameterLocks)
                {
                    pair.second = false;
                }
            }
            updateLockIcons();
        }
    }
}

void PluginEditor::deletePreset(const juce::String& presetName)
{
    auto presetFile = getPresetDirectory().getChildFile(presetName + ".xml");
    if (presetFile.existsAsFile())
    {
        presetFile.deleteFile();
    }
}

void PluginEditor::refreshPresetList()
{
    presetSelector.clear();

    // Add factory presets (built-in)
    int id = 1;
    presetSelector.addSectionHeading("Factory Presets");
    for (const auto& preset : FactoryPresets::all())
        presetSelector.addItem(preset.name, id++);
    presetSelector.addSeparator();

    // Add user presets
    auto presetDir = getPresetDirectory();
    auto presetFiles = presetDir.findChildFiles(juce::File::findFiles, false, "*.xml");

    if (presetFiles.size() > 0)
    {
        presetSelector.addSectionHeading("User Presets");
        for (auto& file : presetFiles)
        {
            presetSelector.addItem(file.getFileNameWithoutExtension(), id++);
        }
    }

    // Add Save/Delete actions at the bottom
    presetSelector.addSeparator();
    presetSelector.addItem("Save Preset...", 9990);
    presetSelector.addItem("Delete Preset...", 9991);

    // Restore the last selected preset name; fall back to "Default" if not found
    juce::String savedName = audioProcessor.parameters.state
        .getProperty("currentPresetName", "Default").toString();
    bool found = false;
    for (int i = 0; i < presetSelector.getNumItems(); ++i)
    {
        if (presetSelector.getItemText(i) == savedName)
        {
            presetSelector.setSelectedItemIndex(i, juce::dontSendNotification);
            found = true;
            break;
        }
    }
    if (!found)
        presetSelector.setSelectedId(1, juce::dontSendNotification);
}

void PluginEditor::loadFactoryPreset(const juce::String& presetName)
{
    // Clear all locks for factory presets
    for (auto& pair : parameterLocks)
    {
        pair.second = false;
    }
    updateLockIcons();

    // Apply the named preset from the shared factory table (single source of
    // truth — see FactoryPresets.h). The table applies a neutral baseline first,
    // then the preset's overrides, so loads are deterministic.
    FactoryPresets::apply(audioProcessor.parameters, presetName);
}

// ============================================================================
// Settings Overlay Methods
// ============================================================================

void PluginEditor::showFirstRunNotice()
{
    if (firstRunNotice) return;
    firstRunNotice = std::make_unique<FirstRunNotice>();
    addAndMakeVisible(*firstRunNotice);
    firstRunNotice->setBounds(getLocalBounds());
    firstRunNotice->onDismiss = [this]() { hideFirstRunNotice(); };
}

void PluginEditor::hideFirstRunNotice()
{
    firstRunNotice.reset();
}

void PluginEditor::showSettingsOverlay()
{
    if (settingsOverlay) return;

    settingsOverlay = std::make_unique<SettingsOverlay>(audioProcessor.parameters, settingsState, audioProcessor);
    addAndMakeVisible(*settingsOverlay);
    settingsOverlay->setBounds(getLocalBounds());

    settingsOverlay->onClose = [this]() { hideSettingsOverlay(); };
    settingsOverlay->onOscilloscopeToggled = [this](bool enabled) {
        scopeButton.setFullMode(enabled);  // keep the toolbar duplicate in sync
        applyOscilloscopeEnabled(enabled);
    };
    settingsOverlay->onOverlayModeChanged = [this](int mode) {
        applyScopeOverlayMode(mode);
    };
    settingsOverlay->onScopeChannelModeChanged = [this](bool isStereo) {
        oscilloscope.setStereoMode(isStereo);
    };
    settingsOverlay->onWindowScaleChanged = [this](int scalePercent) {
        applyWindowScale(scalePercent);
    };
    settingsOverlay->onTooltipsChanged = [this](bool enabled) {
        applyTooltips(enabled);
    };
    settingsOverlay->onScopeLengthChanged = [this](int length) {
        oscilloscope.setScopeLength(length);
    };
}

void PluginEditor::hideSettingsOverlay()
{
    settingsOverlay.reset();
    startFoldAnimation(); // animate fold/unfold to match the current scope setting
    juce::Component::SafePointer<PluginEditor> safeThis (this);
    juce::MessageManager::callAsync ([safeThis] { if (safeThis != nullptr) safeThis->saveSettings(); });
}

void PluginEditor::applyTooltips(bool enabled)
{
    // A TooltipWindow owned by the editor shows the tooltips of every component
    // inside it; without one JUCE shows none, which is what the setting used to
    // do whatever it said.
    if (enabled && tooltipWindow == nullptr)
        tooltipWindow = std::make_unique<juce::TooltipWindow>(this, 700);
    else if (! enabled)
        tooltipWindow.reset();
}

void PluginEditor::applyWindowScale(int scalePercent)
{
    const float baseH = settingsState.oscilloscopeEnabled ? 564.0f : 180.0f;
    const int w = juce::roundToInt(960.0f * scalePercent / 100.0f);
    const int h = juce::roundToInt(baseH * scalePercent / 100.0f);
    setSize(w, h);
}

void PluginEditor::applyScopeOverlayMode(int mode)
{
    // 0 = Off (scope clicks pass through), 1 = XY Morph, 2 = Graphic EQ. Only one
    // overlay is interactive/visible at a time; the others release the mouse.
    settingsState.scopeOverlayMode = juce::jlimit(0, 2, mode);
    if (settingsState.scopeOverlayMode == 2)
        graphicEqOverlay.syncFromParams();   // seed the curve from the live params
    xyButton.setActive(settingsState.scopeOverlayMode == 1);  // keep the toolbar toggles in sync
    eqButton.setActive(settingsState.scopeOverlayMode == 2);
    updateScopeOverlays(oscilloscope.getAlpha());
}

void PluginEditor::updateScopeOverlays(float alpha)
{
    // Both overlays share the scope's slot. Which one is live depends on the
    // selected mode; whether ANY is shown tracks the scope's own visibility/alpha
    // (so they fade with it during the fold animation).
    const int  mode         = settingsState.scopeOverlayMode;
    const bool scopeShowing = oscilloscope.isVisible();
    const bool xyActive     = scopeShowing && mode == 1;
    const bool eqActive     = scopeShowing && mode == 2;

    xyMorphPad.setVisible(xyActive);
    xyMorphPad.setAlpha(alpha);
    xyMorphPad.setInterceptsMouseClicks(xyActive, false);
    if (xyActive && ! xyMorphPad.isTimerRunning())  xyMorphPad.startTimerHz(30);
    if (! xyActive && xyMorphPad.isTimerRunning())  xyMorphPad.stopTimer();

    graphicEqOverlay.setVisible(eqActive);
    graphicEqOverlay.setAlpha(alpha);
    graphicEqOverlay.setInterceptsMouseClicks(eqActive, false);
    if (eqActive && ! graphicEqOverlay.isTimerRunning())  graphicEqOverlay.startTimerHz(30);
    if (! eqActive && graphicEqOverlay.isTimerRunning())  graphicEqOverlay.stopTimer();
}

void PluginEditor::applyOscilloscopeEnabled(bool enabled)
{
    if (enabled)
    {
        const bool willAnimateFold = (allowFoldAnimation && settingsOverlay == nullptr);

        // For the animated path: pre-set alpha to 0 BEFORE making them visible
        // so the first paint after the upcoming snap-resize is transparent —
        // then the fade ramps alpha up to 1. Without this, components would
        // flash fully-opaque for a frame between setVisible and the first fade tick.
        if (willAnimateFold)
        {
            oscilloscope.setAlpha (0.0f);
            phaseCorrelationMeter.setAlpha (0.0f);
        }

        oscilloscope.setVisible(true);
        phaseCorrelationMeter.setVisible(true);
        // Sync the active overlay (XY / EQ) to the scope's visibility + fade alpha.
        updateScopeOverlays(willAnimateFold ? 0.0f : 1.0f);

        // Defer the scope's 30Hz repaint timer until the fade finishes; running
        // it during the fade just wastes paints on a near-transparent component.
        if (! willAnimateFold)
            oscilloscope.startTimerHz(DSPConstants::SCOPE_REFRESH_RATE_HZ);
    }
    else
    {
        // Collapse expanded sections so compact window ends clean
        if (isLFOExpanded)        { isLFOExpanded = false;        lfoTabHeader.setExpanded(false);        updateLFOVisibility(); }
        if (isCompressionExpanded){ isCompressionExpanded = false; compressionTabHeader.setExpanded(false); updateCompressionVisibility(); }

        // When not animating (overlay open), hide immediately as before.
        // When animating, the scope stays visible during the shrink and is hidden
        // once the fold completes (see finishFoldAnimation).
        if (settingsOverlay || !allowFoldAnimation)
        {
            oscilloscope.stopTimer();
            oscilloscope.setVisible(false);
            phaseCorrelationMeter.setVisible(false);
            updateScopeOverlays(1.0f);  // scope hidden → overlays hidden, timers stop
        }
    }

    // Don't resize while settings overlay is open — fold happens on close
    if (settingsOverlay)
    {
        resized(); // bounds must be recalculated when visibility changes mid-session
        return;
    }

    if (allowFoldAnimation)
        startFoldAnimation();
    else
        applyWindowScale(settingsState.windowScalePercent); // instant during construction
}

void PluginEditor::toggleOscilloscopeMode()
{
    const bool newState = !settingsState.oscilloscopeEnabled;
    settingsState.oscilloscopeEnabled = newState;
    scopeButton.setFullMode(newState);
    applyOscilloscopeEnabled(newState);
    // Defer the disk write — a synchronous XML save on the message thread here
    // would block the fold timer's first tick (~click→first-frame latency).
    juce::Component::SafePointer<PluginEditor> safeThis (this);
    juce::MessageManager::callAsync ([safeThis] { if (safeThis != nullptr) safeThis->saveSettings(); });
}

void PluginEditor::toggleXyMorphOverlay()
{
    // Quick toggle: turn the XY Morph overlay on (mode 1), or off (mode 0) if it
    // is already the active overlay. Switching from EQ to XY is handled by the
    // shared mode (applyScopeOverlayMode dims the EQ button automatically).
    const int newMode = (settingsState.scopeOverlayMode == 1) ? 0 : 1;
    applyScopeOverlayMode(newMode);
    juce::Component::SafePointer<PluginEditor> safeThis (this);
    juce::MessageManager::callAsync ([safeThis] { if (safeThis != nullptr) safeThis->saveSettings(); });
}

void PluginEditor::toggleGraphicEqOverlay()
{
    // Quick toggle: turn the Graphic EQ overlay on (mode 2), or off (mode 0) if
    // it is already the active overlay. applyScopeOverlayMode syncs eqButton's lit
    // state; the Settings dropdown re-reads settingsState next time it opens.
    const int newMode = (settingsState.scopeOverlayMode == 2) ? 0 : 2;
    applyScopeOverlayMode(newMode);
    juce::Component::SafePointer<PluginEditor> safeThis (this);
    juce::MessageManager::callAsync ([safeThis] { if (safeThis != nullptr) safeThis->saveSettings(); });
}

void PluginEditor::startFoldAnimation()
{
    // Snap + fade strategy:
    //  - Expand:   snap the window to full size in ONE atomic resize, then fade
    //              scope/XY/phase alpha 0 → 1.
    //  - Collapse: fade alpha 1 → 0 with window held at full size, then snap to
    //              compact in finishFoldAnimation().
    // This avoids the per-frame setSize() chain that produces occasional X11
    // resize tearing on Linux — there's at most one ConfigureNotify per toggle.
    const bool expanding = settingsState.oscilloscopeEnabled;
    const float baseH = expanding ? 564.0f : 180.0f;
    const int targetW = juce::roundToInt(960.0f * settingsState.windowScalePercent / 100.0f);
    const int targetH = juce::roundToInt(baseH  * settingsState.windowScalePercent / 100.0f);

    if (expanding)
    {
        // Single atomic resize. Components are already setVisible(true) with
        // alpha 0 from applyOscilloscopeEnabled, so this snap paints them
        // transparent — the fade ramps them in over the next ~280ms.
        setSize (targetW, targetH);
    }
    else
    {
        // Keep window at full size while the fade-out plays. Sync width only if
        // a scale change desynced it; height holds until finish.
        if (getWidth() != targetW)
            setSize (targetW, getHeight());
    }

    foldStartMs   = juce::Time::getMillisecondCounterHiRes();
    foldAnimating = true;
    foldAnimTimer.startTimerHz (60); // matches typical display refresh
}

void PluginEditor::stepFoldAnimation()
{
    const double now = juce::Time::getMillisecondCounterHiRes();
    const double t = juce::jlimit (0.0, 1.0, (now - foldStartMs) / foldDurationMs);

    if (t >= 1.0)
    {
        finishFoldAnimation();
        return;
    }

    // Quintic ease-in-out: soft start, soft settle. No resize-tear risk here
    // since we're only changing alpha — pick the smoothest-looking curve.
    const double e = t * t * t * (t * (t * 6.0 - 15.0) + 10.0);
    const float alpha = (float) (settingsState.oscilloscopeEnabled ? e : (1.0 - e));

    oscilloscope.setAlpha (alpha);
    phaseCorrelationMeter.setAlpha (alpha);
    updateScopeOverlays(alpha);
}

void PluginEditor::finishFoldAnimation()
{
    foldAnimating = false;
    foldAnimTimer.stopTimer();

    if (! settingsState.oscilloscopeEnabled)
    {
        // Collapse: hide components, reset their alpha for next expand, then
        // snap the window to compact size in a single resize.
        oscilloscope.stopTimer();
        oscilloscope.setAlpha (1.0f);
        phaseCorrelationMeter.setAlpha (1.0f);
        oscilloscope.setVisible (false);
        phaseCorrelationMeter.setVisible (false);
        updateScopeOverlays (1.0f);  // scope hidden → overlays hidden, timers stop
        applyWindowScale (settingsState.windowScalePercent);
    }
    else
    {
        // Expand done: lock alpha at 1.0 and kick off live scope repaints.
        oscilloscope.setAlpha (1.0f);
        phaseCorrelationMeter.setAlpha (1.0f);
        updateScopeOverlays (1.0f);
        if (! oscilloscope.isTimerRunning())
            oscilloscope.startTimerHz (DSPConstants::SCOPE_REFRESH_RATE_HZ);
    }
}

void PluginEditor::updateExpansionBackdrop()
{
    const bool compact = !settingsState.oscilloscopeEnabled;
    const bool anyExpanded = isLFOExpanded || isCompressionExpanded;

    if (compact && anyExpanded)
    {
        // Compute tight bounding box from the actual control positions
        juce::Rectangle<int> box;
        auto grow = [&](juce::Component& c) {
            if (c.isVisible()) box = box.isEmpty() ? c.getBounds() : box.getUnion(c.getBounds());
        };
        if (isLFOExpanded)
        {
            grow(lfoRateSlider);  grow(lfoRateLabel);
            grow(lfoDepthSlider); grow(lfoDepthLabel);
            grow(lfoWaveformComboBox); grow(lfoWaveformLabel);
            grow(lfoDestinationComboBox); grow(lfoDestinationLabel);
            grow(lfoBpmSyncButton);
            grow(lfoInvertButton);
        }
        if (isCompressionExpanded)
        {
            grow(compPeakReductionSlider); grow(compPeakReductionLabel);
            grow(compMakeupGainSlider);    grow(compMakeupGainLabel);
            grow(compRatioComboBox);       grow(compRatioLabel);
            grow(gainReductionMeter);
        }
        expansionBackdrop.setBounds(box.expanded(8, 6));
        expansionBackdrop.setVisible(true);
        expansionBackdrop.toFront(false);
        // Bring expanded controls in front of the backdrop
        if (isLFOExpanded)
        {
            lfoRateSlider.toFront(false);     lfoRateLabel.toFront(false);     lfoRateLock.toFront(false);
            lfoDepthSlider.toFront(false);    lfoDepthLabel.toFront(false);    lfoDepthLock.toFront(false);
            lfoWaveformComboBox.toFront(false); lfoWaveformLabel.toFront(false);
            lfoDestinationComboBox.toFront(false); lfoDestinationLabel.toFront(false); lfoDestinationLock.toFront(false);
            lfoBpmSyncButton.toFront(false);
            lfoInvertButton.toFront(false);
        }
        if (isCompressionExpanded)
        {
            compPeakReductionSlider.toFront(false); compPeakReductionLabel.toFront(false); compPeakReductionLock.toFront(false);
            compMakeupGainSlider.toFront(false);    compMakeupGainLabel.toFront(false);    compMakeupGainLock.toFront(false);
            compRatioComboBox.toFront(false);       compRatioLabel.toFront(false);         compRatioLock.toFront(false);
            gainReductionMeter.toFront(false);
        }
    }
    else
    {
        expansionBackdrop.setVisible(false);
    }
}

void PluginEditor::loadSettings()
{
    settingsState.loadFromFile(getSettingsFile());
}

void PluginEditor::saveSettings()
{
    // getSettingsFile() no longer creates anything (it used to inherit a mkdir
    // from getPresetDirectory()), so the root has to be ensured here — a
    // FileOutputStream will not create missing parent directories.
    auto root = getDataRoot();
    if (! root.isDirectory())
        root.createDirectory();

    settingsState.saveToFile(getSettingsFile());
}

juce::File PluginEditor::getSettingsFile()
{
    return getDataRoot().getChildFile("settings.xml");
}
