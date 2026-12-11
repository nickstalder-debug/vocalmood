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

    // Top uppercase technical parameter title
    g.setFont (CustomLookAndFeel::makeSansFont (10.5f, true));
    g.setColour (Colours::kTextPrimary.withAlpha (0.92f));
    g.drawText (title, bounds.withHeight (16.0f), juce::Justification::centred, false);

    // Subtle micro-descriptor
    g.setFont (CustomLookAndFeel::makeMonoFont (8.5f, false));
    g.setColour (Colours::kTextMuted.withAlpha (0.78f));
    g.drawText (subtitle, bounds.withTrimmedTop (15.0f).withHeight (12.0f), juce::Justification::centred, false);

    // Bottom crisp monospace numeric readout
    const auto valStr = slider.getTextFromValue (slider.getValue());
    g.setFont (CustomLookAndFeel::makeMonoFont (11.5f, false));
    g.setColour (slider.isMouseButtonDown() ? Colours::kAccentAmber : Colours::kTextPrimary);
    g.drawText (valStr, bounds.withTrimmedTop (bounds.getHeight() - 20.0f), juce::Justification::centred, false);
}

void VocalMoodAudioProcessorEditor::HardwareKnob::resized()
{
    auto area = getLocalBounds().withTrimmedTop (28).withTrimmedBottom (22).reduced (4);
    const int side = juce::jmin (area.getWidth(), area.getHeight());
    slider.setBounds (area.withSizeKeepingCentre (side, side));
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
    auto& pm    = audioProcessor.getPresetManager();

    // 1. Header Preset Browser (< [ComboBox] >)
    for (int i = 0; i < pm.getNumPresets(); ++i)
        presetComboBox.addItem (juce::String ("0") + juce::String (i + 1) + "  " + pm.getPresetName (i), i + 1);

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
        syncPresetComboBox();
    };

    nextPresetButton.onClick = [this]
    {
        audioProcessor.getPresetManager().nextPreset();
        syncPresetComboBox();
    };

    addAndMakeVisible (prevPresetButton);
    addAndMakeVisible (presetComboBox);
    addAndMakeVisible (nextPresetButton);

    // 2. BYPASS hardware toggle button
    bypassButton.setClickingTogglesState (true);
    addAndMakeVisible (bypassButton);
    bypassAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
        apvts, vm::Params::kBypass, bypassButton);

    // 3. Central Visualizer & Texture Type selector
    if (auto* texTypeParam = apvts.getParameter (vm::Params::kTextureType))
    {
        visualizer = std::make_unique<vm::ui::MoodVisualizer> (*texTypeParam);
        addAndMakeVisible (*visualizer);
    }

    // 4. Bottom Control Deck: 6 Boutique Rotary Controls
    bandwidthKnob = std::make_unique<HardwareKnob> ("BANDWIDTH", "FILTER / EQ",  apvts, vm::Params::kBandwidth);
    driveKnob     = std::make_unique<HardwareKnob> ("DRIVE",     "SAT / GRIT",   apvts, vm::Params::kDrive);
    wobbleKnob    = std::make_unique<HardwareKnob> ("WOBBLE",    "WOW / DRIFT",  apvts, vm::Params::kWobble);
    textureKnob   = std::make_unique<HardwareKnob> ("TEXTURE",   "NOISE LEVEL",  apvts, vm::Params::kTexture);
    spaceKnob     = std::make_unique<HardwareKnob> ("SPACE",     "ROOM / DEPTH", apvts, vm::Params::kSpace);
    mixKnob       = std::make_unique<HardwareKnob> ("MIX",       "DRY / WET",    apvts, vm::Params::kMix);

    addAndMakeVisible (*bandwidthKnob);
    addAndMakeVisible (*driveKnob);
    addAndMakeVisible (*wobbleKnob);
    addAndMakeVisible (*textureKnob);
    addAndMakeVisible (*spaceKnob);
    addAndMakeVisible (*mixKnob);

    syncPresetComboBox();

    // Fixed studio hardware size: 780 x 440 px
    setResizable (false, false);
    setSize (kEditorWidth, kEditorHeight);

    startTimerHz (30);
}

VocalMoodAudioProcessorEditor::~VocalMoodAudioProcessorEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

void VocalMoodAudioProcessorEditor::syncPresetComboBox()
{
    const int idx = audioProcessor.getPresetManager().getCurrentPresetIndex();
    presetComboBox.setSelectedId (idx + 1, juce::dontSendNotification);
}

void VocalMoodAudioProcessorEditor::paint (juce::Graphics& g)
{
    using namespace vm::ui;

    // 1. Matte deep charcoal chassis
    g.fillAll (Colours::kBackground);

    // 2. Header title: "VOCAL MOOD // VM-01"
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

        // Subtle "PRESET" micro-label left of preset browser
        g.setFont (CustomLookAndFeel::makeMonoFont (9.5f, false));
        g.setColour (Colours::kTextMuted);
        g.drawText ("MOOD",
                    juce::Rectangle<float> (static_cast<float> (prevPresetButton.getX() - 44), hRect.getY(),
                                            38.0f, hRect.getHeight()),
                    juce::Justification::centredRight, false);

        // Header bottom 1px hairline
        g.setColour (Colours::kHairline);
        g.drawHorizontalLine (headerBounds.getBottom() - 1, 0.0f, static_cast<float> (getWidth()));
    }

    // 3. Control Deck architectural section dividers
    {
        const int colW = controlDeckBounds.getWidth() / 6;
        g.setColour (Colours::kHairline);
        for (int i = 1; i < 6; ++i)
        {
            const int x = controlDeckBounds.getX() + i * colW;
            g.drawVerticalLine (x,
                                static_cast<float> (controlDeckBounds.getY() + 14),
                                static_cast<float> (controlDeckBounds.getBottom() - 14));
        }

        // Subtle bottom status bar caption
        g.setFont (CustomLookAndFeel::makeMonoFont (8.5f, false));
        g.setColour (Colours::kTextMuted.withAlpha (0.55f));
        g.drawText ("VOICE-OVER & CHARACTER PROCESSOR  //  AUTO-GAIN ACTIVE  //  DOUBLE-CLICK KNOB TO RESET",
                    juce::Rectangle<float> (18.0f, static_cast<float> (getHeight() - 19),
                                            static_cast<float> (getWidth() - 36), 14.0f),
                    juce::Justification::centred, false);
    }

    // Outer 1px frame hairline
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

        // Right: BYPASS button
        const int bypassW = 76;
        bypassButton.setBounds (headerBounds.getRight() - 16 - bypassW, ctrlY, bypassW, ctrlH);

        // Center-Right: Prominent Preset Browser (< [Dropdown 240px] >)
        const int arrowW = 26;
        const int comboW = 248;
        const int browserRight = bypassButton.getX() - 16;

        nextPresetButton.setBounds (browserRight - arrowW, ctrlY, arrowW, ctrlH);
        presetComboBox.setBounds   (nextPresetButton.getX() - 4 - comboW, ctrlY, comboW, ctrlH);
        prevPresetButton.setBounds (presetComboBox.getX() - 4 - arrowW, ctrlY, arrowW, ctrlH);
    }

    // 2. Central Visualizer Display (184 px)
    auto vizArea = area.removeFromTop (184);
    if (visualizer != nullptr)
        visualizer->setBounds (vizArea);

    // 3. Bottom Control Deck (remaining 204 px)
    controlDeckBounds = area;
    {
        auto deck = controlDeckBounds.reduced (6, 16).withTrimmedBottom (10);
        const int colW = deck.getWidth() / 6;

        bandwidthKnob->setBounds (deck.removeFromLeft (colW).reduced (4, 0));
        driveKnob->setBounds     (deck.removeFromLeft (colW).reduced (4, 0));
        wobbleKnob->setBounds    (deck.removeFromLeft (colW).reduced (4, 0));
        textureKnob->setBounds   (deck.removeFromLeft (colW).reduced (4, 0));
        spaceKnob->setBounds     (deck.removeFromLeft (colW).reduced (4, 0));
        mixKnob->setBounds       (deck.reduced (4, 0));
    }
}

void VocalMoodAudioProcessorEditor::timerCallback()
{
    if (visualizer != nullptr)
    {
        visualizer->updateTelemetry (bandwidthKnob->getNormalizedValue(),
                                     driveKnob->getNormalizedValue(),
                                     wobbleKnob->getNormalizedValue(),
                                     textureKnob->getNormalizedValue(),
                                     spaceKnob->getNormalizedValue(),
                                     bypassButton.getToggleState(),
                                     audioProcessor.getInputLevel(),
                                     audioProcessor.getOutputLevel(),
                                     audioProcessor.getTextureLevel());
    }

    // Keep dropdown synchronized if host changes program via DAW preset selector
    const int activePreset = audioProcessor.getPresetManager().getCurrentPresetIndex();
    if (presetComboBox.getSelectedId() != activePreset + 1)
        syncPresetComboBox();
}
