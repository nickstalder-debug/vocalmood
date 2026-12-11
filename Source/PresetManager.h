#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
#include <vector>

namespace vm
{

namespace Params
{
    inline constexpr const char* kDevice      = "device";
    inline constexpr const char* kBandwidth   = "bandwidth";
    inline constexpr const char* kDrive       = "drive";
    inline constexpr const char* kWobble      = "wobble";
    inline constexpr const char* kTexture     = "texture";
    inline constexpr const char* kTextureType = "textureType";
    inline constexpr const char* kSpace       = "space";
    inline constexpr const char* kDuck        = "duck";
    inline constexpr const char* kMix         = "mix";
    inline constexpr const char* kBypass      = "bypass";
} // namespace Params

struct FactoryPreset
{
    const char* name;
    int   device;       // 0: Telephone, 1: AM Radio, 2: Megaphone, 3: Dictaphone, 4: Vinyl, 5: Cassette
    float bandwidth;    // 0..100 %
    float drive;        // 0..100 %
    float wobble;       // 0..100 %
    float texture;      // 0..100 %
    int   textureType;  // 0: VINYL, 1: TAPE, 2: STATIC, 3: ROOM
    float space;        // 0..100 %
    float duck;         // 0..100 % (Auto Vocal Ducking on Space & Texture)
    float mix;          // 0..100 %
};

/**
 * Factory + Persistent User Preset Manager for VocalMood v1.1.
 * User presets are stored as XML (.vmpreset) in the OS user application data directory.
 */
class PresetManager
{
public:
    static constexpr int kNumFactoryPresets = 8;

    static constexpr std::array<FactoryPreset, kNumFactoryPresets> kFactoryPresets {{
        // Name                          Dev  BW     Drive  Wobble Tex    Type  Space  Duck   Mix
        { "1940s AM Radio",              1,   88.0f, 46.0f, 16.0f, 42.0f, 2,    18.0f, 38.0f, 100.0f },
        { "Dusty Vinyl Intro",           4,   76.0f, 34.0f, 28.0f, 58.0f, 0,    26.0f, 45.0f,  92.0f },
        { "Lo-Fi Cassette",              5,   82.0f, 42.0f, 62.0f, 50.0f, 1,    22.0f, 35.0f,  95.0f },
        { "Telephone Call",              0,   95.0f, 52.0f,  4.0f, 16.0f, 2,     6.0f, 20.0f, 100.0f },
        { "Late Night Podcast / Booth",  4,   22.0f, 18.0f,  0.0f, 12.0f, 3,    16.0f, 55.0f,  78.0f },
        { "Megaphone / Protest",         2,   92.0f, 82.0f,  8.0f, 24.0f, 2,    38.0f, 30.0f, 100.0f },
        { "Dreamy Memory",               5,   68.0f, 24.0f, 74.0f, 36.0f, 3,    84.0f, 62.0f,  88.0f },
        { "VHS Documentary",             3,   72.0f, 32.0f, 36.0f, 44.0f, 1,    28.0f, 40.0f,  92.0f }
    }};

    explicit PresetManager (juce::AudioProcessorValueTreeState& state)
        : apvts (state)
    {
        refreshUserPresets();
    }

    static juce::File getUserPresetDirectory()
    {
        auto dir = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                       .getChildFile ("VMAudio")
                       .getChildFile ("VocalMood")
                       .getChildFile ("Presets");
        if (! dir.exists())
            dir.createDirectory();
        return dir;
    }

    void refreshUserPresets()
    {
        userPresetFiles.clear();
        const auto dir = getUserPresetDirectory();
        if (! dir.isDirectory())
            return;

        auto found = dir.findChildFiles (juce::File::findFiles, false, "*.vmpreset");
        found.sort();
        for (const auto& f : found)
            userPresetFiles.push_back (f);
    }

    [[nodiscard]] int getNumFactoryPresets() const noexcept { return kNumFactoryPresets; }
    [[nodiscard]] int getNumUserPresets() const noexcept { return static_cast<int> (userPresetFiles.size()); }
    [[nodiscard]] int getTotalPresets() const noexcept { return kNumFactoryPresets + getNumUserPresets(); }
    [[nodiscard]] int getCurrentPresetIndex() const noexcept { return currentIndex; }

    [[nodiscard]] juce::String getPresetName (int index) const
    {
        if (index >= 0 && index < kNumFactoryPresets)
            return kFactoryPresets[static_cast<size_t> (index)].name;

        const int userIdx = index - kNumFactoryPresets;
        if (userIdx >= 0 && userIdx < getNumUserPresets())
            return userPresetFiles[static_cast<size_t> (userIdx)].getFileNameWithoutExtension();

        return kFactoryPresets[0].name;
    }

    void loadPreset (int index)
    {
        const int total = juce::jmax (1, getTotalPresets());
        const int wrapped = ((index % total) + total) % total;
        currentIndex = wrapped;

        if (wrapped < kNumFactoryPresets)
        {
            const auto& preset = kFactoryPresets[static_cast<size_t> (wrapped)];
            setParam (Params::kDevice,      static_cast<float> (preset.device));
            setParam (Params::kBandwidth,   preset.bandwidth);
            setParam (Params::kDrive,       preset.drive);
            setParam (Params::kWobble,      preset.wobble);
            setParam (Params::kTexture,     preset.texture);
            setParam (Params::kTextureType, static_cast<float> (preset.textureType));
            setParam (Params::kSpace,       preset.space);
            setParam (Params::kDuck,        preset.duck);
            setParam (Params::kMix,         preset.mix);
            setParam (Params::kBypass,      0.0f);
            return;
        }

        const int userIdx = wrapped - kNumFactoryPresets;
        if (userIdx >= 0 && userIdx < getNumUserPresets())
            loadUserPresetFile (userPresetFiles[static_cast<size_t> (userIdx)]);
    }

    bool saveUserPreset (const juce::String& rawName)
    {
        const auto cleanName = juce::File::createLegalFileName (rawName.trim());
        if (cleanName.isEmpty())
            return false;

        const auto targetFile = getUserPresetDirectory().getChildFile (cleanName + ".vmpreset");
        auto state = apvts.copyState();
        state.setProperty ("presetName", cleanName, nullptr);

        if (const auto xml = state.createXml())
        {
            if (xml->writeTo (targetFile))
            {
                refreshUserPresets();
                for (int i = 0; i < getNumUserPresets(); ++i)
                {
                    if (userPresetFiles[static_cast<size_t> (i)] == targetFile)
                    {
                        currentIndex = kNumFactoryPresets + i;
                        break;
                    }
                }
                return true;
            }
        }
        return false;
    }

    void nextPreset() { loadPreset (currentIndex + 1); }
    void prevPreset() { loadPreset (currentIndex - 1); }

    void setCurrentIndexWithoutApplying (int index) noexcept
    {
        currentIndex = juce::jlimit (0, juce::jmax (0, getTotalPresets() - 1), index);
    }

private:
    void loadUserPresetFile (const juce::File& file)
    {
        if (! file.existsAsFile())
            return;

        if (const auto xml = juce::XmlDocument::parse (file))
        {
            if (xml->hasTagName (apvts.state.getType()))
                apvts.replaceState (juce::ValueTree::fromXml (*xml));
        }
    }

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
    std::vector<juce::File> userPresetFiles;
    int currentIndex = 0;
};

} // namespace vm
