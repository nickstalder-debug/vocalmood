#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <array>

namespace vm
{

namespace Params
{
    inline constexpr const char* kBandwidth   = "bandwidth";
    inline constexpr const char* kDrive       = "drive";
    inline constexpr const char* kWobble      = "wobble";
    inline constexpr const char* kTexture     = "texture";
    inline constexpr const char* kTextureType = "textureType";
    inline constexpr const char* kSpace       = "space";
    inline constexpr const char* kMix         = "mix";
    inline constexpr const char* kBypass      = "bypass";
} // namespace Params

struct FactoryPreset
{
    const char* name;
    float bandwidth;    // 0..100 %
    float drive;        // 0..100 %
    float wobble;       // 0..100 %
    float texture;      // 0..100 %
    int   textureType;  // 0: VINYL, 1: TAPE, 2: STATIC, 3: ROOM
    float space;        // 0..100 %
    float mix;          // 0..100 %
};

/**
 * Integrated Factory Preset Manager for VocalMood (VM-01).
 * Provides 8 studio-calibrated presets that instantly update all APVTS parameters.
 */
class PresetManager
{
public:
    static constexpr int kNumPresets = 8;

    static constexpr std::array<FactoryPreset, kNumPresets> kPresets {{
        // Name                          BW     Drive  Wobble Tex    Type  Space  Mix
        { "1940s AM Radio",             82.0f, 48.0f, 18.0f, 42.0f, 2,    18.0f, 100.0f },
        { "Dusty Vinyl Intro",          32.0f, 36.0f, 28.0f, 58.0f, 0,    26.0f,  92.0f },
        { "Lo-Fi Cassette",             48.0f, 42.0f, 62.0f, 50.0f, 1,    22.0f,  95.0f },
        { "Telephone Call",             94.0f, 55.0f,  4.0f, 14.0f, 2,     6.0f, 100.0f },
        { "Late Night Podcast / Booth",  8.0f, 18.0f,  0.0f, 10.0f, 3,    14.0f,  78.0f },
        { "Megaphone / Protest",        88.0f, 86.0f,  8.0f, 24.0f, 2,    38.0f, 100.0f },
        { "Dreamy Memory",              44.0f, 24.0f, 74.0f, 36.0f, 3,    84.0f,  88.0f },
        { "VHS Documentary",            38.0f, 30.0f, 38.0f, 44.0f, 1,    30.0f,  90.0f }
    }};

    explicit PresetManager (juce::AudioProcessorValueTreeState& state)
        : apvts (state)
    {
    }

    [[nodiscard]] int getNumPresets() const noexcept { return kNumPresets; }
    [[nodiscard]] int getCurrentPresetIndex() const noexcept { return currentIndex; }

    [[nodiscard]] juce::String getPresetName (int index) const
    {
        const int clamped = juce::jlimit (0, kNumPresets - 1, index);
        return kPresets[static_cast<size_t> (clamped)].name;
    }

    void loadPreset (int index)
    {
        const int clamped = ((index % kNumPresets) + kNumPresets) % kNumPresets;
        currentIndex = clamped;
        const auto& preset = kPresets[static_cast<size_t> (clamped)];

        setParam (Params::kBandwidth,   preset.bandwidth);
        setParam (Params::kDrive,       preset.drive);
        setParam (Params::kWobble,      preset.wobble);
        setParam (Params::kTexture,     preset.texture);
        setParam (Params::kTextureType, static_cast<float> (preset.textureType));
        setParam (Params::kSpace,       preset.space);
        setParam (Params::kMix,         preset.mix);
        setParam (Params::kBypass,      0.0f);
    }

    void nextPreset() { loadPreset (currentIndex + 1); }
    void prevPreset() { loadPreset (currentIndex - 1); }

    void setCurrentIndexWithoutApplying (int index) noexcept
    {
        currentIndex = juce::jlimit (0, kNumPresets - 1, index);
    }

private:
    void setParam (const char* paramId, float plainValue)
    {
        if (auto* p = apvts.getParameter (paramId))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost (p->convertTo0to1 (plainValue));
            p->endChangeGesture();
        }
    }

    juce::AudioProcessorValueTreeState& apvts;
    int currentIndex = 0;
};

} // namespace vm
