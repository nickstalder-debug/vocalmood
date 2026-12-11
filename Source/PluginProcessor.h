#pragma once

#include "PresetManager.h"
#include "VocalMoodDSP.h"

#include <juce_audio_processors/juce_audio_processors.h>
#include <atomic>

class VocalMoodAudioProcessor final : public juce::AudioProcessor
{
public:
    VocalMoodAudioProcessor();
    ~VocalMoodAudioProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;

   #ifndef JucePlugin_PreferredChannelConfigurations
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
   #endif

    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override;

    const juce::String getName() const override;

    bool acceptsMidi() const override;
    bool producesMidi() const override;
    bool isMidiEffect() const override;
    double getTailLengthSeconds() const override;

    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int index, const juce::String& newName) override;

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    juce::AudioProcessorValueTreeState& getAPVTS() noexcept { return apvts; }
    vm::PresetManager& getPresetManager() noexcept { return presetManager; }

    // Lock-free atomic metering for MoodVisualizer
    [[nodiscard]] float getInputLevel() const noexcept     { return inputLevelMeter.load (std::memory_order_relaxed); }
    [[nodiscard]] float getOutputLevel() const noexcept    { return outputLevelMeter.load (std::memory_order_relaxed); }
    [[nodiscard]] float getTextureLevel() const noexcept   { return textureLevelMeter.load (std::memory_order_relaxed); }
    [[nodiscard]] float getDuckReduction() const noexcept  { return duckReductionMeter.load (std::memory_order_relaxed); }

private:
    juce::AudioProcessorValueTreeState apvts;
    vm::PresetManager presetManager;

    // Cached atomic parameter pointers (lock-free audio-thread reads)
    std::atomic<float>* deviceParam      = nullptr;
    std::atomic<float>* bandwidthParam   = nullptr;
    std::atomic<float>* driveParam       = nullptr;
    std::atomic<float>* wobbleParam      = nullptr;
    std::atomic<float>* textureParam     = nullptr;
    std::atomic<float>* textureTypeParam = nullptr;
    std::atomic<float>* spaceParam       = nullptr;
    std::atomic<float>* duckParam        = nullptr;
    std::atomic<float>* mixParam         = nullptr;
    std::atomic<float>* bypassParam      = nullptr;

    // Smoothers against parameter clicks & preset switching zippers
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> bandwidthSmooth;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> driveSmooth;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> wobbleSmooth;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> textureSmooth;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> spaceSmooth;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> duckSmooth;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> mixSmooth;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> bypassSmooth;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> textureGateSmooth;

    int standaloneHoldSamples = 0;
    int standaloneHoldCounter = 0;

    vm::dsp::VocalMoodEngine dspEngine;

    // Lock-free atomic level telemetry
    std::atomic<float> inputLevelMeter { 0.0f };
    std::atomic<float> outputLevelMeter { 0.0f };
    std::atomic<float> textureLevelMeter { 0.0f };
    std::atomic<float> duckReductionMeter { 0.0f };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VocalMoodAudioProcessor)
};
