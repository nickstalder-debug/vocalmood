#include "PluginProcessor.h"
#include "PluginEditor.h"

VocalMoodAudioProcessor::VocalMoodAudioProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "VocalMoodState", createParameterLayout()),
      presetManager (apvts)
{
    deviceParam      = apvts.getRawParameterValue (vm::Params::kDevice);
    bandwidthParam   = apvts.getRawParameterValue (vm::Params::kBandwidth);
    driveParam       = apvts.getRawParameterValue (vm::Params::kDrive);
    wobbleParam      = apvts.getRawParameterValue (vm::Params::kWobble);
    textureParam     = apvts.getRawParameterValue (vm::Params::kTexture);
    textureTypeParam = apvts.getRawParameterValue (vm::Params::kTextureType);
    spaceParam       = apvts.getRawParameterValue (vm::Params::kSpace);
    duckParam        = apvts.getRawParameterValue (vm::Params::kDuck);
    mixParam         = apvts.getRawParameterValue (vm::Params::kMix);
    bypassParam      = apvts.getRawParameterValue (vm::Params::kBypass);

    presetManager.loadPreset (0);
}

juce::AudioProcessorValueTreeState::ParameterLayout
VocalMoodAudioProcessor::createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;
    params.reserve (10);

    auto percentAttrs = juce::AudioParameterFloatAttributes()
        .withLabel ("%")
        .withStringFromValueFunction ([] (float value, int)
        {
            return juce::String (juce::roundToInt (value)) + "%";
        });

    params.push_back (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { vm::Params::kDevice, 1 },
        "Device",
        juce::StringArray { "TELEPHONE", "AM RADIO", "MEGAPHONE", "DICTAPHONE", "VINYL", "CASSETTE" },
        1));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { vm::Params::kBandwidth, 1 },
        "Character",
        juce::NormalisableRange<float> (0.0f, 100.0f, 0.1f),
        88.0f,
        percentAttrs));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { vm::Params::kDrive, 1 },
        "Drive",
        juce::NormalisableRange<float> (0.0f, 100.0f, 0.1f),
        46.0f,
        percentAttrs));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { vm::Params::kWobble, 1 },
        "Wobble",
        juce::NormalisableRange<float> (0.0f, 100.0f, 0.1f),
        16.0f,
        percentAttrs));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { vm::Params::kTexture, 1 },
        "Texture",
        juce::NormalisableRange<float> (0.0f, 100.0f, 0.1f),
        42.0f,
        percentAttrs));

    params.push_back (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { vm::Params::kTextureType, 1 },
        "Texture Type",
        juce::StringArray { "VINYL", "TAPE", "STATIC", "ROOM" },
        2));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { vm::Params::kSpace, 1 },
        "Space",
        juce::NormalisableRange<float> (0.0f, 100.0f, 0.1f),
        18.0f,
        percentAttrs));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { vm::Params::kDuck, 1 },
        "Duck",
        juce::NormalisableRange<float> (0.0f, 100.0f, 0.1f),
        38.0f,
        percentAttrs));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { vm::Params::kMix, 1 },
        "Mix",
        juce::NormalisableRange<float> (0.0f, 100.0f, 0.1f),
        100.0f,
        percentAttrs));

    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { vm::Params::kBypass, 1 },
        "Bypass",
        false));

    return { params.begin(), params.end() };
}

const juce::String VocalMoodAudioProcessor::getName() const { return JucePlugin_Name; }

bool VocalMoodAudioProcessor::acceptsMidi() const { return false; }
bool VocalMoodAudioProcessor::producesMidi() const { return false; }
bool VocalMoodAudioProcessor::isMidiEffect() const { return false; }
double VocalMoodAudioProcessor::getTailLengthSeconds() const { return 1.5; }

int VocalMoodAudioProcessor::getNumPrograms() { return presetManager.getTotalPresets(); }
int VocalMoodAudioProcessor::getCurrentProgram() { return presetManager.getCurrentPresetIndex(); }

void VocalMoodAudioProcessor::setCurrentProgram (int index)
{
    presetManager.loadPreset (index);
}

const juce::String VocalMoodAudioProcessor::getProgramName (int index)
{
    return presetManager.getPresetName (index);
}

void VocalMoodAudioProcessor::changeProgramName (int, const juce::String&) {}

void VocalMoodAudioProcessor::prepareToPlay (double sampleRate, int /*samplesPerBlock*/)
{
    const double safeRate = juce::jmax (8000.0, sampleRate);
    dspEngine.prepare (safeRate);

    constexpr double rampSec = 0.025;
    bandwidthSmooth.reset   (safeRate, rampSec);
    driveSmooth.reset       (safeRate, rampSec);
    wobbleSmooth.reset      (safeRate, rampSec);
    textureSmooth.reset     (safeRate, rampSec);
    spaceSmooth.reset       (safeRate, rampSec);
    duckSmooth.reset        (safeRate, rampSec);
    mixSmooth.reset         (safeRate, rampSec);
    bypassSmooth.reset      (safeRate, 0.015);
    textureGateSmooth.reset (safeRate, 0.045);

    standaloneHoldSamples = juce::jmax (1, static_cast<int> (std::round (0.5 * safeRate)));
    standaloneHoldCounter = 0;

    bandwidthSmooth.setCurrentAndTargetValue   (bandwidthParam->load (std::memory_order_relaxed) * 0.01f);
    driveSmooth.setCurrentAndTargetValue       (driveParam->load (std::memory_order_relaxed) * 0.01f);
    wobbleSmooth.setCurrentAndTargetValue      (wobbleParam->load (std::memory_order_relaxed) * 0.01f);
    textureSmooth.setCurrentAndTargetValue     (textureParam->load (std::memory_order_relaxed) * 0.01f);
    spaceSmooth.setCurrentAndTargetValue       (spaceParam->load (std::memory_order_relaxed) * 0.01f);
    duckSmooth.setCurrentAndTargetValue        (duckParam->load (std::memory_order_relaxed) * 0.01f);
    mixSmooth.setCurrentAndTargetValue         (mixParam->load (std::memory_order_relaxed) * 0.01f);
    bypassSmooth.setCurrentAndTargetValue      (bypassParam->load (std::memory_order_relaxed) >= 0.5f ? 1.0f : 0.0f);
    textureGateSmooth.setCurrentAndTargetValue (0.0f);
}

void VocalMoodAudioProcessor::releaseResources()
{
    dspEngine.reset();
}

#ifndef JucePlugin_PreferredChannelConfigurations
bool VocalMoodAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto mainOut = layouts.getMainOutputChannelSet();
    const auto mainIn  = layouts.getMainInputChannelSet();

    if (mainOut != juce::AudioChannelSet::mono() && mainOut != juce::AudioChannelSet::stereo())
        return false;

    if (mainIn != juce::AudioChannelSet::mono() && mainIn != juce::AudioChannelSet::stereo())
        return false;

    if (mainIn == juce::AudioChannelSet::stereo() && mainOut == juce::AudioChannelSet::mono())
        return false;

    return true;
}
#endif

void VocalMoodAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer,
                                            juce::MidiBuffer& midiMessages)
{
    juce::ignoreUnused (midiMessages);
    juce::ScopedNoDenormals noDenormals;

    const int numSamples = buffer.getNumSamples();
    if (numSamples <= 0)
        return;

    const int totalNumInputChannels  = getTotalNumInputChannels();
    const int totalNumOutputChannels = getTotalNumOutputChannels();

    for (int ch = totalNumInputChannels; ch < totalNumOutputChannels; ++ch)
        buffer.clear (ch, 0, numSamples);

    if (totalNumInputChannels == 0 || totalNumOutputChannels == 0)
        return;

    bandwidthSmooth.setTargetValue (bandwidthParam->load (std::memory_order_relaxed) * 0.01f);
    driveSmooth.setTargetValue     (driveParam->load (std::memory_order_relaxed) * 0.01f);
    wobbleSmooth.setTargetValue    (wobbleParam->load (std::memory_order_relaxed) * 0.01f);
    textureSmooth.setTargetValue   (textureParam->load (std::memory_order_relaxed) * 0.01f);
    spaceSmooth.setTargetValue     (spaceParam->load (std::memory_order_relaxed) * 0.01f);
    duckSmooth.setTargetValue      (duckParam->load (std::memory_order_relaxed) * 0.01f);
    mixSmooth.setTargetValue       (mixParam->load (std::memory_order_relaxed) * 0.01f);
    bypassSmooth.setTargetValue    (bypassParam->load (std::memory_order_relaxed) >= 0.5f ? 1.0f : 0.0f);

    const int devIdx = juce::jlimit (0, 5, juce::roundToInt (deviceParam->load (std::memory_order_relaxed)));
    const int texIdx = juce::jlimit (0, 3, juce::roundToInt (textureTypeParam->load (std::memory_order_relaxed)));

    vm::dsp::MoodParams moodParams;
    moodParams.device      = static_cast<vm::dsp::DeviceModel> (devIdx);
    moodParams.textureType = static_cast<vm::dsp::TextureType> (texIdx);

    const bool hasStereoIn  = (totalNumInputChannels >= 2);
    const bool hasStereoOut = (totalNumOutputChannels >= 2);

    float* chL = buffer.getWritePointer (0);
    float* chR = hasStereoOut ? buffer.getWritePointer (1) : nullptr;
    const float* inRPtr = hasStereoIn ? buffer.getReadPointer (1) : chL;

    // Transport-gated procedural noise (silent when DAW is stopped; audio-gated in Standalone)
    bool hasHostTransport = false;
    bool allowTexture = false;
    if (auto* ph = getPlayHead())
    {
        if (const auto pos = ph->getPosition())
        {
            hasHostTransport = true;
            allowTexture = pos->getIsPlaying() || pos->getIsRecording();
        }
    }

    if (! hasHostTransport)
    {
        float preInPeak = 0.0f;
        for (int i = 0; i < numSamples; ++i)
            preInPeak = juce::jmax (preInPeak, juce::jmax (std::abs (chL[i]), std::abs (inRPtr[i])));

        if (preInPeak > 0.004f)
            standaloneHoldCounter = standaloneHoldSamples;
        else if (standaloneHoldCounter > 0)
            standaloneHoldCounter = juce::jmax (0, standaloneHoldCounter - numSamples);

        allowTexture = (standaloneHoldCounter > 0);
    }

    textureGateSmooth.setTargetValue (allowTexture ? 1.0f : 0.0f);

    float blockInPeak = 0.0f;
    float blockOutPeak = 0.0f;
    float blockTexPeak = 0.0f;
    float blockDuckPeak = 0.0f;

    for (int i = 0; i < numSamples; ++i)
    {
        const float inL = chL[i];
        const float inR = inRPtr[i];

        moodParams.bandwidth = bandwidthSmooth.getNextValue();
        moodParams.drive     = driveSmooth.getNextValue();
        moodParams.wobble    = wobbleSmooth.getNextValue();
        moodParams.texture   = textureSmooth.getNextValue() * textureGateSmooth.getNextValue();
        moodParams.space     = spaceSmooth.getNextValue();
        moodParams.duck      = duckSmooth.getNextValue();
        moodParams.mix       = mixSmooth.getNextValue();
        const float bypassBlend = bypassSmooth.getNextValue();

        float outL = inL;
        float outR = inR;
        const auto tel = dspEngine.processSample (inL, inR, moodParams, bypassBlend, outL, outR);

        if (hasStereoOut)
        {
            chL[i] = outL;
            chR[i] = outR;
        }
        else
        {
            chL[i] = 0.5f * (outL + outR);
        }

        blockInPeak   = juce::jmax (blockInPeak,   juce::jmax (std::abs (inL),  std::abs (inR)));
        blockOutPeak  = juce::jmax (blockOutPeak,  juce::jmax (std::abs (outL), std::abs (outR)));
        blockTexPeak  = juce::jmax (blockTexPeak,  tel.textureLevel);
        blockDuckPeak = juce::jmax (blockDuckPeak, tel.duckReduction);
    }

    inputLevelMeter.store    (blockInPeak,   std::memory_order_relaxed);
    outputLevelMeter.store   (blockOutPeak,  std::memory_order_relaxed);
    textureLevelMeter.store  (blockTexPeak,  std::memory_order_relaxed);
    duckReductionMeter.store (blockDuckPeak, std::memory_order_relaxed);
}

bool VocalMoodAudioProcessor::hasEditor() const { return true; }

juce::AudioProcessorEditor* VocalMoodAudioProcessor::createEditor()
{
    return new VocalMoodAudioProcessorEditor (*this);
}

void VocalMoodAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty ("activePreset", presetManager.getCurrentPresetIndex(), nullptr);

    if (const auto xml = state.createXml())
        copyXmlToBinary (*xml, destData);
}

void VocalMoodAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (const auto xml = getXmlFromBinary (data, sizeInBytes))
    {
        if (xml->hasTagName (apvts.state.getType()))
        {
            auto tree = juce::ValueTree::fromXml (*xml);
            const int savedPreset = static_cast<int> (tree.getProperty ("activePreset", 0));
            apvts.replaceState (tree);
            presetManager.setCurrentIndexWithoutApplying (savedPreset);
        }
    }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new VocalMoodAudioProcessor();
}
