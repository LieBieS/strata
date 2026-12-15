#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
constexpr double smoothingSeconds = 0.02;

bool isSettledAt(const juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative>& value,
                 float target)
{
    return ! value.isSmoothing() && juce::approximatelyEqual(value.getTargetValue(), target);
}

bool isSettledAt(const juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear>& value,
                 float target)
{
    return ! value.isSmoothing() && juce::approximatelyEqual(value.getTargetValue(), target);
}

template <typename SmoothedValueType>
void applySmoothedGain(juce::AudioBuffer<float>& buffer, SmoothedValueType& smoothedGain)
{
    if (smoothedGain.isSmoothing())
    {
        for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
        {
            const auto gain = smoothedGain.getNextValue();

            for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
                buffer.getWritePointer(channel)[sample] *= gain;
        }

        return;
    }

    const auto gain = smoothedGain.getNextValue();

    if (! juce::approximatelyEqual(gain, 1.0f))
        buffer.applyGain(gain);
}

strata::TPTShape shapeFromParameter(float value) noexcept
{
    const auto index = juce::jlimit(0, 7, juce::roundToInt(value));
    return static_cast<strata::TPTShape>(index);
}

int slopeFromParameter(float value) noexcept
{
    return (juce::jlimit(0, 7, juce::roundToInt(value)) + 1) * 6;
}

void encodeMidSide(juce::AudioBuffer<float>& buffer)
{
    if (buffer.getNumChannels() < 2)
        return;

    auto* left = buffer.getWritePointer(0);
    auto* right = buffer.getWritePointer(1);

    for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
    {
        const auto leftValue = left[sample];
        const auto rightValue = right[sample];
        left[sample] = (leftValue + rightValue) * 0.5f;
        right[sample] = (leftValue - rightValue) * 0.5f;
    }
}

void decodeMidSide(juce::AudioBuffer<float>& buffer)
{
    if (buffer.getNumChannels() < 2)
        return;

    auto* left = buffer.getWritePointer(0);
    auto* right = buffer.getWritePointer(1);

    for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
    {
        const auto mid = left[sample];
        const auto side = right[sample];
        left[sample] = mid + side;
        right[sample] = mid - side;
    }
}
}

StrataAudioProcessor::StrataAudioProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      parameters(*this, nullptr, "PARAMETERS", createParameterLayout())
{
    inputGainParameter = parameters.getRawParameterValue("inputGain");
    outputGainParameter = parameters.getRawParameterValue("outputGain");
    dryWetParameter = parameters.getRawParameterValue("dryWet");
    modeParameter = parameters.getRawParameterValue("mode");
    msEncodeParameter = parameters.getRawParameterValue("msEncode");
    for (std::size_t index = 0; index < strata::BandModel::maxBands; ++index)
    {
        const auto prefix = "band" + juce::String(index);
        bandActiveParameters[index] = parameters.getRawParameterValue(prefix + "Active");
        bandFrequencyParameters[index] = parameters.getRawParameterValue(prefix + "Frequency");
        bandGainParameters[index] = parameters.getRawParameterValue(prefix + "Gain");
        bandQParameters[index] = parameters.getRawParameterValue(prefix + "Q");
        bandShapeParameters[index] = parameters.getRawParameterValue(prefix + "Shape");
        bandSlopeParameters[index] = parameters.getRawParameterValue(prefix + "Slope");
        bandDynamicRangeParameters[index] = parameters.getRawParameterValue(prefix + "DynamicRange");
    }
}

juce::AudioProcessorValueTreeState::ParameterLayout StrataAudioProcessor::createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> layout;

    const auto gainRange = juce::NormalisableRange<float>(-24.0f, 24.0f);
    const auto gainAttributes = juce::AudioParameterFloatAttributes().withLabel("dB");

    layout.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("inputGain", 1), "Input Gain", gainRange, 0.0f, gainAttributes));
    layout.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("outputGain", 1), "Output Gain", gainRange, 0.0f, gainAttributes));
    layout.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("dryWet", 1), "Dry/Wet",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.1f), 100.0f,
        juce::AudioParameterFloatAttributes().withLabel("%")));
    layout.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID("mode", 1), "Processing Mode",
        juce::StringArray { "Minimum Phase", "Linear Phase", "Dynamic Phase" }, 0));
    layout.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID("msEncode", 1), "M/S Encode", false));

    auto bandFrequencyRange = juce::NormalisableRange<float>(20.0f, 20000.0f);
    bandFrequencyRange.setSkewForCentre(1000.0f);

    auto bandQRange = juce::NormalisableRange<float>(0.1f, 18.0f);
    bandQRange.setSkewForCentre(1.0f);

    for (int index = 0; index < static_cast<int>(strata::BandModel::maxBands); ++index)
    {
        const auto prefix = "band" + juce::String(index);
        const auto name = "Band " + juce::String(index + 1);

        layout.push_back(std::make_unique<juce::AudioParameterBool>(
            juce::ParameterID(prefix + "Active", 1), name + " Active", index == 0));
        layout.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID(prefix + "Frequency", 1), name + " Frequency", bandFrequencyRange, 1000.0f,
            juce::AudioParameterFloatAttributes().withLabel("Hz")));
        layout.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID(prefix + "Gain", 1), name + " Gain", gainRange, 0.0f, gainAttributes));
        layout.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID(prefix + "Q", 1), name + " Q", bandQRange, 1.0f));
        layout.push_back(std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID(prefix + "Shape", 1), name + " Shape",
            juce::StringArray { "Bell", "Low Shelf", "High Shelf", "Low Cut", "High Cut", "Notch", "Tilt", "Band Pass" }, 0));
        layout.push_back(std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID(prefix + "Slope", 1), name + " Slope",
            juce::StringArray { "6 dB/oct", "12 dB/oct", "18 dB/oct", "24 dB/oct", "30 dB/oct", "36 dB/oct", "42 dB/oct", "48 dB/oct" }, 1));
        layout.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID(prefix + "DynamicRange", 1), name + " Dynamic Range",
            juce::NormalisableRange<float>(-18.0f, 18.0f, 0.1f), 0.0f,
            juce::AudioParameterFloatAttributes().withLabel("dB")));
    }

    return { layout.begin(), layout.end() };
}

const juce::String StrataAudioProcessor::getName() const
{
    return JucePlugin_Name;
}

bool StrataAudioProcessor::acceptsMidi() const
{
    return false;
}

bool StrataAudioProcessor::producesMidi() const
{
    return false;
}

bool StrataAudioProcessor::isMidiEffect() const
{
    return false;
}

double StrataAudioProcessor::getTailLengthSeconds() const
{
    return 0.0;
}

int StrataAudioProcessor::getNumPrograms()
{
    return 1;
}

int StrataAudioProcessor::getCurrentProgram()
{
    return 0;
}

void StrataAudioProcessor::setCurrentProgram(int)
{
}

const juce::String StrataAudioProcessor::getProgramName(int)
{
    return {};
}

void StrataAudioProcessor::changeProgramName(int, const juce::String&)
{
}

void StrataAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    inputGainSmoothed.reset(sampleRate, smoothingSeconds);
    outputGainSmoothed.reset(sampleRate, smoothingSeconds);
    wetSmoothed.reset(sampleRate, smoothingSeconds);

    inputGainSmoothed.setCurrentAndTargetValue(
        juce::Decibels::decibelsToGain(inputGainParameter->load()));
    outputGainSmoothed.setCurrentAndTargetValue(
        juce::Decibels::decibelsToGain(outputGainParameter->load()));
    wetSmoothed.setCurrentAndTargetValue(dryWetParameter->load() / 100.0f);
    bands.prepare(sampleRate, samplesPerBlock);
    spectrumAnalyser.prepare(sampleRate);
    for (std::size_t index = 0; index < staticEqBands.size(); ++index)
    {
        staticEqBands[index].prepare(sampleRate, smoothingSeconds);
        staticEqBands[index].setCurrentAndTargetValues(shapeFromParameter(bandShapeParameters[index]->load()),
                                                       bandFrequencyParameters[index]->load(),
                                                       bandQParameters[index]->load(),
                                                       bandGainParameters[index]->load(),
                                                       slopeFromParameter(bandSlopeParameters[index]->load()));
    }

    dryBuffer.setSize(juce::jmax(1, getTotalNumOutputChannels()), samplesPerBlock, false, false, true);
}

void StrataAudioProcessor::releaseResources()
{
}

bool StrataAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    if (layouts.getMainOutputChannelSet() != juce::AudioChannelSet::mono()
        && layouts.getMainOutputChannelSet() != juce::AudioChannelSet::stereo())
        return false;

    return layouts.getMainOutputChannelSet() == layouts.getMainInputChannelSet();
}

void StrataAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    strata::BandModel::AudioCallbackScope audioCallbackScope(bands);
    bands.publishActiveBandMask();

    const auto totalNumInputChannels = getTotalNumInputChannels();
    const auto totalNumOutputChannels = getTotalNumOutputChannels();

    for (auto channel = totalNumInputChannels; channel < totalNumOutputChannels; ++channel)
        buffer.clear(channel, 0, buffer.getNumSamples());

    const auto inputGain = juce::Decibels::decibelsToGain(inputGainParameter->load());
    const auto outputGain = juce::Decibels::decibelsToGain(outputGainParameter->load());
    const auto wet = dryWetParameter->load() / 100.0f;
    const auto modeIndex = static_cast<int>(modeParameter->load());
    const auto msEncode = msEncodeParameter->load() >= 0.5f;

    inputGainSmoothed.setTargetValue(inputGain);
    outputGainSmoothed.setTargetValue(outputGain);
    wetSmoothed.setTargetValue(wet);

    const bool inputGainActive = ! isSettledAt(inputGainSmoothed, 1.0f);
    const bool outputGainActive = ! isSettledAt(outputGainSmoothed, 1.0f);
    const bool wetActive = ! isSettledAt(wetSmoothed, 1.0f);
    const bool midSideActive = msEncode && buffer.getNumChannels() >= 2;

    juce::ignoreUnused(modeIndex);

    if (inputGainActive)
        applySmoothedGain(buffer, inputGainSmoothed);

    if (wetActive)
    {
        const auto numChannels = juce::jmin(buffer.getNumChannels(), dryBuffer.getNumChannels());
        const auto numSamples = juce::jmin(buffer.getNumSamples(), dryBuffer.getNumSamples());

        for (int channel = 0; channel < numChannels; ++channel)
            dryBuffer.copyFrom(channel, 0, buffer, channel, 0, numSamples);
    }

    if (midSideActive)
        encodeMidSide(buffer);

    for (std::size_t index = 0; index < staticEqBands.size(); ++index)
    {
        const auto active = bandActiveParameters[index]->load(std::memory_order_relaxed) >= 0.5f;

        if (! active)
        {
            staticEqBands[index].processBlock(buffer, false);
            continue;
        }

        const auto gainDb = bandGainParameters[index]->load(std::memory_order_relaxed);

        staticEqBands[index].setTargetValues(shapeFromParameter(bandShapeParameters[index]->load(std::memory_order_relaxed)),
                                             bandFrequencyParameters[index]->load(std::memory_order_relaxed),
                                             bandQParameters[index]->load(std::memory_order_relaxed),
                                             gainDb,
                                             slopeFromParameter(bandSlopeParameters[index]->load(std::memory_order_relaxed)));

        if (! staticEqBands[index].requiresProcessing())
        {
            staticEqBands[index].processUnityBypass();
            continue;
        }

        staticEqBands[index].processBlock(buffer, true);
    }

    if (midSideActive)
        decodeMidSide(buffer);

    if (wetActive)
    {
        const auto numChannels = juce::jmin(buffer.getNumChannels(), dryBuffer.getNumChannels());
        const auto numSamples = juce::jmin(buffer.getNumSamples(), dryBuffer.getNumSamples());

        if (wetSmoothed.isSmoothing())
        {
            for (int sample = 0; sample < numSamples; ++sample)
            {
                const auto wetGain = wetSmoothed.getNextValue();
                const auto dryGain = 1.0f - wetGain;

                for (int channel = 0; channel < numChannels; ++channel)
                {
                    auto* output = buffer.getWritePointer(channel);
                    const auto dry = dryBuffer.getReadPointer(channel)[sample];
                    output[sample] = output[sample] * wetGain + dry * dryGain;
                }
            }
        }
        else
        {
            const auto wetGain = wetSmoothed.getNextValue();
            const auto dryGain = 1.0f - wetGain;

            for (int channel = 0; channel < numChannels; ++channel)
            {
                auto* output = buffer.getWritePointer(channel);
                const auto* dry = dryBuffer.getReadPointer(channel);

                for (int sample = 0; sample < numSamples; ++sample)
                    output[sample] = output[sample] * wetGain + dry[sample] * dryGain;
            }
        }
    }

    if (outputGainActive)
        applySmoothedGain(buffer, outputGainSmoothed);

    spectrumAnalyser.pushSamples(buffer);
}

int StrataAudioProcessor::addBand(const strata::BandSpec& spec)
{
    return bands.addBand(spec);
}

bool StrataAudioProcessor::removeBand(int index)
{
    return bands.removeBand(index);
}

bool StrataAudioProcessor::isBandActive(int index) const
{
    return bands.isBandActive(index);
}

std::uint32_t StrataAudioProcessor::activeBandMask() const
{
    return bands.activeBandMask();
}

strata::SpectrumAnalyser& StrataAudioProcessor::getSpectrumAnalyser()
{
    return spectrumAnalyser;
}

int StrataAudioProcessor::getNumVisualBands() const
{
    return static_cast<int>(strata::BandModel::maxBands);
}

strata::BandVisualState StrataAudioProcessor::getVisualBandState(int index) const
{
    if (index < 0 || index >= getNumVisualBands())
        return {};

    const auto slot = static_cast<std::size_t>(index);
    return {
        bandActiveParameters[slot]->load(std::memory_order_relaxed) >= 0.5f,
        bandFrequencyParameters[slot]->load(std::memory_order_relaxed),
        bandGainParameters[slot]->load(std::memory_order_relaxed),
        bandQParameters[slot]->load(std::memory_order_relaxed),
        shapeFromParameter(bandShapeParameters[slot]->load(std::memory_order_relaxed)),
        slopeFromParameter(bandSlopeParameters[slot]->load(std::memory_order_relaxed)),
        bandDynamicRangeParameters[slot]->load(std::memory_order_relaxed)
    };
}

double StrataAudioProcessor::getVisualSampleRate() const
{
    const auto rate = getSampleRate();
    return rate > 0.0 ? rate : 48000.0;
}

juce::String StrataAudioProcessor::bandParameterId(int index, const char* suffix) const
{
    return "band" + juce::String(index) + suffix;
}

juce::RangedAudioParameter* StrataAudioProcessor::bandParameter(int index, const char* suffix)
{
    if (index < 0 || index >= static_cast<int>(strata::BandModel::maxBands))
        return nullptr;

    return parameters.getParameter(bandParameterId(index, suffix));
}

void StrataAudioProcessor::setBandParameterValue(int index, const char* suffix, float value)
{
    if (auto* parameter = bandParameter(index, suffix))
        parameter->setValueNotifyingHost(parameter->convertTo0to1(value));
}

void StrataAudioProcessor::setBandParameterNormalised(int index, const char* suffix, float value)
{
    if (auto* parameter = bandParameter(index, suffix))
        parameter->setValueNotifyingHost(juce::jlimit(0.0f, 1.0f, value));
}

int StrataAudioProcessor::createPointBand(float frequencyHz, float gainDb)
{
    for (int index = 0; index < static_cast<int>(strata::BandModel::maxBands); ++index)
    {
        if (bandActiveParameters[static_cast<std::size_t>(index)]->load(std::memory_order_relaxed) >= 0.5f)
            continue;

        setBandParameterValue(index, "Shape", 0.0f);
        setBandParameterValue(index, "Slope", 1.0f);
        setBandParameterValue(index, "DynamicRange", 0.0f);
        setBandParameterValue(index, "Frequency", frequencyHz);
        setBandParameterValue(index, "Gain", gainDb);
        setBandParameterValue(index, "Q", 1.0f);
        setBandParameterNormalised(index, "Active", 1.0f);
        selectBand(index);
        return index;
    }

    return -1;
}

void StrataAudioProcessor::deleteBand(int index)
{
    if (index < 0 || index >= static_cast<int>(strata::BandModel::maxBands))
        return;

    setBandParameterNormalised(index, "Active", 0.0f);
}

void StrataAudioProcessor::selectBand(int index)
{
    selectedBand = index;
    selectedBandMask = index >= 0 && index < static_cast<int>(strata::BandModel::maxBands)
                       ? static_cast<std::uint32_t>(1) << index
                       : 0;
}

void StrataAudioProcessor::toggleBandSelection(int index)
{
    if (index < 0 || index >= static_cast<int>(strata::BandModel::maxBands))
        return;

    selectedBandMask ^= static_cast<std::uint32_t>(1) << index;

    if ((selectedBandMask & (static_cast<std::uint32_t>(1) << index)) != 0)
    {
        selectedBand = index;
        return;
    }

    selectedBand = -1;

    for (int candidate = 0; candidate < static_cast<int>(strata::BandModel::maxBands); ++candidate)
        if ((selectedBandMask & (static_cast<std::uint32_t>(1) << candidate)) != 0)
            selectedBand = candidate;
}

bool StrataAudioProcessor::isBandSelected(int index) const
{
    return index >= 0
           && index < static_cast<int>(strata::BandModel::maxBands)
           && (selectedBandMask & (static_cast<std::uint32_t>(1) << index)) != 0;
}

int StrataAudioProcessor::getSelectedBand() const
{
    return selectedBand;
}

void StrataAudioProcessor::setBandFrequency(int index, float frequencyHz)
{
    setBandParameterValue(index, "Frequency", frequencyHz);
}

void StrataAudioProcessor::setBandGain(int index, float gainDb)
{
    setBandParameterValue(index, "Gain", gainDb);
}

void StrataAudioProcessor::setBandQ(int index, float q)
{
    setBandParameterValue(index, "Q", q);
}

void StrataAudioProcessor::setBandShape(int index, strata::TPTShape shape)
{
    setBandParameterValue(index, "Shape", static_cast<float>(static_cast<int>(shape)));
}

void StrataAudioProcessor::setBandSlope(int index, int slopeDbPerOctave)
{
    const auto choiceIndex = juce::jlimit(0, 7, slopeDbPerOctave / 6 - 1);
    setBandParameterValue(index, "Slope", static_cast<float>(choiceIndex));
}

void StrataAudioProcessor::setBandDynamicRange(int index, float rangeDb)
{
    setBandParameterValue(index, "DynamicRange", rangeDb);
}

void StrataAudioProcessor::beginBandGesture(int index)
{
    for (const char* suffix : { "Frequency", "Gain", "Q", "DynamicRange" })
        if (auto* parameter = bandParameter(index, suffix))
            parameter->beginChangeGesture();
}

void StrataAudioProcessor::endBandGesture(int index)
{
    for (const char* suffix : { "Frequency", "Gain", "Q", "DynamicRange" })
        if (auto* parameter = bandParameter(index, suffix))
            parameter->endChangeGesture();
}

bool StrataAudioProcessor::hasEditor() const
{
    return true;
}

juce::AudioProcessorEditor* StrataAudioProcessor::createEditor()
{
    return new StrataAudioProcessorEditor(*this);
}

void StrataAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    if (auto xml = parameters.copyState().createXml())
        copyXmlToBinary(*xml, destData);
}

void StrataAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary(data, sizeInBytes))
        if (xml->hasTagName(parameters.state.getType()))
            parameters.replaceState(juce::ValueTree::fromXml(*xml));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new StrataAudioProcessor();
}
