#include "PluginProcessor.h"
#include "PluginEditor.h"

#include <limits>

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

float lookaheadMsFromParameter(float value) noexcept
{
    constexpr float lookaheadMs[] = { 0.0f, 1.0f, 5.0f, 10.0f, 20.0f };
    return lookaheadMs[static_cast<std::size_t>(juce::jlimit(0, 4, juce::roundToInt(value)))];
}

strata::SaturationModel saturationModelFromParameter(float value) noexcept
{
    return static_cast<strata::SaturationModel>(juce::jlimit(0, 2, juce::roundToInt(value)));
}

int saturationFactorFromParameter(float value) noexcept
{
    constexpr int factors[] = { 2, 4, 8 };
    return factors[static_cast<std::size_t>(juce::jlimit(0, 2, juce::roundToInt(value)))];
}

enum class BandRouting
{
    stereo,
    mid,
    side,
    left,
    right
};

BandRouting routingFromParameter(float value) noexcept
{
    return static_cast<BandRouting>(juce::jlimit(0, 4, juce::roundToInt(value)));
}

bool routingUsesMidSide(BandRouting routing) noexcept
{
    return routing == BandRouting::mid || routing == BandRouting::side;
}

bool routingUsesLeftRight(BandRouting routing) noexcept
{
    return routing == BandRouting::left || routing == BandRouting::right;
}

int routedChannel(BandRouting routing) noexcept
{
    if (routing == BandRouting::mid || routing == BandRouting::left)
        return 0;

    if (routing == BandRouting::side || routing == BandRouting::right)
        return 1;

    return -1;
}

void encodeMidSide(juce::AudioBuffer<float>& buffer, int numSamples)
{
    if (buffer.getNumChannels() < 2)
        return;

    auto* left = buffer.getWritePointer(0);
    auto* right = buffer.getWritePointer(1);

    for (int sample = 0; sample < numSamples; ++sample)
    {
        const auto leftValue = left[sample];
        const auto rightValue = right[sample];
        left[sample] = (leftValue + rightValue) * 0.5f;
        right[sample] = (leftValue - rightValue) * 0.5f;
    }
}

void decodeMidSide(juce::AudioBuffer<float>& buffer, int numSamples)
{
    if (buffer.getNumChannels() < 2)
        return;

    auto* left = buffer.getWritePointer(0);
    auto* right = buffer.getWritePointer(1);

    for (int sample = 0; sample < numSamples; ++sample)
    {
        const auto mid = left[sample];
        const auto side = right[sample];
        left[sample] = mid + side;
        right[sample] = mid - side;
    }
}

void transformToRoutingDomain(juce::AudioBuffer<float>& buffer,
                              BandRouting routing,
                              bool processingMidSide,
                              int numSamples)
{
    if (routingUsesMidSide(routing) && ! processingMidSide)
        encodeMidSide(buffer, numSamples);
    else if (routingUsesLeftRight(routing) && processingMidSide)
        decodeMidSide(buffer, numSamples);
}

void transformFromRoutingDomain(juce::AudioBuffer<float>& buffer,
                                BandRouting routing,
                                bool processingMidSide,
                                int numSamples)
{
    if (routingUsesMidSide(routing) && ! processingMidSide)
        decodeMidSide(buffer, numSamples);
    else if (routingUsesLeftRight(routing) && processingMidSide)
        encodeMidSide(buffer, numSamples);
}

void clearUnroutedChannel(juce::AudioBuffer<float>& buffer, BandRouting routing, int numSamples)
{
    const auto channelToKeep = routedChannel(routing);

    if (channelToKeep < 0 || buffer.getNumChannels() < 2)
        return;

    buffer.clear(1 - channelToKeep, 0, numSamples);
}

float measureMeanSquare(const juce::AudioBuffer<float>& buffer, int numSamples) noexcept
{
    const auto channels = juce::jmin(buffer.getNumChannels(), 2);
    const auto samples = juce::jmin(buffer.getNumSamples(), numSamples);

    if (channels <= 0 || samples <= 0)
        return 0.0f;

    auto sumSquares = 0.0;

    for (int channel = 0; channel < channels; ++channel)
    {
        const auto* data = buffer.getReadPointer(channel);

        for (int sample = 0; sample < samples; ++sample)
        {
            const auto value = static_cast<double>(data[sample]);
            sumSquares += value * value;
        }
    }

    return static_cast<float>(sumSquares / static_cast<double>(channels * samples));
}
}

class StateSnapshotUndoableAction final : public juce::UndoableAction
{
public:
    StateSnapshotUndoableAction(StrataAudioProcessor& processorToUse,
                                juce::ValueTree beforeState,
                                juce::ValueTree afterState)
        : processor(processorToUse), before(std::move(beforeState)), after(std::move(afterState))
    {
    }

    bool perform() override
    {
        if (skipInitialPerform)
        {
            skipInitialPerform = false;
            return true;
        }

        processor.applyValueTreeState(after);
        return true;
    }

    bool undo() override
    {
        processor.applyValueTreeState(before);
        return true;
    }

    int getSizeInUnits() override { return 10; }

private:
    StrataAudioProcessor& processor;
    juce::ValueTree before;
    juce::ValueTree after;
    bool skipInitialPerform = true;
};

StrataAudioProcessor::StrataAudioProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withInput("Sidechain", juce::AudioChannelSet::stereo(), false)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      parameters(*this, nullptr, "PARAMETERS", createParameterLayout())
{
    inputGainParameter = parameters.getRawParameterValue("inputGain");
    outputGainParameter = parameters.getRawParameterValue("outputGain");
    dryWetParameter = parameters.getRawParameterValue("dryWet");
    modeParameter = parameters.getRawParameterValue("mode");
    msEncodeParameter = parameters.getRawParameterValue("msEncode");
    analyserPostParameter = parameters.getRawParameterValue("analyserPost");
    bypassParameter = parameters.getRawParameterValue("bypass");
    gainMatchBypassParameter = parameters.getRawParameterValue("gainMatchBypass");
    linearPhaseResolutionParameter = parameters.getRawParameterValue("linearPhaseResolution");
    parameterBandIndices.fill(-1);
    parameterKinds.fill(BandParameterKind::none);
    parametersByIndex.fill(nullptr);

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
        bandTypeParameters[index] = parameters.getRawParameterValue(prefix + "Type");
        bandLowFrequencyParameters[index] = parameters.getRawParameterValue(prefix + "LowFrequency");
        bandHighFrequencyParameters[index] = parameters.getRawParameterValue(prefix + "HighFrequency");
        bandDynamicsModeParameters[index] = parameters.getRawParameterValue(prefix + "DynamicsMode");
        bandThresholdParameters[index] = parameters.getRawParameterValue(prefix + "Threshold");
        bandRatioParameters[index] = parameters.getRawParameterValue(prefix + "Ratio");
        bandKneeParameters[index] = parameters.getRawParameterValue(prefix + "Knee");
        bandAttackParameters[index] = parameters.getRawParameterValue(prefix + "Attack");
        bandReleaseParameters[index] = parameters.getRawParameterValue(prefix + "Release");
        bandAutoReleaseParameters[index] = parameters.getRawParameterValue(prefix + "AutoRelease");
        bandRangeParameters[index] = parameters.getRawParameterValue(prefix + "Range");
        bandDetectorParameters[index] = parameters.getRawParameterValue(prefix + "Detector");
        bandLookaheadParameters[index] = parameters.getRawParameterValue(prefix + "Lookahead");
        bandRoutingParameters[index] = parameters.getRawParameterValue(prefix + "Routing");
        bandDirectionParameters[index] = parameters.getRawParameterValue(prefix + "Direction");
        bandSidechainParameters[index] = parameters.getRawParameterValue(prefix + "Sidechain");
        bandAuditionParameters[index] = parameters.getRawParameterValue(prefix + "Audition");
        bandMuteParameters[index] = parameters.getRawParameterValue(prefix + "Mute");
        bandSoloParameters[index] = parameters.getRawParameterValue(prefix + "Solo");
        bandBypassParameters[index] = parameters.getRawParameterValue(prefix + "Bypass");
        bandOutputGainParameters[index] = parameters.getRawParameterValue(prefix + "OutputGain");
        bandLimiterParameters[index] = parameters.getRawParameterValue(prefix + "Limiter");
        bandSaturationEnabledParameters[index] = parameters.getRawParameterValue(prefix + "SaturationEnabled");
        bandSaturationModelParameters[index] = parameters.getRawParameterValue(prefix + "SaturationModel");
        bandSaturationDriveParameters[index] = parameters.getRawParameterValue(prefix + "SaturationDrive");
        bandSaturationMixParameters[index] = parameters.getRawParameterValue(prefix + "SaturationMix");
        bandSaturationOversamplingParameters[index] = parameters.getRawParameterValue(prefix + "SaturationOversampling");
    }

    for (std::size_t index = 0; index < strata::BandModel::maxBands; ++index)
    {
        const std::array<std::pair<const char*, BandParameterKind>, 6> mirrored {
            std::pair { "Active", BandParameterKind::active },
            std::pair { "Gain", BandParameterKind::gain },
            std::pair { "Shape", BandParameterKind::shape },
            std::pair { "Type", BandParameterKind::type },
            std::pair { "DynamicsMode", BandParameterKind::dynamicsMode },
            std::pair { "SaturationEnabled", BandParameterKind::latency }
        };

        for (const auto& [suffix, kind] : mirrored)
        {
            auto* parameter = bandParameter(static_cast<int>(index), suffix);

            if (parameter == nullptr)
                continue;

            const auto parameterIndex = parameter->getParameterIndex();

            if (parameterIndex < 0 || parameterIndex >= maximumParameterIndices)
                continue;

            parameterBandIndices[static_cast<std::size_t>(parameterIndex)] = static_cast<int>(index);
            parameterKinds[static_cast<std::size_t>(parameterIndex)] = kind;
            parametersByIndex[static_cast<std::size_t>(parameterIndex)] = parameter;
            parameter->addListener(this);
        }

        updateCachedBandBits(static_cast<int>(index));
    }

    presetManager.setFactoryPresets(createFactoryPresetDefinitions());
    resetCompareStates();
}

StrataAudioProcessor::~StrataAudioProcessor()
{
    for (auto* parameter : parametersByIndex)
        if (parameter != nullptr)
            parameter->removeListener(this);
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
    layout.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID("analyserPost", 1), "Analyser Post", true));
    layout.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID("bypass", 1), "Bypass", false));
    layout.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID("gainMatchBypass", 1), "Gain Match Bypass", true));
    layout.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID("linearPhaseResolution", 1), "Linear Phase Resolution",
        juce::StringArray { "1025 taps", "2049 taps", "4097 taps" }, 1));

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
        layout.push_back(std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID(prefix + "Type", 1), name + " Type",
            juce::StringArray { "Point", "Region" }, 0));
        layout.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID(prefix + "LowFrequency", 1), name + " Low Frequency", bandFrequencyRange, 20.0f,
            juce::AudioParameterFloatAttributes().withLabel("Hz")));
        layout.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID(prefix + "HighFrequency", 1), name + " High Frequency", bandFrequencyRange, 20000.0f,
            juce::AudioParameterFloatAttributes().withLabel("Hz")));
        layout.push_back(std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID(prefix + "DynamicsMode", 1), name + " Dynamics Mode",
            juce::StringArray { "Off", "DynEQ", "Full" }, 0));
        layout.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID(prefix + "Threshold", 1), name + " Threshold",
            juce::NormalisableRange<float>(-60.0f, 0.0f, 0.1f), -24.0f,
            juce::AudioParameterFloatAttributes().withLabel("dB")));
        auto ratioRange = juce::NormalisableRange<float>(0.25f, 20.0f);
        ratioRange.setSkewForCentre(4.0f);
        layout.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID(prefix + "Ratio", 1), name + " Ratio", ratioRange, 4.0f));
        layout.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID(prefix + "Knee", 1), name + " Knee",
            juce::NormalisableRange<float>(0.0f, 24.0f, 0.1f), 6.0f,
            juce::AudioParameterFloatAttributes().withLabel("dB")));
        auto attackRange = juce::NormalisableRange<float>(0.1f, 100.0f);
        attackRange.setSkewForCentre(10.0f);
        layout.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID(prefix + "Attack", 1), name + " Attack", attackRange, 10.0f,
            juce::AudioParameterFloatAttributes().withLabel("ms")));
        auto releaseRange = juce::NormalisableRange<float>(10.0f, 2000.0f);
        releaseRange.setSkewForCentre(100.0f);
        layout.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID(prefix + "Release", 1), name + " Release", releaseRange, 100.0f,
            juce::AudioParameterFloatAttributes().withLabel("ms")));
        layout.push_back(std::make_unique<juce::AudioParameterBool>(
            juce::ParameterID(prefix + "AutoRelease", 1), name + " Auto Release", false));
        layout.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID(prefix + "Range", 1), name + " Range",
            juce::NormalisableRange<float>(0.0f, 60.0f, 0.1f), 60.0f,
            juce::AudioParameterFloatAttributes().withLabel("dB")));
        layout.push_back(std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID(prefix + "Detector", 1), name + " Detector",
            juce::StringArray { "Peak", "RMS" }, 0));
        layout.push_back(std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID(prefix + "Lookahead", 1), name + " Lookahead",
            juce::StringArray { "0 ms", "1 ms", "5 ms", "10 ms", "20 ms" }, 0));
        layout.push_back(std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID(prefix + "Routing", 1), name + " Routing",
            juce::StringArray { "Stereo", "Mid", "Side", "Left", "Right" }, 0));
        layout.push_back(std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID(prefix + "Direction", 1), name + " Direction",
            juce::StringArray { "Downward", "Upward" }, 0));
        layout.push_back(std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID(prefix + "Sidechain", 1), name + " Sidechain",
            juce::StringArray { "Internal", "External" }, 0));
        layout.push_back(std::make_unique<juce::AudioParameterBool>(
            juce::ParameterID(prefix + "Audition", 1), name + " Audition", false));
        layout.push_back(std::make_unique<juce::AudioParameterBool>(
            juce::ParameterID(prefix + "Mute", 1), name + " Mute", false));
        layout.push_back(std::make_unique<juce::AudioParameterBool>(
            juce::ParameterID(prefix + "Solo", 1), name + " Solo", false));
        layout.push_back(std::make_unique<juce::AudioParameterBool>(
            juce::ParameterID(prefix + "Bypass", 1), name + " Bypass", false));
        layout.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID(prefix + "OutputGain", 1), name + " Output Gain", gainRange, 0.0f, gainAttributes));
        layout.push_back(std::make_unique<juce::AudioParameterBool>(
            juce::ParameterID(prefix + "Limiter", 1), name + " Limiter", false));
        layout.push_back(std::make_unique<juce::AudioParameterBool>(
            juce::ParameterID(prefix + "SaturationEnabled", 1), name + " Saturation Enabled", false));
        layout.push_back(std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID(prefix + "SaturationModel", 1), name + " Saturation Model",
            juce::StringArray { "Clean", "Tube", "Tape" }, 0));
        layout.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID(prefix + "SaturationDrive", 1), name + " Saturation Drive",
            juce::NormalisableRange<float>(0.0f, 24.0f, 0.1f), 0.0f, gainAttributes));
        layout.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID(prefix + "SaturationMix", 1), name + " Saturation Mix",
            juce::NormalisableRange<float>(0.0f, 100.0f, 0.1f), 100.0f,
            juce::AudioParameterFloatAttributes().withLabel("%")));
        layout.push_back(std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID(prefix + "SaturationOversampling", 1), name + " Saturation Oversampling",
            juce::StringArray { "2x", "4x", "8x" }, 0));
    }

    return { layout.begin(), layout.end() };
}

void StrataAudioProcessor::setParameterValueForFactory(const char* parameterId, float value)
{
    if (auto* parameter = parameters.getParameter(parameterId))
        parameter->setValueNotifyingHost(parameter->convertTo0to1(value));
}

std::vector<strata::FactoryPresetDefinition> StrataAudioProcessor::createFactoryPresetDefinitions()
{
    std::vector<strata::FactoryPresetDefinition> definitions;
    const auto defaultState = parameters.copyState();
    definitions.push_back({ "Init", defaultState.createCopy() });

    setParameterValueForFactory("band0Shape", 2.0f);
    setParameterValueForFactory("band0Frequency", 3500.0f);
    setParameterValueForFactory("band0Q", 0.8f);
    setParameterValueForFactory("band0Gain", 2.2f);
    definitions.push_back({ "Presence Lift", parameters.copyState() });

    parameters.replaceState(defaultState.createCopy());
    setParameterValueForFactory("band0Type", 1.0f);
    setParameterValueForFactory("band0LowFrequency", 70.0f);
    setParameterValueForFactory("band0HighFrequency", 240.0f);
    setParameterValueForFactory("band0DynamicsMode", 2.0f);
    setParameterValueForFactory("band0Threshold", -18.0f);
    setParameterValueForFactory("band0Ratio", 2.0f);
    setParameterValueForFactory("band0Attack", 8.0f);
    setParameterValueForFactory("band0Release", 140.0f);
    definitions.push_back({ "Low Control", parameters.copyState() });

    parameters.replaceState(defaultState.createCopy());
    return definitions;
}

void StrataAudioProcessor::resetCompareStates()
{
    const auto currentState = parameters.copyState();
    compareStates[0] = currentState.createCopy();
    compareStates[1] = currentState.createCopy();
    activeCompareSlot = 0;
}

juce::ValueTree StrataAudioProcessor::copyParameterState()
{
    return parameters.copyState();
}

void StrataAudioProcessor::refreshCachedBandBits() noexcept
{
    for (int index = 0; index < static_cast<int>(strata::BandModel::maxBands); ++index)
        updateCachedBandBits(index);
}

bool StrataAudioProcessor::usesAnyDynamics(int changedBandIndex,
                                           BandParameterKind changedKind,
                                           float changedValue) const noexcept
{
    for (std::size_t index = 0; index < regionDynamicsBands.size(); ++index)
    {
        const auto isChangedBand = static_cast<int>(index) == changedBandIndex;
        const auto activeValue = isChangedBand && changedKind == BandParameterKind::active
                                 ? changedValue
                                 : bandActiveParameters[index]->load(std::memory_order_relaxed);
        const auto dynamicsModeValue = isChangedBand && changedKind == BandParameterKind::dynamicsMode
                                       ? changedValue
                                       : bandDynamicsModeParameters[index]->load(std::memory_order_relaxed);
        const auto bypassed = bandBypassParameters[index]->load(std::memory_order_relaxed) >= 0.5f;
        const auto active = activeValue >= 0.5f;
        const auto dynamicsEnabled = juce::roundToInt(dynamicsModeValue) != 0;

        if (active && dynamicsEnabled && ! bypassed)
            return true;
    }

    return false;
}

bool StrataAudioProcessor::usesAnySaturation(int changedBandIndex,
                                             BandParameterKind changedKind,
                                             float changedValue) const noexcept
{
    for (std::size_t index = 0; index < saturationProcessors.size(); ++index)
    {
        const auto isChangedBand = static_cast<int>(index) == changedBandIndex;
        const auto activeValue = isChangedBand && changedKind == BandParameterKind::active
                                 ? changedValue
                                 : bandActiveParameters[index]->load(std::memory_order_relaxed);
        const auto enabledValue = isChangedBand && changedKind == BandParameterKind::latency
                                  ? changedValue
                                  : bandSaturationEnabledParameters[index]->load(std::memory_order_relaxed);
        const auto bypassed = bandBypassParameters[index]->load(std::memory_order_relaxed) >= 0.5f;
        const auto active = activeValue >= 0.5f;
        const auto enabled = enabledValue >= 0.5f;

        if (active && enabled && ! bypassed)
            return true;
    }

    return false;
}

bool StrataAudioProcessor::usesLinearPhaseMode() const noexcept
{
    return juce::roundToInt(modeParameter->load(std::memory_order_relaxed)) == 1;
}

int StrataAudioProcessor::linearPhaseTapsFromParameter() const noexcept
{
    constexpr int tapCounts[] = { 1025, 2049, 4097 };
    const auto index = juce::jlimit(0, 2, juce::roundToInt(linearPhaseResolutionParameter->load(std::memory_order_relaxed)));
    return tapCounts[static_cast<std::size_t>(index)];
}

int StrataAudioProcessor::linearLatencySamplesForTaps(int numTaps) const noexcept
{
    return (numTaps - 1) / 2 + strata::linearphase::partitionSize;
}

int StrataAudioProcessor::latencySamplesForConfiguration(bool linearPhase, int taps) const noexcept
{
    return lookaheadLatencySamples + preparedSaturationLatencySamples.load(std::memory_order_relaxed)
           + (linearPhase ? linearLatencySamplesForTaps(taps) : 0);
}

void StrataAudioProcessor::commitModeTransition() noexcept
{
    currentProcessingMode = pendingProcessingMode;
    currentLinearPhaseTaps = pendingLinearPhaseTaps;
    setLatencySamples(latencySamplesForConfiguration(currentProcessingMode == 1, currentLinearPhaseTaps));
    modeTransitionCommitted = true;
}

void StrataAudioProcessor::refreshLatencyConfiguration(int changedBandIndex,
                                                       BandParameterKind changedKind,
                                                       float changedValue)
{
    const auto rate = preparedSampleRate > 0.0 ? preparedSampleRate : getSampleRate();

    if (rate <= 0.0)
        return;

    maximumDynamicsLookaheadSamples = static_cast<int>(std::lround(rate * 0.02));
    lookaheadLatencySamples = usesAnyDynamics(changedBandIndex, changedKind, changedValue)
                              ? maximumDynamicsLookaheadSamples
                              : 0;
    preparedSaturationLatencySamples.store(usesAnySaturation(changedBandIndex, changedKind, changedValue)
                                           ? strata::BandSaturationProcessor::maximumLatencySamples
                                           : 0,
                                           std::memory_order_relaxed);

    if (modeTransitionPosition < 0)
        setLatencySamples(latencySamplesForConfiguration(currentProcessingMode == 1, currentLinearPhaseTaps));
}

void StrataAudioProcessor::applyValueTreeState(const juce::ValueTree& state)
{
    if (! state.isValid() || ! state.hasType(parameters.state.getType()))
        return;

    parameters.replaceState(state.createCopy());
    refreshCachedBandBits();
    refreshLatencyConfiguration();
}

void StrataAudioProcessor::beginUndoCapture()
{
    if (undoGestureDepth == 0)
        undoGestureStartState = parameters.copyState();

    ++undoGestureDepth;
}

void StrataAudioProcessor::endUndoCapture(const juce::String& transactionName)
{
    if (undoGestureDepth <= 0)
        return;

    --undoGestureDepth;

    if (undoGestureDepth != 0)
        return;

    const auto afterState = parameters.copyState();

    if (undoGestureStartState.isValid() && ! undoGestureStartState.isEquivalentTo(afterState))
    {
        undoManager.beginNewTransaction(transactionName);
        undoManager.perform(new StateSnapshotUndoableAction(*this,
                                                            undoGestureStartState.createCopy(),
                                                            afterState.createCopy()),
                            transactionName);
    }

    undoGestureStartState = {};
    refreshLatencyConfiguration();
}

void StrataAudioProcessor::setGlobalParameterValue(const char* parameterId, float value)
{
    if (auto* parameter = parameters.getParameter(parameterId))
        parameter->setValueNotifyingHost(parameter->convertTo0to1(value));
}

void StrataAudioProcessor::setGlobalParameterNormalised(const char* parameterId, float value)
{
    if (auto* parameter = parameters.getParameter(parameterId))
        parameter->setValueNotifyingHost(juce::jlimit(0.0f, 1.0f, value));
}

void StrataAudioProcessor::setInputGainDb(float value)
{
    performUndoableEdit("Input gain", [this, value] { setGlobalParameterValue("inputGain", value); });
}

void StrataAudioProcessor::setOutputGainDb(float value)
{
    performUndoableEdit("Output gain", [this, value] { setGlobalParameterValue("outputGain", value); });
}

void StrataAudioProcessor::setDryWetPercent(float value)
{
    performUndoableEdit("Dry/wet", [this, value] { setGlobalParameterValue("dryWet", value); });
}

void StrataAudioProcessor::setProcessingMode(int modeIndex)
{
    performUndoableEdit("Processing mode", [this, modeIndex]
    {
        setGlobalParameterValue("mode", static_cast<float>(juce::jlimit(0, 2, modeIndex)));
    });
}

void StrataAudioProcessor::setLinearPhaseResolution(int resolutionIndex)
{
    performUndoableEdit("Linear phase resolution", [this, resolutionIndex]
    {
        setGlobalParameterValue("linearPhaseResolution", static_cast<float>(juce::jlimit(0, 2, resolutionIndex)));
    });
}

void StrataAudioProcessor::setMidSideEncode(bool enabled)
{
    performUndoableEdit("L/R or M/S domain", [this, enabled]
    {
        setGlobalParameterNormalised("msEncode", enabled ? 1.0f : 0.0f);
    });
}

void StrataAudioProcessor::setAnalyserPost(bool enabled)
{
    performUndoableEdit("Analyser pre/post", [this, enabled]
    {
        setGlobalParameterNormalised("analyserPost", enabled ? 1.0f : 0.0f);
    });
}

void StrataAudioProcessor::setBypassed(bool enabled)
{
    performUndoableEdit("Bypass", [this, enabled]
    {
        setGlobalParameterNormalised("bypass", enabled ? 1.0f : 0.0f);
    });
}

void StrataAudioProcessor::setGainMatchBypass(bool enabled)
{
    performUndoableEdit("Gain matched bypass", [this, enabled]
    {
        setGlobalParameterNormalised("gainMatchBypass", enabled ? 1.0f : 0.0f);
    });
}

void StrataAudioProcessor::beginGlobalGesture()
{
    beginUndoCapture();
}

void StrataAudioProcessor::endGlobalGesture()
{
    endUndoCapture("Global control");
}

float StrataAudioProcessor::getInputGainDb() const
{
    return inputGainParameter->load(std::memory_order_relaxed);
}

float StrataAudioProcessor::getOutputGainDb() const
{
    return outputGainParameter->load(std::memory_order_relaxed);
}

float StrataAudioProcessor::getDryWetPercent() const
{
    return dryWetParameter->load(std::memory_order_relaxed);
}

int StrataAudioProcessor::getProcessingMode() const
{
    return juce::roundToInt(modeParameter->load(std::memory_order_relaxed));
}

int StrataAudioProcessor::getLinearPhaseResolution() const
{
    return juce::roundToInt(linearPhaseResolutionParameter->load(std::memory_order_relaxed));
}

bool StrataAudioProcessor::isMidSideEncodeEnabled() const
{
    return msEncodeParameter->load(std::memory_order_relaxed) >= 0.5f;
}

bool StrataAudioProcessor::isAnalyserPostEnabled() const
{
    return analyserPostParameter->load(std::memory_order_relaxed) >= 0.5f;
}

bool StrataAudioProcessor::isBypassed() const
{
    return bypassParameter->load(std::memory_order_relaxed) >= 0.5f;
}

bool StrataAudioProcessor::isGainMatchBypassEnabled() const
{
    return gainMatchBypassParameter->load(std::memory_order_relaxed) >= 0.5f;
}

double StrataAudioProcessor::getCpuLoadPercentage() const
{
    return static_cast<double>(cpuLoadPercentage.load(std::memory_order_relaxed));
}

int StrataAudioProcessor::getLatencySampleCount() const
{
    return getLatencySamples();
}

double StrataAudioProcessor::getSampleRateForReadouts() const
{
    return preparedSampleRate > 0.0 ? preparedSampleRate : getSampleRate();
}

int StrataAudioProcessor::getOversamplingFactor() const
{
    auto factor = 1;

    for (std::size_t index = 0; index < bandSaturationEnabledParameters.size(); ++index)
        if (bandActiveParameters[index]->load(std::memory_order_relaxed) >= 0.5f
            && bandSaturationEnabledParameters[index]->load(std::memory_order_relaxed) >= 0.5f)
            factor = juce::jmax(factor, saturationFactorFromParameter(
                bandSaturationOversamplingParameters[index]->load(std::memory_order_relaxed)));

    return factor;
}

juce::String StrataAudioProcessor::getProcessingModeStatus() const
{
    switch (getProcessingMode())
    {
        case 0: return "Minimum Phase";
        case 1: return "Linear Phase";
        case 2: return "Dynamic Phase unavailable";
        default: return "Minimum Phase";
    }
}

int StrataAudioProcessor::getPlaybackLatencySampleCount() const
{
    return getLatencySamples();
}

bool StrataAudioProcessor::supportsModeSwitching() const
{
    return true;
}

bool StrataAudioProcessor::supportsDynamicProcessing() const
{
    return true;
}

bool StrataAudioProcessor::undo()
{
    return undoManager.undo();
}

bool StrataAudioProcessor::redo()
{
    return undoManager.redo();
}

bool StrataAudioProcessor::canUndo() const
{
    return undoManager.canUndo();
}

bool StrataAudioProcessor::canRedo() const
{
    return undoManager.canRedo();
}

juce::String StrataAudioProcessor::getUndoDescription() const
{
    return undoManager.getUndoDescription();
}

juce::String StrataAudioProcessor::getRedoDescription() const
{
    return undoManager.getRedoDescription();
}

void StrataAudioProcessor::toggleAB()
{
    compareStates[static_cast<std::size_t>(activeCompareSlot)] = parameters.copyState();
    activeCompareSlot = 1 - activeCompareSlot;
    applyValueTreeState(compareStates[static_cast<std::size_t>(activeCompareSlot)]);
    undoManager.clearUndoHistory();
    currentPresetName = {};
}

int StrataAudioProcessor::getActiveCompareSlot() const
{
    return activeCompareSlot;
}

void StrataAudioProcessor::scanPresets()
{
    presetManager.scanPresets();
}

const std::vector<strata::PresetInfo>& StrataAudioProcessor::getPresetList() const
{
    return presetManager.getPresets();
}

juce::Result StrataAudioProcessor::loadPreset(const juce::File& file)
{
    juce::ValueTree state;
    juce::String presetName;
    const auto result = presetManager.loadPreset(file, state, &presetName);

    if (result.failed())
        return result;

    applyValueTreeState(state);
    undoManager.clearUndoHistory();
    resetCompareStates();
    currentPresetName = presetName;
    return juce::Result::ok();
}

juce::Result StrataAudioProcessor::saveUserPreset(const juce::String& name)
{
    const auto result = presetManager.saveUserPreset(parameters.copyState(), name);

    if (result.wasOk())
        currentPresetName = strata::PresetManager::sanitisePresetName(name);

    return result;
}

juce::String StrataAudioProcessor::getCurrentPresetName() const
{
    return currentPresetName;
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
    preparedSampleRate = sampleRate;
    millisecondsPerSample = 1000.0 / sampleRate;
    levelSmoothingAmount = static_cast<float>(juce::jlimit(0.01, 1.0, samplesPerBlock / sampleRate * 10.0));
    inputGainSmoothed.reset(sampleRate, smoothingSeconds);
    outputGainSmoothed.reset(sampleRate, smoothingSeconds);
    wetSmoothed.reset(sampleRate, smoothingSeconds);
    bypassMixSmoothed.reset(sampleRate, smoothingSeconds);
    bypassCompensationSmoothed.reset(sampleRate, smoothingSeconds);

    inputGainSmoothed.setCurrentAndTargetValue(juce::Decibels::decibelsToGain(inputGainParameter->load()));
    outputGainSmoothed.setCurrentAndTargetValue(juce::Decibels::decibelsToGain(outputGainParameter->load()));
    wetSmoothed.setCurrentAndTargetValue(dryWetParameter->load() / 100.0f);
    bypassMixSmoothed.setCurrentAndTargetValue(bypassParameter->load(std::memory_order_relaxed) >= 0.5f ? 1.0f : 0.0f);
    bypassCompensationSmoothed.setCurrentAndTargetValue(1.0f);
    bands.prepare(sampleRate, samplesPerBlock);
    spectrumAnalyser.prepare(sampleRate);

    for (std::size_t index = 0; index < pointDynamicsBands.size(); ++index)
    {
        pointDynamicsBands[index].prepare(sampleRate, smoothingSeconds);
        pointDynamicsBands[index].setCurrentAndTargetSettings(pointSettingsForBand(static_cast<int>(index)));
        regionDynamicsBands[index].prepare(sampleRate, smoothingSeconds);
        regionDynamicsBands[index].reset();
        auto& saturation = saturationProcessors[index];
        saturation.prepare(sampleRate, samplesPerBlock);
        saturation.setTargetParameters(saturationModelFromParameter(bandSaturationModelParameters[index]->load(std::memory_order_relaxed)),
                                       bandSaturationDriveParameters[index]->load(std::memory_order_relaxed),
                                       bandSaturationMixParameters[index]->load(std::memory_order_relaxed),
                                       saturationFactorFromParameter(bandSaturationOversamplingParameters[index]->load(std::memory_order_relaxed)),
                                       bandSaturationEnabledParameters[index]->load(std::memory_order_relaxed) >= 0.5f);
        saturation.snapToTargets();
        saturation.reset();
    }

    const auto processingChannels = juce::jmax(1, juce::jmin(2, getTotalNumOutputChannels()));
    inputBuffer.setSize(processingChannels, samplesPerBlock, false, false, true);
    dryBuffer.setSize(processingChannels, samplesPerBlock, false, false, true);
    regionInputBuffer.setSize(processingChannels, samplesPerBlock, false, false, true);
    detectorInputBuffer.setSize(processingChannels, samplesPerBlock, false, false, true);
    untouchedBuffer.setSize(processingChannels, samplesPerBlock, false, false, true);
    regionSourceBuffer.setSize(processingChannels, samplesPerBlock, false, false, true);
    pointDetectorBuffer.setSize(processingChannels, samplesPerBlock, false, false, true);
    auditionBuffer.setSize(processingChannels, samplesPerBlock, false, false, true);
    sidechainInputBuffer.setSize(processingChannels, samplesPerBlock, false, false, true);
    linearInputBuffer.setSize(processingChannels, samplesPerBlock, false, false, true);
    pointWorkBuffer.setSize(processingChannels, samplesPerBlock, false, false, true);
    pointReferenceBuffer.setSize(processingChannels, samplesPerBlock, false, false, true);
    saturationProcessedBuffer.setSize(processingChannels, samplesPerBlock, false, false, true);
    saturationReferenceBuffer.setSize(processingChannels, samplesPerBlock, false, false, true);
    saturationDeltaBuffer.setSize(processingChannels, samplesPerBlock, false, false, true);

    for (auto& buffer : regionBandBuffers)
        buffer.setSize(processingChannels, samplesPerBlock, false, false, true);

    for (auto& buffer : regionDetectorBuffers)
        buffer.setSize(processingChannels, samplesPerBlock, false, false, true);

    maximumDynamicsLookaheadSamples = static_cast<int>(std::lround(sampleRate * 0.02));
    currentProcessingMode = usesLinearPhaseMode() ? 1 : 0;
    pendingProcessingMode = currentProcessingMode;
    currentLinearPhaseTaps = linearPhaseTapsFromParameter();
    pendingLinearPhaseTaps = currentLinearPhaseTaps;
    modeTransitionPosition = -1;
    modeTransitionCommitted = true;
    modeCrossfadeSamples = juce::jmin(samplesPerBlock, juce::jmax(32, static_cast<int>(std::lround(sampleRate * 0.005))));
    lookaheadLatencySamples = 0;
    preparedSaturationLatencySamples.store(0, std::memory_order_relaxed);
    refreshLatencyConfiguration();

    const auto maximumLatencySamples = maximumDynamicsLookaheadSamples
                                       + linearLatencySamplesForTaps(strata::linearphase::maximumTaps)
                                       + strata::BandSaturationProcessor::maximumLatencySamples;
    lookaheadDelayLine.prepare(processingChannels, maximumLatencySamples, samplesPerBlock);
    sidechainDelayLine.prepare(processingChannels, maximumLatencySamples, samplesPerBlock);
    bypassDelayLine.prepare(processingChannels, maximumLatencySamples, samplesPerBlock);
    inputLevelMeanSquare = 0.0f;
    outputLevelMeanSquare = 0.0f;
    measuredBypassCompensation = 1.0f;
    smoothedCpuLoad = 0.0;
    cpuLoadPercentage.store(0.0f, std::memory_order_relaxed);
}

void StrataAudioProcessor::releaseResources()
{
}

bool StrataAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    if (layouts.getMainOutputChannelSet() != juce::AudioChannelSet::mono()
        && layouts.getMainOutputChannelSet() != juce::AudioChannelSet::stereo())
        return false;

    if (layouts.getMainOutputChannelSet() != layouts.getMainInputChannelSet())
        return false;

    if (layouts.getNumChannels(true, 1) > 0
        && layouts.getChannelSet(true, 1) != juce::AudioChannelSet::mono()
        && layouts.getChannelSet(true, 1) != juce::AudioChannelSet::stereo())
        return false;

    return true;
}

void StrataAudioProcessor::parameterValueChanged(int parameterIndex, float newValue)
{
    if (parameterIndex < 0 || parameterIndex >= maximumParameterIndices)
        return;

    const auto bandIndex = parameterBandIndices[static_cast<std::size_t>(parameterIndex)];
    const auto kind = parameterKinds[static_cast<std::size_t>(parameterIndex)];

    if (bandIndex < 0 || kind == BandParameterKind::none)
        return;

    const auto* parameter = parametersByIndex[static_cast<std::size_t>(parameterIndex)];
    const auto denormalisedValue = parameter != nullptr ? parameter->convertFrom0to1(newValue) : newValue;
    updateCachedBandBits(bandIndex, kind, denormalisedValue);

    if (kind == BandParameterKind::active || kind == BandParameterKind::type
        || kind == BandParameterKind::dynamicsMode || kind == BandParameterKind::latency)
        refreshLatencyConfiguration(bandIndex, kind, denormalisedValue);
}

void StrataAudioProcessor::parameterGestureChanged(int, bool)
{
}

void StrataAudioProcessor::updateCachedBandBits(int index,
                                                BandParameterKind changedKind,
                                                float changedValue) noexcept
{
    if (index < 0 || index >= static_cast<int>(strata::BandModel::maxBands))
        return;

    const auto slot = static_cast<std::size_t>(index);
    const auto bit = static_cast<std::uint32_t>(1) << slot;
    const auto activeValue = changedKind == BandParameterKind::active
                             ? changedValue
                             : bandActiveParameters[slot]->load(std::memory_order_relaxed);
    const auto typeValue = changedKind == BandParameterKind::type
                           ? changedValue
                           : bandTypeParameters[slot]->load(std::memory_order_relaxed);
    const auto shapeValue = changedKind == BandParameterKind::shape
                            ? changedValue
                            : bandShapeParameters[slot]->load(std::memory_order_relaxed);
    const auto gainDb = changedKind == BandParameterKind::gain
                        ? changedValue
                        : bandGainParameters[slot]->load(std::memory_order_relaxed);
    const auto active = activeValue >= 0.5f;
    const auto isRegion = juce::roundToInt(typeValue) == 1;
    const auto shape = shapeFromParameter(shapeValue);
    const auto shapeIsNonUnity = shape == strata::TPTShape::lowCut
                                 || shape == strata::TPTShape::highCut
                                 || shape == strata::TPTShape::notch
                                 || shape == strata::TPTShape::bandPass;
    const auto staticParametersNeedProcessing = active && ! isRegion
                                                && (shapeIsNonUnity || std::abs(gainDb) > 0.0001f);

    if (active)
        cachedActiveBandBits.fetch_or(bit, std::memory_order_relaxed);
    else
        cachedActiveBandBits.fetch_and(~bit, std::memory_order_relaxed);

    if (active && isRegion)
        cachedRegionBandBits.fetch_or(bit, std::memory_order_relaxed);
    else
        cachedRegionBandBits.fetch_and(~bit, std::memory_order_relaxed);

    if (staticParametersNeedProcessing)
        cachedStaticParameterBits.fetch_or(bit, std::memory_order_relaxed);
    else
        cachedStaticParameterBits.fetch_and(~bit, std::memory_order_relaxed);
}

strata::RegionDynamicsSettings StrataAudioProcessor::regionSettingsForBand(int index) const noexcept
{
    const auto slot = static_cast<std::size_t>(index);
    strata::RegionDynamicsSettings settings;
    settings.lowFrequencyHz = bandLowFrequencyParameters[slot]->load(std::memory_order_relaxed);
    settings.highFrequencyHz = bandHighFrequencyParameters[slot]->load(std::memory_order_relaxed);
    settings.lowSlopeDbPerOctave = slopeFromParameter(bandSlopeParameters[slot]->load(std::memory_order_relaxed));
    settings.highSlopeDbPerOctave = settings.lowSlopeDbPerOctave;
    settings.staticGainDb = bandGainParameters[slot]->load(std::memory_order_relaxed);
    settings.thresholdDb = bandThresholdParameters[slot]->load(std::memory_order_relaxed);
    settings.ratio = bandRatioParameters[slot]->load(std::memory_order_relaxed);
    settings.kneeDb = bandKneeParameters[slot]->load(std::memory_order_relaxed);
    settings.attackMs = bandAttackParameters[slot]->load(std::memory_order_relaxed);
    settings.releaseMs = bandReleaseParameters[slot]->load(std::memory_order_relaxed);
    settings.autoRelease = bandAutoReleaseParameters[slot]->load(std::memory_order_relaxed) >= 0.5f;
    settings.rangeDb = bandRangeParameters[slot]->load(std::memory_order_relaxed);
    settings.dynamicRangeDb = bandDynamicRangeParameters[slot]->load(std::memory_order_relaxed);
    settings.outputGainDb = bandOutputGainParameters[slot]->load(std::memory_order_relaxed);
    settings.detectorMode = juce::roundToInt(bandDetectorParameters[slot]->load(std::memory_order_relaxed)) == 1
                            ? strata::DetectorMode::rms
                            : strata::DetectorMode::peak;
    settings.direction = juce::roundToInt(bandDirectionParameters[slot]->load(std::memory_order_relaxed)) == 1
                         ? strata::DynamicsDirection::upward
                         : strata::DynamicsDirection::downward;
    settings.dynamicsMode = juce::roundToInt(bandDynamicsModeParameters[slot]->load(std::memory_order_relaxed));
    settings.dynamicsEnabled = settings.dynamicsMode != 0;
    settings.bypassed = bandBypassParameters[slot]->load(std::memory_order_relaxed) >= 0.5f;
    settings.muted = bandMuteParameters[slot]->load(std::memory_order_relaxed) >= 0.5f;
    settings.soloed = bandSoloParameters[slot]->load(std::memory_order_relaxed) >= 0.5f;
    settings.audition = bandAuditionParameters[slot]->load(std::memory_order_relaxed) >= 0.5f;
    settings.externalSidechain = juce::roundToInt(bandSidechainParameters[slot]->load(std::memory_order_relaxed)) == 1;

    if (bandLimiterParameters[slot]->load(std::memory_order_relaxed) >= 0.5f)
    {
        settings.ratio = std::numeric_limits<float>::infinity();
        settings.direction = strata::DynamicsDirection::downward;
    }

    settings.linearPhaseTaps = currentLinearPhaseTaps > 0 ? currentLinearPhaseTaps : 2049;
    return settings;
}

strata::PointDynamicsSettings StrataAudioProcessor::pointSettingsForBand(int index) const noexcept
{
    const auto slot = static_cast<std::size_t>(index);
    strata::PointDynamicsSettings settings;
    settings.shape = shapeFromParameter(bandShapeParameters[slot]->load(std::memory_order_relaxed));
    settings.frequencyHz = bandFrequencyParameters[slot]->load(std::memory_order_relaxed);
    settings.q = bandQParameters[slot]->load(std::memory_order_relaxed);
    settings.slopeDbPerOctave = slopeFromParameter(bandSlopeParameters[slot]->load(std::memory_order_relaxed));
    settings.staticGainDb = bandGainParameters[slot]->load(std::memory_order_relaxed);
    settings.dynamicRangeDb = bandDynamicRangeParameters[slot]->load(std::memory_order_relaxed);
    settings.thresholdDb = bandThresholdParameters[slot]->load(std::memory_order_relaxed);
    settings.ratio = bandRatioParameters[slot]->load(std::memory_order_relaxed);
    settings.kneeDb = bandKneeParameters[slot]->load(std::memory_order_relaxed);
    settings.attackMs = bandAttackParameters[slot]->load(std::memory_order_relaxed);
    settings.releaseMs = bandReleaseParameters[slot]->load(std::memory_order_relaxed);
    settings.autoRelease = bandAutoReleaseParameters[slot]->load(std::memory_order_relaxed) >= 0.5f;
    settings.rangeDb = bandRangeParameters[slot]->load(std::memory_order_relaxed);
    settings.outputGainDb = bandOutputGainParameters[slot]->load(std::memory_order_relaxed);
    settings.detectorMode = juce::roundToInt(bandDetectorParameters[slot]->load(std::memory_order_relaxed)) == 1
                            ? strata::DetectorMode::rms
                            : strata::DetectorMode::peak;
    settings.direction = juce::roundToInt(bandDirectionParameters[slot]->load(std::memory_order_relaxed)) == 1
                         ? strata::DynamicsDirection::upward
                         : strata::DynamicsDirection::downward;
    settings.dynamicsMode = juce::roundToInt(bandDynamicsModeParameters[slot]->load(std::memory_order_relaxed));
    settings.bypassed = bandBypassParameters[slot]->load(std::memory_order_relaxed) >= 0.5f;
    settings.muted = bandMuteParameters[slot]->load(std::memory_order_relaxed) >= 0.5f;
    settings.soloed = bandSoloParameters[slot]->load(std::memory_order_relaxed) >= 0.5f;
    settings.audition = bandAuditionParameters[slot]->load(std::memory_order_relaxed) >= 0.5f;
    settings.externalSidechain = juce::roundToInt(bandSidechainParameters[slot]->load(std::memory_order_relaxed)) == 1;

    if (bandLimiterParameters[slot]->load(std::memory_order_relaxed) >= 0.5f)
    {
        settings.ratio = std::numeric_limits<float>::infinity();
        settings.direction = strata::DynamicsDirection::downward;
    }

    return settings;
}

void StrataAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    strata::BandModel::AudioCallbackScope audioCallbackScope(bands);
    bands.publishActiveBandMask();

    auto mainBuffer = getBusBuffer(buffer, true, 0);
    const auto numSamples = mainBuffer.getNumSamples();
    const auto numChannels = juce::jmin(mainBuffer.getNumChannels(), regionInputBuffer.getNumChannels());

    for (int channel = 0; channel < numChannels; ++channel)
        inputBuffer.copyFrom(channel, 0, mainBuffer, channel, 0, numSamples);

    bypassDelayLine.writeBlock(inputBuffer);

    const auto startTime = juce::Time::getHighResolutionTicks();

    if (analyserPostParameter->load(std::memory_order_relaxed) < 0.5f)
        spectrumAnalyser.pushSamples(mainBuffer);

    const auto inputGain = juce::Decibels::decibelsToGain(inputGainParameter->load());
    const auto outputGain = juce::Decibels::decibelsToGain(outputGainParameter->load());
    const auto wet = dryWetParameter->load() / 100.0f;
    const auto msEncode = msEncodeParameter->load() >= 0.5f;

    inputGainSmoothed.setTargetValue(inputGain);
    outputGainSmoothed.setTargetValue(outputGain);
    wetSmoothed.setTargetValue(wet);
    bypassMixSmoothed.setTargetValue(bypassParameter->load(std::memory_order_relaxed) >= 0.5f ? 1.0f : 0.0f);

    const bool inputGainActive = ! isSettledAt(inputGainSmoothed, 1.0f);
    const bool outputGainActive = ! isSettledAt(outputGainSmoothed, 1.0f);
    const bool wetActive = ! isSettledAt(wetSmoothed, 1.0f);
    const bool midSideActive = msEncode && mainBuffer.getNumChannels() >= 2;

    const auto targetProcessingMode = usesLinearPhaseMode() ? 1 : 0;
    const auto targetLinearPhaseTaps = linearPhaseTapsFromParameter();

    if (targetProcessingMode == 0 && currentProcessingMode == 0 && modeTransitionPosition < 0)
    {
        pendingProcessingMode = 0;
        pendingLinearPhaseTaps = targetLinearPhaseTaps;
        currentLinearPhaseTaps = targetLinearPhaseTaps;
    }
    else if (targetProcessingMode != pendingProcessingMode || targetLinearPhaseTaps != pendingLinearPhaseTaps)
    {
        pendingProcessingMode = targetProcessingMode;
        pendingLinearPhaseTaps = targetLinearPhaseTaps;

        if (modeTransitionPosition < 0)
        {
            modeTransitionPosition = 0;
            modeTransitionCommitted = false;
        }
    }
    else if (modeTransitionPosition < 0
             && (pendingProcessingMode != currentProcessingMode || pendingLinearPhaseTaps != currentLinearPhaseTaps))
    {
        modeTransitionPosition = 0;
        modeTransitionCommitted = false;
    }

    const auto linearPhaseActive = currentProcessingMode == 1;
    const auto linearLatencySamples = linearPhaseActive ? linearLatencySamplesForTaps(currentLinearPhaseTaps) : 0;
    const auto saturationLatencySamples = preparedSaturationLatencySamples.load(std::memory_order_relaxed);
    const auto totalLatencySamples = getLatencySamples();

    const auto activeBandBits = cachedActiveBandBits.load(std::memory_order_relaxed);
    const auto regionBandBits = cachedRegionBandBits.load(std::memory_order_relaxed);
    auto regionSoloActive = false;
    auto pointSoloActive = false;
    auto auditionActive = false;

    for (std::size_t index = 0; index < pointDynamicsBands.size(); ++index)
    {
        const auto bit = static_cast<std::uint32_t>(1) << index;

        if ((activeBandBits & bit) == 0)
            continue;

        const auto dynamicsEnabled = juce::roundToInt(bandDynamicsModeParameters[index]->load(std::memory_order_relaxed)) != 0;
        const auto bypassed = bandBypassParameters[index]->load(std::memory_order_relaxed) >= 0.5f;
        const auto soloed = bandSoloParameters[index]->load(std::memory_order_relaxed) >= 0.5f;
        const auto isRegion = (regionBandBits & bit) != 0;

        auditionActive = auditionActive || (dynamicsEnabled && ! bypassed
                                            && bandAuditionParameters[index]->load(std::memory_order_relaxed) >= 0.5f);

        if (soloed && ! bypassed)
        {
            regionSoloActive = regionSoloActive || isRegion;
            pointSoloActive = pointSoloActive || ! isRegion;
        }
    }

    const auto soloActive = regionSoloActive || pointSoloActive;
    const auto* sidechainBus = getBus(true, 1);
    const auto externalSidechainAvailable = sidechainBus != nullptr
                                            && sidechainBus->isEnabled()
                                            && getChannelCountOfBus(true, 1) > 0;

    if (externalSidechainAvailable)
    {
        auto sidechainBuffer = getBusBuffer(buffer, true, 1);
        const auto sidechainChannels = sidechainBuffer.getNumChannels();

        for (int channel = 0; channel < numChannels; ++channel)
        {
            const auto sourceChannel = juce::jmin(channel, sidechainChannels - 1);
            sidechainInputBuffer.copyFrom(channel, 0, sidechainBuffer, sourceChannel, 0, numSamples);
        }

        sidechainDelayLine.writeBlock(sidechainInputBuffer);
    }

    if (inputGainActive)
        applySmoothedGain(mainBuffer, inputGainSmoothed);

    lookaheadDelayLine.writeBlock(mainBuffer);

    if (totalLatencySamples > 0)
        lookaheadDelayLine.readBlock(totalLatencySamples, mainBuffer, numSamples);

    if (wetActive)
    {
        const auto dryChannels = juce::jmin(mainBuffer.getNumChannels(), dryBuffer.getNumChannels());
        const auto drySamples = juce::jmin(numSamples, dryBuffer.getNumSamples());

        for (int channel = 0; channel < dryChannels; ++channel)
            dryBuffer.copyFrom(channel, 0, mainBuffer, channel, 0, drySamples);
    }

    if (midSideActive)
        encodeMidSide(mainBuffer, numSamples);

    for (int channel = 0; channel < numChannels; ++channel)
        regionSourceBuffer.copyFrom(channel, 0, mainBuffer, channel, 0, numSamples);

    if (auditionActive)
        auditionBuffer.clear(0, numSamples);

    if (soloActive)
        for (int channel = 0; channel < numChannels; ++channel)
            mainBuffer.clear(channel, 0, numSamples);

    const auto hasActiveRegion = (activeBandBits & regionBandBits) != 0;

    if (hasActiveRegion)
    {
        for (std::size_t index = 0; index < regionDynamicsBands.size(); ++index)
        {
            const auto bit = static_cast<std::uint32_t>(1) << index;

            if ((activeBandBits & bit) == 0 || (regionBandBits & bit) == 0)
                continue;

            auto& regionBand = regionDynamicsBands[index];
            auto& regionBuffer = regionBandBuffers[index];
            auto& detectorBuffer = regionDetectorBuffers[index];
            const auto settings = regionSettingsForBand(static_cast<int>(index));

            if (settings.bypassed)
                continue;

            const auto audibleSolo = soloActive && settings.soloed;

            if (soloActive && ! audibleSolo)
                continue;

            auto& saturation = saturationProcessors[index];
            saturation.setTargetParameters(saturationModelFromParameter(bandSaturationModelParameters[index]->load(std::memory_order_relaxed)),
                                           bandSaturationDriveParameters[index]->load(std::memory_order_relaxed),
                                           bandSaturationMixParameters[index]->load(std::memory_order_relaxed),
                                           saturationFactorFromParameter(bandSaturationOversamplingParameters[index]->load(std::memory_order_relaxed)),
                                           bandSaturationEnabledParameters[index]->load(std::memory_order_relaxed) >= 0.5f);
            const auto saturationActive = saturation.requiresProcessing();
            const auto extractionDelaySamples = lookaheadLatencySamples + (saturationActive ? 0 : saturationLatencySamples);

            lookaheadDelayLine.readBlock(extractionDelaySamples, regionInputBuffer, numSamples);

            if (midSideActive)
                encodeMidSide(regionInputBuffer, numSamples);

            regionBand.setSettings(settings);
            const auto routing = routingFromParameter(bandRoutingParameters[index]->load(std::memory_order_relaxed));
            transformToRoutingDomain(regionInputBuffer, routing, midSideActive, numSamples);
            clearUnroutedChannel(regionInputBuffer, routing, numSamples);

            const auto lookaheadMs = lookaheadMsFromParameter(bandLookaheadParameters[index]->load(std::memory_order_relaxed));
            const auto lookaheadSamples = static_cast<int>(std::lround(getSampleRate() * lookaheadMs / 1000.0f));
            const auto detectorDelaySamples = extractionDelaySamples - std::min(lookaheadSamples, extractionDelaySamples);
            const auto useAdvancedDetector = extractionDelaySamples > 0 && detectorDelaySamples < extractionDelaySamples;
            const auto useExternalSidechain = settings.externalSidechain && externalSidechainAvailable;

            if (useExternalSidechain)
            {
                sidechainDelayLine.readBlock(detectorDelaySamples, detectorInputBuffer, numSamples);

                if (midSideActive)
                    encodeMidSide(detectorInputBuffer, numSamples);

                transformToRoutingDomain(detectorInputBuffer, routing, midSideActive, numSamples);
                clearUnroutedChannel(detectorInputBuffer, routing, numSamples);
            }
            else if (useAdvancedDetector)
            {
                lookaheadDelayLine.readBlock(detectorDelaySamples, detectorInputBuffer, numSamples);

                if (midSideActive)
                    encodeMidSide(detectorInputBuffer, numSamples);

                transformToRoutingDomain(detectorInputBuffer, routing, midSideActive, numSamples);
                clearUnroutedChannel(detectorInputBuffer, routing, numSamples);
            }

            const auto& detectorInput = useExternalSidechain || useAdvancedDetector ? detectorInputBuffer : regionInputBuffer;
            regionBand.extractBlock(regionInputBuffer, regionBuffer,
                                    detectorInput, detectorBuffer,
                                    numSamples, linearPhaseActive);

            for (int channel = 0; channel < numChannels; ++channel)
                untouchedBuffer.copyFrom(channel, 0, regionBuffer, channel, 0, numSamples);

            const auto effectivelyMuted = settings.muted && ! audibleSolo;

            if (! effectivelyMuted)
                regionBand.processBlock(detectorBuffer, regionBuffer, numSamples);

            if (settings.audition)
            {
                transformFromRoutingDomain(detectorBuffer, routing, midSideActive, numSamples);

                for (int channel = 0; channel < numChannels; ++channel)
                {
                    auto* audition = auditionBuffer.getWritePointer(channel);
                    const auto* detector = detectorBuffer.getReadPointer(channel);

                    for (int sample = 0; sample < numSamples; ++sample)
                        audition[sample] += detector[sample];
                }
            }

            if (audibleSolo)
            {
                transformFromRoutingDomain(regionBuffer, routing, midSideActive, numSamples);

                for (int channel = 0; channel < numChannels; ++channel)
                {
                    auto* output = mainBuffer.getWritePointer(channel);
                    const auto* processed = regionBuffer.getReadPointer(channel);

                    for (int sample = 0; sample < numSamples; ++sample)
                        output[sample] += processed[sample];
                }

                continue;
            }

            if (saturationActive)
            {
                for (int channel = 0; channel < numChannels; ++channel)
                {
                    auto* delta = saturationDeltaBuffer.getWritePointer(channel);
                    const auto* processed = regionBuffer.getReadPointer(channel);
                    const auto* unprocessed = untouchedBuffer.getReadPointer(channel);

                    for (int sample = 0; sample < numSamples; ++sample)
                        delta[sample] = processed[sample] - unprocessed[sample];
                }

                saturation.processBlock(regionBuffer, regionBuffer,
                                        saturationProcessedBuffer, saturationReferenceBuffer,
                                        numSamples, &saturationDeltaBuffer);

                for (int channel = 0; channel < numChannels; ++channel)
                {
                    auto* processed = saturationProcessedBuffer.getWritePointer(channel);
                    const auto* unprocessed = saturationReferenceBuffer.getReadPointer(channel);

                    for (int sample = 0; sample < numSamples; ++sample)
                    {
                        if (effectivelyMuted)
                            processed[sample] = -unprocessed[sample];
                        else
                            processed[sample] -= unprocessed[sample];
                    }
                }

                for (int channel = 0; channel < numChannels; ++channel)
                    regionBuffer.copyFrom(channel, 0, saturationProcessedBuffer, channel, 0, numSamples);
            }
            else
            {
                for (int channel = 0; channel < numChannels; ++channel)
                {
                    auto* processed = regionBuffer.getWritePointer(channel);
                    const auto* unprocessed = untouchedBuffer.getReadPointer(channel);

                    for (int sample = 0; sample < numSamples; ++sample)
                    {
                        if (effectivelyMuted)
                            processed[sample] = -unprocessed[sample];
                        else
                            processed[sample] -= unprocessed[sample];
                    }
                }
            }

            transformFromRoutingDomain(regionBuffer, routing, midSideActive, numSamples);

            for (int channel = 0; channel < numChannels; ++channel)
            {
                auto* output = mainBuffer.getWritePointer(channel);
                const auto* delta = regionBuffer.getReadPointer(channel);

                for (int sample = 0; sample < numSamples; ++sample)
                    if (delta[sample] > 0.0f || delta[sample] < 0.0f)
                        output[sample] += delta[sample];
            }
        }
    }

    for (std::size_t index = 0; index < pointDynamicsBands.size(); ++index)
    {
        const auto bit = static_cast<std::uint32_t>(1) << index;
        const auto active = (activeBandBits & bit) != 0;
        const auto isRegion = (regionBandBits & bit) != 0;

        if (isRegion)
            continue;

        auto& pointBand = pointDynamicsBands[index];
        const auto settings = pointSettingsForBand(static_cast<int>(index));
        const auto audibleSolo = soloActive && settings.soloed;
        const auto effectivelyMuted = settings.muted && ! audibleSolo;
        const auto suppressedBySolo = soloActive && ! audibleSolo;

        if (! active || settings.bypassed || effectivelyMuted || suppressedBySolo)
        {
            pointBand.resetStates();
            continue;
        }

        pointBand.setSettings(settings);

        auto& saturation = saturationProcessors[index];
        saturation.setTargetParameters(saturationModelFromParameter(bandSaturationModelParameters[index]->load(std::memory_order_relaxed)),
                                       bandSaturationDriveParameters[index]->load(std::memory_order_relaxed),
                                       bandSaturationMixParameters[index]->load(std::memory_order_relaxed),
                                       saturationFactorFromParameter(bandSaturationOversamplingParameters[index]->load(std::memory_order_relaxed)),
                                       bandSaturationEnabledParameters[index]->load(std::memory_order_relaxed) >= 0.5f);
        const auto saturationActive = saturation.requiresProcessing();

        if (! audibleSolo && ! saturationActive && ! pointBand.requiresProcessing())
        {
            pointBand.processUnityBypass();
            continue;
        }

        auto* processingBuffer = &mainBuffer;

        if (saturationActive)
        {
            const auto pointInputDelaySamples = lookaheadLatencySamples + linearLatencySamples;
            lookaheadDelayLine.readBlock(pointInputDelaySamples, pointWorkBuffer, numSamples);

            if (midSideActive)
                encodeMidSide(pointWorkBuffer, numSamples);

            for (int channel = 0; channel < numChannels; ++channel)
                pointReferenceBuffer.copyFrom(channel, 0, pointWorkBuffer, channel, 0, numSamples);

            processingBuffer = &pointWorkBuffer;
        }

        const auto dynamicsActive = settings.dynamicsMode != 0;
        const auto lookaheadMs = lookaheadMsFromParameter(bandLookaheadParameters[index]->load(std::memory_order_relaxed));
        const auto lookaheadSamples = static_cast<int>(std::lround(getSampleRate() * lookaheadMs / 1000.0f));
        const auto inputCoordinateLatency = saturationActive ? lookaheadLatencySamples + linearLatencySamples
                                                             : totalLatencySamples;
        const auto detectorDelaySamples = inputCoordinateLatency - std::min(lookaheadSamples, inputCoordinateLatency);
        const auto useAdvancedDetector = inputCoordinateLatency > 0 && detectorDelaySamples < inputCoordinateLatency;
        const auto useExternalSidechain = settings.externalSidechain && externalSidechainAvailable;

        if (useExternalSidechain)
            sidechainDelayLine.readBlock(detectorDelaySamples, detectorInputBuffer, numSamples);
        else if (useAdvancedDetector)
            lookaheadDelayLine.readBlock(detectorDelaySamples, detectorInputBuffer, numSamples);
        else
            for (int channel = 0; channel < numChannels; ++channel)
                detectorInputBuffer.copyFrom(channel, 0, *processingBuffer, channel, 0, numSamples);

        if ((useExternalSidechain || useAdvancedDetector) && midSideActive)
            encodeMidSide(detectorInputBuffer, numSamples);

        if (audibleSolo)
        {
            pointBand.extractDetectorBlock(detectorInputBuffer, pointDetectorBuffer, numSamples);
            pointBand.extractSoloBlock(saturationActive ? *processingBuffer : regionSourceBuffer,
                                       regionInputBuffer, numSamples);

            if (settings.audition)
                for (int channel = 0; channel < numChannels; ++channel)
                {
                    auto* audition = auditionBuffer.getWritePointer(channel);
                    const auto* detector = pointDetectorBuffer.getReadPointer(channel);

                    for (int sample = 0; sample < numSamples; ++sample)
                        audition[sample] += detector[sample];
                }

            pointBand.processBlock(pointDetectorBuffer, regionInputBuffer, numSamples, true);

            if (saturationActive)
                saturation.processBlock(regionInputBuffer, regionInputBuffer,
                                        saturationProcessedBuffer, saturationReferenceBuffer,
                                        numSamples);

            const auto& soloBuffer = saturationActive ? saturationProcessedBuffer : regionInputBuffer;

            for (int channel = 0; channel < numChannels; ++channel)
            {
                auto* output = mainBuffer.getWritePointer(channel);
                const auto* soloed = soloBuffer.getReadPointer(channel);

                for (int sample = 0; sample < numSamples; ++sample)
                    output[sample] += soloed[sample];
            }

            continue;
        }

        if (dynamicsActive)
        {
            pointBand.extractDetectorBlock(detectorInputBuffer, pointDetectorBuffer, numSamples);

            if (settings.audition)
                for (int channel = 0; channel < numChannels; ++channel)
                {
                    auto* audition = auditionBuffer.getWritePointer(channel);
                    const auto* detector = pointDetectorBuffer.getReadPointer(channel);

                    for (int sample = 0; sample < numSamples; ++sample)
                        audition[sample] += detector[sample];
                }

            pointBand.processBlock(pointDetectorBuffer, *processingBuffer, numSamples);
        }
        else
        {
            pointBand.processBlock(*processingBuffer, *processingBuffer, numSamples);
        }

        if (saturationActive)
        {
            for (int channel = 0; channel < numChannels; ++channel)
            {
                auto* delta = saturationDeltaBuffer.getWritePointer(channel);
                const auto* processed = processingBuffer->getReadPointer(channel);
                const auto* unprocessed = pointReferenceBuffer.getReadPointer(channel);

                for (int sample = 0; sample < numSamples; ++sample)
                    delta[sample] = processed[sample] - unprocessed[sample];
            }

            saturation.processBlock(*processingBuffer, *processingBuffer,
                                    saturationProcessedBuffer, saturationReferenceBuffer,
                                    numSamples, &saturationDeltaBuffer);

            for (int channel = 0; channel < numChannels; ++channel)
            {
                auto* output = mainBuffer.getWritePointer(channel);
                const auto* processed = saturationProcessedBuffer.getReadPointer(channel);
                const auto* reference = saturationReferenceBuffer.getReadPointer(channel);

                for (int sample = 0; sample < numSamples; ++sample)
                    output[sample] += processed[sample] - reference[sample];
            }
        }
    }

    if (auditionActive)
        for (int channel = 0; channel < numChannels; ++channel)
            mainBuffer.copyFrom(channel, 0, auditionBuffer, channel, 0, numSamples);

    if (midSideActive)
        decodeMidSide(mainBuffer, numSamples);

    if (wetActive)
    {
        const auto wetChannels = juce::jmin(mainBuffer.getNumChannels(), dryBuffer.getNumChannels());
        const auto wetSamples = juce::jmin(numSamples, dryBuffer.getNumSamples());

        if (wetSmoothed.isSmoothing())
        {
            for (int sample = 0; sample < wetSamples; ++sample)
            {
                const auto wetGain = wetSmoothed.getNextValue();
                const auto dryGain = 1.0f - wetGain;

                for (int channel = 0; channel < wetChannels; ++channel)
                {
                    auto* output = mainBuffer.getWritePointer(channel);
                    const auto dry = dryBuffer.getReadPointer(channel)[sample];
                    output[sample] = output[sample] * wetGain + dry * dryGain;
                }
            }
        }
        else
        {
            const auto wetGain = wetSmoothed.getNextValue();
            const auto dryGain = 1.0f - wetGain;

            for (int channel = 0; channel < wetChannels; ++channel)
            {
                auto* output = mainBuffer.getWritePointer(channel);
                const auto* dry = dryBuffer.getReadPointer(channel);

                for (int sample = 0; sample < wetSamples; ++sample)
                    output[sample] = output[sample] * wetGain + dry[sample] * dryGain;
            }
        }
    }

    if (modeTransitionPosition >= 0)
    {
        for (int sample = 0; sample < numSamples; ++sample)
        {
            auto transitionGain = 1.0f;

            if (! modeTransitionCommitted)
                transitionGain = modeTransitionPosition < modeCrossfadeSamples
                                 ? 1.0f - static_cast<float>(modeTransitionPosition) / static_cast<float>(modeCrossfadeSamples)
                                 : 0.0f;
            else
                transitionGain = std::min(1.0f, static_cast<float>(modeTransitionPosition) / static_cast<float>(modeCrossfadeSamples));

            for (int channel = 0; channel < numChannels; ++channel)
                mainBuffer.getWritePointer(channel)[sample] *= transitionGain;

            ++modeTransitionPosition;
        }

        if (! modeTransitionCommitted && modeTransitionPosition >= modeCrossfadeSamples)
        {
            commitModeTransition();
            modeTransitionPosition = 0;
        }
        else if (modeTransitionCommitted && modeTransitionPosition >= modeCrossfadeSamples)
        {
            modeTransitionPosition = -1;
            modeTransitionCommitted = true;
        }
    }

    if (outputGainActive)
        applySmoothedGain(mainBuffer, outputGainSmoothed);

    if (totalLatencySamples > 0)
        bypassDelayLine.readBlock(totalLatencySamples, inputBuffer, numSamples);

    const auto measurementSamples = juce::jmin(numSamples, inputBuffer.getNumSamples());
    const auto inputMeanSquare = measureMeanSquare(inputBuffer, measurementSamples);
    const auto outputMeanSquare = measureMeanSquare(mainBuffer, measurementSamples);
    inputLevelMeanSquare += (inputMeanSquare - inputLevelMeanSquare) * levelSmoothingAmount;
    outputLevelMeanSquare += (outputMeanSquare - outputLevelMeanSquare) * levelSmoothingAmount;

    constexpr float minimumMeasuredLevel = 1.0e-8f;

    if (inputLevelMeanSquare > minimumMeasuredLevel && outputLevelMeanSquare > minimumMeasuredLevel)
        measuredBypassCompensation = juce::jlimit(0.25f, 4.0f,
                                                  std::sqrt(outputLevelMeanSquare / inputLevelMeanSquare));

    bypassCompensationSmoothed.setTargetValue(gainMatchBypassParameter->load(std::memory_order_relaxed) >= 0.5f
                                              ? measuredBypassCompensation : 1.0f);

    if (! isSettledAt(bypassMixSmoothed, 0.0f))
    {
        for (int sample = 0; sample < numSamples; ++sample)
        {
            const auto bypassMix = bypassMixSmoothed.getNextValue();
            const auto compensation = bypassCompensationSmoothed.getNextValue();
            const auto processedMix = 1.0f - bypassMix;

            for (int channel = 0; channel < numChannels; ++channel)
            {
                auto* output = mainBuffer.getWritePointer(channel);
                const auto dry = inputBuffer.getReadPointer(channel)[sample] * compensation;
                output[sample] = output[sample] * processedMix + dry * bypassMix;
            }
        }
    }
    else
    {
        bypassMixSmoothed.getNextValue();
        bypassCompensationSmoothed.getNextValue();
    }

    if (analyserPostParameter->load(std::memory_order_relaxed) >= 0.5f)
        spectrumAnalyser.pushSamples(mainBuffer);

    const auto elapsedMs = juce::Time::highResolutionTicksToSeconds(juce::Time::getHighResolutionTicks() - startTime) * 1000.0;
    const auto bufferDurationMs = numSamples * millisecondsPerSample;

    if (bufferDurationMs > 0.0)
    {
        const auto instantaneousLoad = juce::jlimit(0.0, 100.0, elapsedMs / bufferDurationMs * 100.0);
        smoothedCpuLoad += (instantaneousLoad - smoothedCpuLoad) * 0.10;
        cpuLoadPercentage.store(static_cast<float>(smoothedCpuLoad), std::memory_order_relaxed);
    }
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
    strata::BandVisualState state;
    state.active = bandActiveParameters[slot]->load(std::memory_order_relaxed) >= 0.5f;
    state.frequencyHz = bandFrequencyParameters[slot]->load(std::memory_order_relaxed);
    state.gainDb = bandGainParameters[slot]->load(std::memory_order_relaxed);
    state.q = bandQParameters[slot]->load(std::memory_order_relaxed);
    state.shape = shapeFromParameter(bandShapeParameters[slot]->load(std::memory_order_relaxed));
    state.slopeDbPerOctave = slopeFromParameter(bandSlopeParameters[slot]->load(std::memory_order_relaxed));
    state.dynamicRangeDb = bandDynamicRangeParameters[slot]->load(std::memory_order_relaxed);
    state.isRegion = juce::roundToInt(bandTypeParameters[slot]->load(std::memory_order_relaxed)) == 1;
    state.lowFrequencyHz = bandLowFrequencyParameters[slot]->load(std::memory_order_relaxed);
    state.highFrequencyHz = bandHighFrequencyParameters[slot]->load(std::memory_order_relaxed);
    state.dynamicsMode = juce::roundToInt(bandDynamicsModeParameters[slot]->load(std::memory_order_relaxed));
    state.thresholdDb = bandThresholdParameters[slot]->load(std::memory_order_relaxed);
    state.ratio = bandRatioParameters[slot]->load(std::memory_order_relaxed);
    state.kneeDb = bandKneeParameters[slot]->load(std::memory_order_relaxed);
    state.attackMs = bandAttackParameters[slot]->load(std::memory_order_relaxed);
    state.releaseMs = bandReleaseParameters[slot]->load(std::memory_order_relaxed);
    state.autoRelease = bandAutoReleaseParameters[slot]->load(std::memory_order_relaxed) >= 0.5f;
    state.rangeDb = bandRangeParameters[slot]->load(std::memory_order_relaxed);
    state.gainReductionDb = getRegionGainReductionDb(index);
    state.envelopeDb = getRegionEnvelopeDb(index);
    state.routing = juce::roundToInt(bandRoutingParameters[slot]->load(std::memory_order_relaxed));
    state.detector = juce::roundToInt(bandDetectorParameters[slot]->load(std::memory_order_relaxed));
    state.lookahead = juce::roundToInt(bandLookaheadParameters[slot]->load(std::memory_order_relaxed));
    state.direction = juce::roundToInt(bandDirectionParameters[slot]->load(std::memory_order_relaxed));
    state.sidechain = juce::roundToInt(bandSidechainParameters[slot]->load(std::memory_order_relaxed));
    state.audition = bandAuditionParameters[slot]->load(std::memory_order_relaxed) >= 0.5f;
    state.muted = bandMuteParameters[slot]->load(std::memory_order_relaxed) >= 0.5f;
    state.soloed = bandSoloParameters[slot]->load(std::memory_order_relaxed) >= 0.5f;
    state.bypassed = bandBypassParameters[slot]->load(std::memory_order_relaxed) >= 0.5f;
    state.outputGainDb = bandOutputGainParameters[slot]->load(std::memory_order_relaxed);
    state.limiter = bandLimiterParameters[slot]->load(std::memory_order_relaxed) >= 0.5f;
    state.saturationEnabled = bandSaturationEnabledParameters[slot]->load(std::memory_order_relaxed) >= 0.5f;
    state.saturationModel = juce::roundToInt(bandSaturationModelParameters[slot]->load(std::memory_order_relaxed));
    state.saturationDriveDb = bandSaturationDriveParameters[slot]->load(std::memory_order_relaxed);
    state.saturationMixPercent = bandSaturationMixParameters[slot]->load(std::memory_order_relaxed);
    state.saturationOversamplingFactor = saturationFactorFromParameter(bandSaturationOversamplingParameters[slot]->load(std::memory_order_relaxed));
    return state;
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
    beginUndoCapture();
    auto createdIndex = -1;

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
        createdIndex = index;
        break;
    }

    endUndoCapture("Create band");
    return createdIndex;
}

int StrataAudioProcessor::createRegionBand(float lowFrequencyHz, float highFrequencyHz)
{
    beginUndoCapture();
    auto createdIndex = -1;

    for (int index = 0; index < static_cast<int>(strata::BandModel::maxBands); ++index)
    {
        if (bandActiveParameters[static_cast<std::size_t>(index)]->load(std::memory_order_relaxed) >= 0.5f)
            continue;

        setBandParameterValue(index, "Type", 1.0f);
        setBandRegionFrequencies(index, lowFrequencyHz, highFrequencyHz);
        setBandParameterValue(index, "DynamicsMode", 2.0f);
        setBandParameterValue(index, "Threshold", -24.0f);
        setBandParameterValue(index, "Ratio", 4.0f);
        setBandParameterValue(index, "Knee", 6.0f);
        setBandParameterValue(index, "Attack", 10.0f);
        setBandParameterValue(index, "Release", 100.0f);
        setBandParameterValue(index, "Range", 60.0f);
        setBandParameterNormalised(index, "Active", 1.0f);
        selectBand(index);
        createdIndex = index;
        break;
    }

    endUndoCapture("Create region band");
    return createdIndex;
}

void StrataAudioProcessor::setBandType(int index, bool isRegion)
{
    setBandParameterValue(index, "Type", isRegion ? 1.0f : 0.0f);
}

void StrataAudioProcessor::setBandRegionFrequencies(int index, float lowFrequencyHz, float highFrequencyHz)
{
    const auto low = juce::jlimit(20.0f, 19900.0f, std::min(lowFrequencyHz, highFrequencyHz));
    const auto high = juce::jlimit(low * 1.02f, 20000.0f, std::max(lowFrequencyHz, highFrequencyHz));
    setBandParameterValue(index, "LowFrequency", low);
    setBandParameterValue(index, "HighFrequency", high);
}

void StrataAudioProcessor::deleteBand(int index)
{
    if (index < 0 || index >= static_cast<int>(strata::BandModel::maxBands))
        return;

    performUndoableEdit("Delete band", [this, index]
    {
        setBandParameterNormalised(index, "Active", 0.0f);
    });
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

void StrataAudioProcessor::setBandDynamicsControl(int index, const char* control, float value)
{
    beginUndoCapture();
    static constexpr const char* controls[] = {
        "DynamicsMode", "Threshold", "Ratio", "Knee", "Attack", "Release", "Range",
        "DynamicRange", "Detector", "Lookahead", "Routing", "AutoRelease", "Direction",
        "Sidechain", "OutputGain", "Audition", "Mute", "Solo", "Bypass", "Limiter",
        "SaturationEnabled", "SaturationModel", "SaturationDrive", "SaturationMix",
        "SaturationOversampling"
    };

    for (const auto* suffix : controls)
        if (juce::String(control) == suffix)
        {
            if (juce::String(control) == "AutoRelease"
                || juce::String(control) == "Audition"
                || juce::String(control) == "Mute"
                || juce::String(control) == "Solo"
                || juce::String(control) == "Bypass"
                || juce::String(control) == "Limiter"
                || juce::String(control) == "SaturationEnabled")
                setBandParameterNormalised(index, suffix, value >= 0.5f ? 1.0f : 0.0f);
            else
                setBandParameterValue(index, suffix, value);
            endUndoCapture(juce::String("Band ") + control);
            return;
        }

    endUndoCapture(juce::String("Band ") + control);
}

void StrataAudioProcessor::beginBandGesture(int index)
{
    beginUndoCapture();

    for (const char* suffix : { "Frequency", "Gain", "Q", "DynamicRange", "LowFrequency", "HighFrequency" })
        if (auto* parameter = bandParameter(index, suffix))
            parameter->beginChangeGesture();
}

void StrataAudioProcessor::endBandGesture(int index)
{
    for (const char* suffix : { "Frequency", "Gain", "Q", "DynamicRange", "LowFrequency", "HighFrequency" })
        if (auto* parameter = bandParameter(index, suffix))
            parameter->endChangeGesture();

    endUndoCapture("Band edit");
}

void StrataAudioProcessor::setBandSoloed(int index, bool soloed)
{
    setBandDynamicsControl(index, "Solo", soloed ? 1.0f : 0.0f);
}

void StrataAudioProcessor::setBandMuted(int index, bool muted)
{
    setBandDynamicsControl(index, "Mute", muted ? 1.0f : 0.0f);
}

void StrataAudioProcessor::setBandBypassed(int index, bool bypassed)
{
    setBandDynamicsControl(index, "Bypass", bypassed ? 1.0f : 0.0f);
}


float StrataAudioProcessor::getRegionGainReductionDb(int index) const
{
    if (index < 0 || index >= static_cast<int>(regionDynamicsBands.size()))
        return 0.0f;

    const auto slot = static_cast<std::size_t>(index);

    if (juce::roundToInt(bandTypeParameters[slot]->load(std::memory_order_relaxed)) == 1)
        return regionDynamicsBands[slot].getCurrentGainReductionDb();

    return pointDynamicsBands[slot].getCurrentGainReductionDb();
}

float StrataAudioProcessor::getRegionEnvelopeDb(int index) const
{
    if (index < 0 || index >= static_cast<int>(regionDynamicsBands.size()))
        return -100.0f;

    const auto slot = static_cast<std::size_t>(index);

    if (juce::roundToInt(bandTypeParameters[slot]->load(std::memory_order_relaxed)) == 1)
        return regionDynamicsBands[slot].getCurrentEnvelopeDb();

    return pointDynamicsBands[slot].getCurrentEnvelopeDb();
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
            applyValueTreeState(juce::ValueTree::fromXml(*xml));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new StrataAudioProcessor();
}
