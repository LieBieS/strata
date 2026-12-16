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

float lookaheadMsFromParameter(float value) noexcept
{
    constexpr float lookaheadMs[] = { 0.0f, 1.0f, 5.0f, 10.0f, 20.0f };
    return lookaheadMs[static_cast<std::size_t>(juce::jlimit(0, 4, juce::roundToInt(value)))];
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

void encodeMidSide(juce::AudioBuffer<float>& buffer)
{
    encodeMidSide(buffer, buffer.getNumSamples());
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

void decodeMidSide(juce::AudioBuffer<float>& buffer)
{
    decodeMidSide(buffer, buffer.getNumSamples());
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
    }

    for (std::size_t index = 0; index < strata::BandModel::maxBands; ++index)
    {
        const std::array<std::pair<const char*, BandParameterKind>, 4> mirrored {
            std::pair { "Active", BandParameterKind::active },
            std::pair { "Gain", BandParameterKind::gain },
            std::pair { "Shape", BandParameterKind::shape },
            std::pair { "Type", BandParameterKind::type }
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
    regionInputBuffer.setSize(juce::jmax(1, getTotalNumOutputChannels()), samplesPerBlock, false, false, true);
    detectorInputBuffer.setSize(juce::jmax(1, getTotalNumOutputChannels()), samplesPerBlock, false, false, true);
    untouchedBuffer.setSize(juce::jmax(1, getTotalNumOutputChannels()), samplesPerBlock, false, false, true);

    for (auto& buffer : regionBandBuffers)
        buffer.setSize(juce::jmax(1, getTotalNumOutputChannels()), samplesPerBlock, false, false, true);

    for (auto& buffer : regionDetectorBuffers)
        buffer.setSize(juce::jmax(1, getTotalNumOutputChannels()), samplesPerBlock, false, false, true);

    auto usesRegionDynamics = false;

    for (std::size_t index = 0; index < regionDynamicsBands.size(); ++index)
    {
        const auto active = bandActiveParameters[index]->load(std::memory_order_relaxed) >= 0.5f;
        const auto isRegion = juce::roundToInt(bandTypeParameters[index]->load(std::memory_order_relaxed)) == 1;
        const auto fullDynamics = juce::roundToInt(bandDynamicsModeParameters[index]->load(std::memory_order_relaxed)) == 2;
        usesRegionDynamics = usesRegionDynamics || (active && isRegion && fullDynamics);
    }

    const auto maximumLookaheadSamples = static_cast<int>(std::lround(sampleRate * 0.02));
    setLatencySamples(usesRegionDynamics ? maximumLookaheadSamples : 0);
    lookaheadDelayLine.prepare(juce::jmax(1, getTotalNumOutputChannels()), maximumLookaheadSamples, samplesPerBlock);

    for (auto& band : regionDynamicsBands)
    {
        band.prepare(sampleRate, smoothingSeconds);
        band.reset();
    }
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
    settings.detectorMode = juce::roundToInt(bandDetectorParameters[slot]->load(std::memory_order_relaxed)) == 1
                            ? strata::DetectorMode::rms
                            : strata::DetectorMode::peak;
    settings.dynamicsMode = juce::roundToInt(bandDynamicsModeParameters[slot]->load(std::memory_order_relaxed));
    settings.dynamicsEnabled = settings.dynamicsMode != 0;
    return settings;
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

    const auto latencySamples = getLatencySamples();

    if (latencySamples > 0)
    {
        lookaheadDelayLine.writeBlock(buffer);
        lookaheadDelayLine.readBlock(latencySamples, buffer, buffer.getNumSamples());
    }

    if (wetActive)
    {
        const auto numChannels = juce::jmin(buffer.getNumChannels(), dryBuffer.getNumChannels());
        const auto numSamples = juce::jmin(buffer.getNumSamples(), dryBuffer.getNumSamples());

        for (int channel = 0; channel < numChannels; ++channel)
            dryBuffer.copyFrom(channel, 0, buffer, channel, 0, numSamples);
    }

    if (midSideActive)
        encodeMidSide(buffer);

    const auto activeBandBits = cachedActiveBandBits.load(std::memory_order_relaxed);
    const auto regionBandBits = cachedRegionBandBits.load(std::memory_order_relaxed);
    auto staticProcessingBits = cachedStaticParameterBits.load(std::memory_order_relaxed) | staticTailBits;

    const auto hasActiveRegion = (activeBandBits & regionBandBits) != 0;

    if (hasActiveRegion)
    {
        const auto numChannels = juce::jmin(buffer.getNumChannels(), regionInputBuffer.getNumChannels());
        const auto numSamples = juce::jmin(buffer.getNumSamples(), regionInputBuffer.getNumSamples());

        for (std::size_t index = 0; index < regionDynamicsBands.size(); ++index)
        {
            const auto bit = static_cast<std::uint32_t>(1) << index;

            if ((activeBandBits & bit) == 0 || (regionBandBits & bit) == 0)
                continue;

            auto& regionBand = regionDynamicsBands[index];
            auto& regionBuffer = regionBandBuffers[index];
            auto& detectorBuffer = regionDetectorBuffers[index];
            regionBand.setSettings(regionSettingsForBand(static_cast<int>(index)));
            const auto routing = routingFromParameter(bandRoutingParameters[index]->load(std::memory_order_relaxed));

            for (int channel = 0; channel < numChannels; ++channel)
                regionInputBuffer.copyFrom(channel, 0, buffer, channel, 0, numSamples);

            transformToRoutingDomain(regionInputBuffer, routing, midSideActive, numSamples);
            clearUnroutedChannel(regionInputBuffer, routing, numSamples);

            const auto lookaheadMs = lookaheadMsFromParameter(bandLookaheadParameters[index]->load(std::memory_order_relaxed));
            const auto lookaheadSamples = static_cast<int>(std::lround(getSampleRate() * lookaheadMs / 1000.0f));
            const auto detectorDelaySamples = latencySamples - std::min(lookaheadSamples, latencySamples);
            const auto useAdvancedDetector = latencySamples > 0 && detectorDelaySamples < latencySamples;

            if (useAdvancedDetector)
            {
                lookaheadDelayLine.readBlock(detectorDelaySamples, detectorInputBuffer, numSamples);

                if (midSideActive)
                    encodeMidSide(detectorInputBuffer, numSamples);

                transformToRoutingDomain(detectorInputBuffer, routing, midSideActive, numSamples);
                clearUnroutedChannel(detectorInputBuffer, routing, numSamples);
            }

            const auto& detectorInput = useAdvancedDetector ? detectorInputBuffer : regionInputBuffer;
            regionBand.extractBlock(regionInputBuffer, regionBuffer,
                                    detectorInput, detectorBuffer,
                                    numSamples);

            for (int channel = 0; channel < numChannels; ++channel)
                untouchedBuffer.copyFrom(channel, 0, regionBuffer, channel, 0, numSamples);

            regionBand.processBlock(detectorBuffer, regionBuffer, numSamples);

            for (int channel = 0; channel < numChannels; ++channel)
            {
                auto* processed = regionBuffer.getWritePointer(channel);
                const auto* unprocessed = untouchedBuffer.getReadPointer(channel);

                for (int sample = 0; sample < numSamples; ++sample)
                    processed[sample] -= unprocessed[sample];
            }

            transformFromRoutingDomain(regionBuffer, routing, midSideActive, numSamples);

            for (int channel = 0; channel < numChannels; ++channel)
            {
                auto* output = buffer.getWritePointer(channel);
                const auto* delta = regionBuffer.getReadPointer(channel);

                for (int sample = 0; sample < numSamples; ++sample)
                    if (delta[sample] > 0.0f || delta[sample] < 0.0f)
                        output[sample] += delta[sample];
            }
        }
    }

    for (std::size_t index = 0; index < staticEqBands.size() && staticProcessingBits != 0; ++index)
    {
        const auto bit = static_cast<std::uint32_t>(1) << index;

        if ((staticProcessingBits & bit) == 0)
        {
            staticEqBands[index].processUnityBypass();
            continue;
        }
        const auto active = (activeBandBits & bit) != 0;
        const auto isRegion = (regionBandBits & bit) != 0;

        if (isRegion || ! active)
        {
            staticTailBits &= ~bit;
            staticEqBands[index].processBlock(buffer, false);
            continue;
        }

        const auto gainDb = bandGainParameters[index]->load(std::memory_order_relaxed);

        staticEqBands[index].setTargetValues(shapeFromParameter(bandShapeParameters[index]->load(std::memory_order_relaxed)),
                                             bandFrequencyParameters[index]->load(std::memory_order_relaxed),
                                             bandQParameters[index]->load(std::memory_order_relaxed),
                                             gainDb,
                                             slopeFromParameter(bandSlopeParameters[index]->load(std::memory_order_relaxed)));

        if (staticEqBands[index].requiresProcessing())
            staticTailBits |= bit;
        else
            staticTailBits &= ~bit;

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
    state.rangeDb = bandRangeParameters[slot]->load(std::memory_order_relaxed);
    state.gainReductionDb = getRegionGainReductionDb(index);
    state.envelopeDb = getRegionEnvelopeDb(index);
    state.routing = juce::roundToInt(bandRoutingParameters[slot]->load(std::memory_order_relaxed));
    state.detector = juce::roundToInt(bandDetectorParameters[slot]->load(std::memory_order_relaxed));
    state.lookahead = juce::roundToInt(bandLookaheadParameters[slot]->load(std::memory_order_relaxed));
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

int StrataAudioProcessor::createRegionBand(float lowFrequencyHz, float highFrequencyHz)
{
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
        return index;
    }

    return -1;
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

void StrataAudioProcessor::setBandDynamicsControl(int index, const char* control, float value)
{
    static constexpr const char* controls[] = {
        "DynamicsMode", "Threshold", "Ratio", "Knee", "Attack", "Release", "Range",
        "DynamicRange", "Detector", "Lookahead", "Routing", "AutoRelease"
    };

    for (const auto* suffix : controls)
        if (juce::String(control) == suffix)
        {
            if (juce::String(control) == "AutoRelease")
                setBandParameterNormalised(index, suffix, value >= 0.5f ? 1.0f : 0.0f);
            else
                setBandParameterValue(index, suffix, value);
            return;
        }
}

void StrataAudioProcessor::beginBandGesture(int index)
{
    for (const char* suffix : { "Frequency", "Gain", "Q", "DynamicRange", "LowFrequency", "HighFrequency" })
        if (auto* parameter = bandParameter(index, suffix))
            parameter->beginChangeGesture();
}

void StrataAudioProcessor::endBandGesture(int index)
{
    for (const char* suffix : { "Frequency", "Gain", "Q", "DynamicRange", "LowFrequency", "HighFrequency" })
        if (auto* parameter = bandParameter(index, suffix))
            parameter->endChangeGesture();
}


float StrataAudioProcessor::getRegionGainReductionDb(int index) const
{
    if (index < 0 || index >= static_cast<int>(regionDynamicsBands.size()))
        return 0.0f;

    return regionDynamicsBands[static_cast<std::size_t>(index)].getCurrentGainReductionDb();
}

float StrataAudioProcessor::getRegionEnvelopeDb(int index) const
{
    if (index < 0 || index >= static_cast<int>(regionDynamicsBands.size()))
        return -100.0f;

    return regionDynamicsBands[static_cast<std::size_t>(index)].getCurrentEnvelopeDb();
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
