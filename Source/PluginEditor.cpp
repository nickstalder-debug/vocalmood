#include "PluginEditor.h"
#include "PluginProcessor.h"

//==============================================================================
// HardwareKnob
//==============================================================================
VocalMoodAudioProcessorEditor::HardwareKnob::HardwareKnob (
    const juce::String& labelText,
    const juce::String& subtitleText,
    juce::AudioProcessorValueTreeState& apvts,
    const juce::String& paramId)
    : title (labelText),
      subtitle (subtitleText)
{
    slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    slider.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f,
                                juce::MathConstants<float>::pi * 2.75f,
                                true);

    if (auto* param = apvts.getParameter (paramId))
    {
        slider.setDoubleClickReturnValue (true,
            static_cast<double> (param->convertFrom0to1 (param->getDefaultValue())));
    }

    slider.onValueChange = [this] { repaint(); };
    addAndMakeVisible (slider);

    attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
        apvts, paramId, slider);
}

void VocalMoodAudioProcessorEditor::HardwareKnob::paint (juce::Graphics& g)
{
    using namespace vm::ui;
    const auto bounds = getLocalBounds().toFloat();

    g.setFont (CustomLookAndFeel::makeSansFont (10.5f, true));
    g.setColour (Colours::kTextPrimary.withAlpha (0.92f));
    g.drawText (title, bounds.withHeight (16.0f), juce::Justification::centred, false);

    g.setFont (CustomLookAndFeel::makeMonoFont (8.5f, false));
    g.setColour (Colours::kTextMuted.withAlpha (0.78f));
    g.drawText (subtitle, bounds.withTrimmedTop (15.0f).withHeight (12.0f), juce::Justification::centred, false);

    const auto valStr = slider.getTextFromValue (slider.getValue());
    g.setFont (CustomLookAndFeel::makeMonoFont (11.5f, false));
    g.setColour (slider.isMouseButtonDown() ? Colours::kAccentAmber : Colours::kTextPrimary);
    g.drawText (valStr, bounds.withTrimmedTop (bounds.getHeight() - 20.0f), juce::Justification::centred, false);
}

void VocalMoodAudioProcessorEditor::HardwareKnob::resized()
{
    auto area = getLocalBounds().withTrimmedTop (28).withTrimmedBottom (22).reduced (3);
    const int side = juce::jmin (area.getWidth(), area.getHeight());
    slider.setBounds (area.withSizeKeepingCentre (side, side));
}

//==============================================================================
// DeviceSelectorBar (6 Modeled Hardware Profiles)
//==============================================================================
VocalMoodAudioProcessorEditor::DeviceSelectorBar::DeviceSelectorBar (juce::RangedAudioParameter& deviceParam)
    : attachment (deviceParam,
                  [this] (float newValue)
                  {
                      selectedIndex = juce::jlimit (0, 5, juce::roundToInt (newValue));
                      repaint();
                  },
                  nullptr)
{
    attachment.sendInitialUpdate();
    setRepaintsOnMouseActivity (true);
}

int VocalMoodAudioProcessorEditor::DeviceSelectorBar::indexAtX (float x) const noexcept
{
    const float w = static_cast<float> (getWidth());
    if (w <= 0.0f) return -1;
    return juce::jlimit (0, 5, static_cast<int> ((x / w) * 6.0f));
}

void VocalMoodAudioProcessorEditor::DeviceSelectorBar::paint (juce::Graphics& g)
{
    using namespace vm::ui;
    const auto bounds = getLocalBounds().toFloat();
    g.fillAll (Colours::kBackground);

    const float cellW = bounds.getWidth() / 6.0f;
    g.setFont (CustomLookAndFeel::makeMonoFont (10.5f, true));

    for (int i = 0; i < 6; ++i)
    {
        const auto cell = juce::Rectangle<float> (static_cast<float> (i) * cellW, 0.0f, cellW, bounds.getHeight());
        const bool selected = (i == selectedIndex);
        const bool hovered  = (i == hoveredIndex);

        if (selected)
        {
            g.setColour (Colours::kPanelRecessed);
            g.fillRect (cell);
            g.setColour (Colours::kAccentAmber);
            g.fillRect (cell.getX(), cell.getBottom() - 2.5f, cell.getWidth(), 2.5f);
        }
        else if (hovered)
        {
            g.setColour (Colours::kControlSurface);
            g.fillRect (cell);
        }

        if (i > 0)
        {
            g.setColour (Colours::kHairline);
            g.drawVerticalLine (static_cast<int> (cell.getX()), 0.0f, bounds.getHeight());
        }

        g.setColour (selected ? Colours::kTextPrimary : Colours::kTextMuted);
        g.drawText (kDeviceLabels[static_cast<size_t> (i)], cell, juce::Justification::centred, false);
    }

    g.setColour (Colours::kHairline);
    g.drawHorizontalLine (getHeight() - 1, 0.0f, bounds.getWidth());
}

void VocalMoodAudioProcessorEditor::DeviceSelectorBar::mouseMove (const juce::MouseEvent& e)
{
    const int idx = indexAtX (e.position.x);
    if (idx != hoveredIndex)
    {
        hoveredIndex = idx;
        repaint();
    }
}

void VocalMoodAudioProcessorEditor::DeviceSelectorBar::mouseExit (const juce::MouseEvent&)
{
    if (hoveredIndex != -1)
    {
        hoveredIndex = -1;
        repaint();
    }
}

void VocalMoodAudioProcessorEditor::DeviceSelectorBar::mouseDown (const juce::MouseEvent& e)
{
    const int idx = indexAtX (e.position.x);
    if (idx >= 0 && idx < 6 && idx != selectedIndex)
        attachment.setValueAsCompleteGesture (static_cast<float> (idx));
}

//==============================================================================
// VocalMoodAudioProcessorEditor
//==============================================================================
VocalMoodAudioProcessorEditor::VocalMoodAudioProcessorEditor (VocalMoodAudioProcessor& p)
    : AudioProcessorEditor (&p),
      audioProcessor (p)
{
    setLookAndFeel (&customLookAndFeel);

    auto& apvts = audioProcessor.getAPVTS();

    // 1. Header Preset Browser (< [Dropdown] > + SAVE)
    presetComboBox.setJustificationType (juce::Justification::centredLeft);
    presetComboBox.onChange = [this]
    {
        const int selectedId = presetComboBox.getSelectedId();
        if (selectedId >= 1)
            audioProcessor.getPresetManager().loadPreset (selectedId - 1);
    };

    prevPresetButton.onClick = [this]
    {
        audioProcessor.getPresetManager().prevPreset();
        rebuildPresetComboBox();
    };

    nextPresetButton.onClick = [this]
    {
        audioProcessor.getPresetManager().nextPreset();
        rebuildPresetComboBox();
    };

    savePresetButton.onClick = [this] { promptSaveUserPreset(); };

    addAndMakeVisible (prevPresetButton);
    addAndMakeVisible (presetComboBox);
    addAndMakeVisible (nextPresetButton);
    addAndMakeVisible (savePresetButton);

    // 2. BYPASS hardware toggle button
    bypassButton.setClickingTogglesState (true);
    addAndMakeVisible (bypassButton);
    bypassAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
        apvts, vm::Params::kBypass, bypassButton);

    // 3. 6-Way Modeled Device Selector Bar
    if (auto* devParam = apvts.getParameter (vm::Params::kDevice))
    {
        deviceSelector = std::make_unique<DeviceSelectorBar> (*devParam);
        addAndMakeVisible (*deviceSelector);
    }

    // 4. Central Visualizer & Texture Type selector
    if (auto* texTypeParam = apvts.getParameter (vm::Params::kTextureType))
    {
        visualizer = std::make_unique<vm::ui::MoodVisualizer> (*texTypeParam);
        addAndMakeVisible (*visualizer);
    }

    // 5. Bottom Control Deck: 7 Boutique Rotary Controls
    bandwidthKnob = std::make_unique<HardwareKnob> ("CHARACTER", "DEVICE EQ",    apvts, vm::Params::kBandwidth);
    driveKnob     = std::make_unique<HardwareKnob> ("DRIVE",     "SAT / GRIT",   apvts, vm::Params::kDrive);
    wobbleKnob    = std::make_unique<HardwareKnob> ("WOBBLE",    "WOW / DRIFT",  apvts, vm::Params::kWobble);
    textureKnob   = std::make_unique<HardwareKnob> ("TEXTURE",   "NOISE LEVEL",  apvts, vm::Params::kTexture);
    spaceKnob     = std::make_unique<HardwareKnob> ("SPACE",     "ROOM / DEPTH", apvts, vm::Params::kSpace);
    duckKnob      = std::make_unique<HardwareKnob> ("DUCK",      "VOCAL DUCK",   apvts, vm::Params::kDuck);
    mixKnob       = std::make_unique<HardwareKnob> ("MIX",       "DRY / WET",    apvts, vm::Params::kMix);

    addAndMakeVisible (*bandwidthKnob);
    addAndMakeVisible (*driveKnob);
    addAndMakeVisible (*wobbleKnob);
    addAndMakeVisible (*textureKnob);
    addAndMakeVisible (*spaceKnob);
    addAndMakeVisible (*duckKnob);
    addAndMakeVisible (*mixKnob);

    rebuildPresetComboBox();

    setResizable (false, false);
    setSize (kEditorWidth, kEditorHeight);

    startTimerHz (30);
}

VocalMoodAudioProcessorEditor::~VocalMoodAudioProcessorEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

void VocalMoodAudioProcessorEditor::rebuildPresetComboBox()
{
    auto& pm = audioProcessor.getPresetManager();
    pm.refreshUserPresets();

    presetComboBox.clear (juce::dontSendNotification);

    const int numFactory = pm.getNumFactoryPresets();
    for (int i = 0; i < numFactory; ++i)
        presetComboBox.addItem ("0" + juce::String (i + 1) + "  " + pm.getPresetName (i), i + 1);

    const int numUser = pm.getNumUserPresets();
    if (numUser > 0)
    {
        presetComboBox.addSeparator();
        presetComboBox.addSectionHeading ("USER PRESETS");
        for (int u = 0; u < numUser; ++u)
        {
            const int globalIdx = numFactory + u;
            presetComboBox.addItem ("U" + juce::String (u + 1) + "  " + pm.getPresetName (globalIdx), globalIdx + 1);
        }
    }

    const int activeIdx = pm.getCurrentPresetIndex();
    presetComboBox.setSelectedId (activeIdx + 1, juce::dontSendNotification);
}

void VocalMoodAudioProcessorEditor::promptSaveUserPreset()
{
    auto* aw = new juce::AlertWindow ("Save User Preset",
                                      "Enter a name for your custom VocalMood preset:",
                                      juce::MessageBoxIconType::NoIcon,
                                      this);
    aw->addTextEditor ("presetName", "My Vocal Mood", "Preset Name:");
    aw->addButton ("SAVE", 1, juce::KeyPress (juce::KeyPress::returnKey));
    aw->addButton ("CANCEL", 0, juce::KeyPress (juce::KeyPress::escapeKey));

    juce::Component::SafePointer<VocalMoodAudioProcessorEditor> safeThis (this);
    aw->enterModalState (true, juce::ModalCallbackFunction::create ([safeThis, aw] (int result)
    {
        if (result == 1 && safeThis != nullptr)
        {
            const auto name = aw->getTextEditorContents ("presetName");
            if (safeThis->audioProcessor.getPresetManager().saveUserPreset (name))
                safeThis->rebuildPresetComboBox();
        }
    }), true);
}

void VocalMoodAudioProcessorEditor::paint (juce::Graphics& g)
{
    using namespace vm::ui;

    g.fillAll (Colours::kBackground);

    // Header title: "VOCAL MOOD // VM-01"
    {
        const auto hRect = headerBounds.toFloat();
        auto monoBold = CustomLookAndFeel::makeMonoFont (13.5f, true);
        auto monoReg  = CustomLookAndFeel::makeMonoFont (13.5f, false);

        const juce::String brand = "VOCAL MOOD";
        const juce::String model = " // VM-01";
        const float brandW = juce::GlyphArrangement::getStringWidth (monoBold, brand);

        g.setFont (monoBold);
        g.setColour (Colours::kTextPrimary);
        g.drawText (brand,
                    juce::Rectangle<float> (18.0f, hRect.getY(), brandW + 4.0f, hRect.getHeight()),
                    juce::Justification::centredLeft, false);

        g.setFont (monoReg);
        g.setColour (Colours::kTextMuted);
        g.drawText (model,
                    juce::Rectangle<float> (18.0f + brandW, hRect.getY(), 96.0f, hRect.getHeight()),
                    juce::Justification::centredLeft, false);

        g.setColour (Colours::kHairline);
        g.drawHorizontalLine (headerBounds.getBottom() - 1, 0.0f, static_cast<float> (getWidth()));
    }

    // Control Deck dividers (7 columns)
    {
        const int colW = controlDeckBounds.getWidth() / 7;
        g.setColour (Colours::kHairline);
        for (int i = 1; i < 7; ++i)
        {
            const int x = controlDeckBounds.getX() + i * colW;
            g.drawVerticalLine (x,
                                static_cast<float> (controlDeckBounds.getY() + 14),
                                static_cast<float> (controlDeckBounds.getBottom() - 28));
        }

        g.setFont (CustomLookAndFeel::makeMonoFont (8.5f, false));
        g.setColour (Colours::kTextMuted.withAlpha (0.55f));
        g.drawText ("VOCAL MOOD v1.1  //  6 DEVICE MODELS  //  AUTO VOCAL DUCKING  //  DOUBLE-CLICK KNOB TO RESET",
                    juce::Rectangle<float> (18.0f, static_cast<float> (getHeight() - 22),
                                            static_cast<float> (getWidth() - 36), 14.0f),
                    juce::Justification::centred, false);
    }

    g.setColour (Colours::kHairline);
    g.drawRect (getLocalBounds(), 1);
}

void VocalMoodAudioProcessorEditor::resized()
{
    auto area = getLocalBounds();

    // 1. Header (52 px)
    headerBounds = area.removeFromTop (52);
    {
        const int ctrlH = 26;
        const int ctrlY = headerBounds.getCentreY() - ctrlH / 2;

        const int bypassW = 74;
        bypassButton.setBounds (headerBounds.getRight() - 16 - bypassW, ctrlY, bypassW, ctrlH);

        const int saveW = 54;
        savePresetButton.setBounds (bypassButton.getX() - 10 - saveW, ctrlY, saveW, ctrlH);

        const int arrowW = 26;
        const int comboW = 240;
        const int browserRight = savePresetButton.getX() - 6;

        nextPresetButton.setBounds (browserRight - arrowW, ctrlY, arrowW, ctrlH);
        presetComboBox.setBounds   (nextPresetButton.getX() - 4 - comboW, ctrlY, comboW, ctrlH);
        prevPresetButton.setBounds (presetComboBox.getX() - 4 - arrowW, ctrlY, arrowW, ctrlH);
    }

    // 2. 6-Way Modeled Device Selector Bar (34 px)
    if (deviceSelector != nullptr)
        deviceSelector->setBounds (area.removeFromTop (34));

    // 3. Central Visualizer Display (184 px)
    auto vizArea = area.removeFromTop (184);
    if (visualizer != nullptr)
        visualizer->setBounds (vizArea);

    // 4. Bottom Control Deck (remaining 210 px, generous bottom margin so footer never clips)
    controlDeckBounds = area;
    {
        auto deck = controlDeckBounds.reduced (8, 16).withTrimmedBottom (20);
        const int colW = deck.getWidth() / 7;

        bandwidthKnob->setBounds (deck.removeFromLeft (colW).reduced (2, 0));
        driveKnob->setBounds     (deck.removeFromLeft (colW).reduced (2, 0));
        wobbleKnob->setBounds    (deck.removeFromLeft (colW).reduced (2, 0));
        textureKnob->setBounds   (deck.removeFromLeft (colW).reduced (2, 0));
        spaceKnob->setBounds     (deck.removeFromLeft (colW).reduced (2, 0));
        duckKnob->setBounds      (deck.removeFromLeft (colW).reduced (2, 0));
        mixKnob->setBounds       (deck.reduced (2, 0));
    }
}

void VocalMoodAudioProcessorEditor::timerCallback()
{
    if (visualizer != nullptr && deviceSelector != nullptr)
    {
        visualizer->updateTelemetry (deviceSelector->getSelectedDevice(),
                                     bandwidthKnob->getNormalizedValue(),
                                     textureKnob->getNormalizedValue(),
                                     duckKnob->getNormalizedValue(),
                                     bypassButton.getToggleState(),
                                     audioProcessor.getOutputLevel(),
                                     audioProcessor.getTextureLevel(),
                                     audioProcessor.getDuckReduction());
    }

    const int activePreset = audioProcessor.getPresetManager().getCurrentPresetIndex();
    if (presetComboBox.getSelectedId() != activePreset + 1)
        presetComboBox.setSelectedId (activePreset + 1, juce::dontSendNotification);
}
