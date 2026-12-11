#pragma once

#include "CustomLookAndFeel.h"
#include "MoodVisualizer.h"
#include "PluginProcessor.h"

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include <memory>

class VocalMoodAudioProcessorEditor final : public juce::AudioProcessorEditor,
                                            private juce::Timer
{
public:
    explicit VocalMoodAudioProcessorEditor (VocalMoodAudioProcessor&);
    ~VocalMoodAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    class HardwareKnob final : public juce::Component
    {
    public:
        HardwareKnob (const juce::String& labelText,
                      const juce::String& subtitleText,
                      juce::AudioProcessorValueTreeState& apvts,
                      const juce::String& paramId);

        void paint (juce::Graphics& g) override;
        void resized() override;

        [[nodiscard]] float getNormalizedValue() const noexcept
        {
            return static_cast<float> (slider.getValue() * 0.01);
        }

    private:
        juce::String title;
        juce::String subtitle;
        juce::Slider slider;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (HardwareKnob)
    };

    void timerCallback() override;
    void syncPresetComboBox();

    static constexpr int kEditorWidth  = 780;
    static constexpr int kEditorHeight = 440;

    VocalMoodAudioProcessor& audioProcessor;
    vm::ui::CustomLookAndFeel customLookAndFeel;

    // Header: Preset Browser (< [Dropdown] >) + BYPASS button
    juce::TextButton prevPresetButton { "<" };
    juce::TextButton nextPresetButton { ">" };
    juce::ComboBox presetComboBox;
    juce::TextButton bypassButton { "BYPASS" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> bypassAttachment;

    // Middle: Central Frequency & Texture Visualizer + Texture Type Selector
    std::unique_ptr<vm::ui::MoodVisualizer> visualizer;

    // Bottom Control Deck: 6 custom flat vector rotary controls
    std::unique_ptr<HardwareKnob> bandwidthKnob;
    std::unique_ptr<HardwareKnob> driveKnob;
    std::unique_ptr<HardwareKnob> wobbleKnob;
    std::unique_ptr<HardwareKnob> textureKnob;
    std::unique_ptr<HardwareKnob> spaceKnob;
    std::unique_ptr<HardwareKnob> mixKnob;

    juce::Rectangle<int> headerBounds;
    juce::Rectangle<int> controlDeckBounds;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VocalMoodAudioProcessorEditor)
};
