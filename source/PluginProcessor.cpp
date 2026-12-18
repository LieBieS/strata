#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "engine/ProcessorParameterLayout.h"

#include <limits>
#include <utility>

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

StrataAudioProcessor::StrataAudioProcessor(juce::File presetRoot)
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withInput("Sidechain", juce::AudioChannelSet::stereo(), false)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      parameters(*this, nullptr, "PARAMETERS", createParameterLayout()),
      presetManager(std::move(presetRoot)),
      audioEngine(parameterValues)
{
    audioEngine.setLatencyChangedCallback([this](int newLatencySamples) { setLatencySamples(newLatencySamples); });
    parameterValues.inputGainParameter = parameters.getRawParameterValue("inputGain");
    parameterValues.outputGainParameter = parameters.getRawParameterValue("outputGain");
    parameterValues.dryWetParameter = parameters.getRawParameterValue("dryWet");
    parameterValues.modeParameter = parameters.getRawParameterValue("mode");
    parameterValues.msEncodeParameter = parameters.getRawParameterValue("msEncode");
    parameterValues.analyserPostParameter = parameters.getRawParameterValue("analyserPost");
    parameterValues.bypassParameter = parameters.getRawParameterValue("bypass");
    parameterValues.gainMatchBypassParameter = parameters.getRawParameterValue("gainMatchBypass");
    parameterValues.linearPhaseResolutionParameter = parameters.getRawParameterValue("linearPhaseResolution");
    parameterBandIndices.fill(-1);
    parameterKinds.fill(strata::BandParameterKind::none);
    parametersByIndex.fill(nullptr);

    for (std::size_t index = 0; index < strata::BandModel::maxBands; ++index)
    {
        const auto prefix = "band" + juce::String(index);
        parameterValues.bandActiveParameters[index] = parameters.getRawParameterValue(prefix + "Active");
        parameterValues.bandFrequencyParameters[index] = parameters.getRawParameterValue(prefix + "Frequency");
        parameterValues.bandGainParameters[index] = parameters.getRawParameterValue(prefix + "Gain");
        parameterValues.bandQParameters[index] = parameters.getRawParameterValue(prefix + "Q");
        parameterValues.bandShapeParameters[index] = parameters.getRawParameterValue(prefix + "Shape");
        parameterValues.bandSlopeParameters[index] = parameters.getRawParameterValue(prefix + "Slope");
        parameterValues.bandDynamicRangeParameters[index] = parameters.getRawParameterValue(prefix + "DynamicRange");
        parameterValues.bandTypeParameters[index] = parameters.getRawParameterValue(prefix + "Type");
        parameterValues.bandLowFrequencyParameters[index] = parameters.getRawParameterValue(prefix + "LowFrequency");
        parameterValues.bandHighFrequencyParameters[index] = parameters.getRawParameterValue(prefix + "HighFrequency");
        parameterValues.bandDynamicsModeParameters[index] = parameters.getRawParameterValue(prefix + "DynamicsMode");
        parameterValues.bandThresholdParameters[index] = parameters.getRawParameterValue(prefix + "Threshold");
        parameterValues.bandRatioParameters[index] = parameters.getRawParameterValue(prefix + "Ratio");
        parameterValues.bandKneeParameters[index] = parameters.getRawParameterValue(prefix + "Knee");
        parameterValues.bandAttackParameters[index] = parameters.getRawParameterValue(prefix + "Attack");
        parameterValues.bandReleaseParameters[index] = parameters.getRawParameterValue(prefix + "Release");
        parameterValues.bandAutoReleaseParameters[index] = parameters.getRawParameterValue(prefix + "AutoRelease");
        parameterValues.bandRangeParameters[index] = parameters.getRawParameterValue(prefix + "Range");
        parameterValues.bandDetectorParameters[index] = parameters.getRawParameterValue(prefix + "Detector");
        parameterValues.bandLookaheadParameters[index] = parameters.getRawParameterValue(prefix + "Lookahead");
        parameterValues.bandRoutingParameters[index] = parameters.getRawParameterValue(prefix + "Routing");
        parameterValues.bandDirectionParameters[index] = parameters.getRawParameterValue(prefix + "Direction");
        parameterValues.bandSidechainParameters[index] = parameters.getRawParameterValue(prefix + "Sidechain");
        parameterValues.bandAuditionParameters[index] = parameters.getRawParameterValue(prefix + "Audition");
        parameterValues.bandMuteParameters[index] = parameters.getRawParameterValue(prefix + "Mute");
        parameterValues.bandSoloParameters[index] = parameters.getRawParameterValue(prefix + "Solo");
        parameterValues.bandBypassParameters[index] = parameters.getRawParameterValue(prefix + "Bypass");
        parameterValues.bandOutputGainParameters[index] = parameters.getRawParameterValue(prefix + "OutputGain");
        parameterValues.bandLimiterParameters[index] = parameters.getRawParameterValue(prefix + "Limiter");
        parameterValues.bandSaturationEnabledParameters[index] = parameters.getRawParameterValue(prefix + "SaturationEnabled");
        parameterValues.bandSaturationModelParameters[index] = parameters.getRawParameterValue(prefix + "SaturationModel");
        parameterValues.bandSaturationDriveParameters[index] = parameters.getRawParameterValue(prefix + "SaturationDrive");
        parameterValues.bandSaturationMixParameters[index] = parameters.getRawParameterValue(prefix + "SaturationMix");
        parameterValues.bandSaturationOversamplingParameters[index] = parameters.getRawParameterValue(prefix + "SaturationOversampling");
    }

    for (std::size_t index = 0; index < strata::BandModel::maxBands; ++index)
    {
        const std::array<std::pair<const char*, strata::BandParameterKind>, 6> mirrored {
            std::pair { "Active", strata::BandParameterKind::active },
            std::pair { "Gain", strata::BandParameterKind::gain },
            std::pair { "Shape", strata::BandParameterKind::shape },
            std::pair { "Type", strata::BandParameterKind::type },
            std::pair { "DynamicsMode", strata::BandParameterKind::dynamicsMode },
            std::pair { "SaturationEnabled", strata::BandParameterKind::latency }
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

        audioEngine.updateCachedBandBits(static_cast<int>(index));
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
    return strata::createProcessorParameterLayout();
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

void StrataAudioProcessor::applyValueTreeState(const juce::ValueTree& state)
{
    if (! state.isValid() || ! state.hasType(parameters.state.getType()))
        return;

    parameters.replaceState(state.createCopy());
    audioEngine.refreshCachedBandBits();
    audioEngine.refreshLatencyConfiguration();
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
    audioEngine.refreshLatencyConfiguration();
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
    return parameterValues.inputGainParameter->load(std::memory_order_relaxed);
}

float StrataAudioProcessor::getOutputGainDb() const
{
    return parameterValues.outputGainParameter->load(std::memory_order_relaxed);
}

float StrataAudioProcessor::getDryWetPercent() const
{
    return parameterValues.dryWetParameter->load(std::memory_order_relaxed);
}

int StrataAudioProcessor::getProcessingMode() const
{
    return juce::roundToInt(parameterValues.modeParameter->load(std::memory_order_relaxed));
}

int StrataAudioProcessor::getLinearPhaseResolution() const
{
    return juce::roundToInt(parameterValues.linearPhaseResolutionParameter->load(std::memory_order_relaxed));
}

bool StrataAudioProcessor::isMidSideEncodeEnabled() const
{
    return parameterValues.msEncodeParameter->load(std::memory_order_relaxed) >= 0.5f;
}

bool StrataAudioProcessor::isAnalyserPostEnabled() const
{
    return parameterValues.analyserPostParameter->load(std::memory_order_relaxed) >= 0.5f;
}

bool StrataAudioProcessor::isBypassed() const
{
    return parameterValues.bypassParameter->load(std::memory_order_relaxed) >= 0.5f;
}

bool StrataAudioProcessor::isGainMatchBypassEnabled() const
{
    return parameterValues.gainMatchBypassParameter->load(std::memory_order_relaxed) >= 0.5f;
}

double StrataAudioProcessor::getCpuLoadPercentage() const
{
    return audioEngine.getCpuLoadPercentage();
}

int StrataAudioProcessor::getLatencySampleCount() const
{
    return getLatencySamples();
}

double StrataAudioProcessor::getSampleRateForReadouts() const
{
    return audioEngine.getPreparedSampleRate() > 0.0 ? audioEngine.getPreparedSampleRate() : getSampleRate();
}

int StrataAudioProcessor::getOversamplingFactor() const
{
    return audioEngine.getOversamplingFactor();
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
    return "Init";
}

void StrataAudioProcessor::changeProgramName(int, const juce::String&)
{
}

void StrataAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    audioEngine.prepare(sampleRate, samplesPerBlock, getTotalNumOutputChannels());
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

    if (bandIndex < 0 || kind == strata::BandParameterKind::none)
        return;

    const auto* parameter = parametersByIndex[static_cast<std::size_t>(parameterIndex)];
    const auto denormalisedValue = parameter != nullptr ? parameter->convertFrom0to1(newValue) : newValue;
    audioEngine.updateCachedBandBits(bandIndex, kind, denormalisedValue);

    if (kind == strata::BandParameterKind::active || kind == strata::BandParameterKind::type
        || kind == strata::BandParameterKind::dynamicsMode || kind == strata::BandParameterKind::latency)
        audioEngine.refreshLatencyConfiguration(bandIndex, kind, denormalisedValue);
}

void StrataAudioProcessor::parameterGestureChanged(int, bool)
{
}

void StrataAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    auto mainBuffer = getBusBuffer(buffer, true, 0);
    const auto* sidechainBus = getBus(true, 1);
    const auto externalSidechainAvailable = sidechainBus != nullptr
                                            && sidechainBus->isEnabled()
                                            && getChannelCountOfBus(true, 1) > 0;

    if (externalSidechainAvailable)
    {
        auto sidechainBuffer = getBusBuffer(buffer, true, 1);
        audioEngine.process(mainBuffer, &sidechainBuffer, true, getLatencySamples());
        return;
    }

    audioEngine.process(mainBuffer, nullptr, false, getLatencySamples());
}

int StrataAudioProcessor::addBand(const strata::BandSpec& spec)
{
    return audioEngine.getBandModel().addBand(spec);
}

bool StrataAudioProcessor::removeBand(int index)
{
    return audioEngine.getBandModel().removeBand(index);
}

bool StrataAudioProcessor::isBandActive(int index) const
{
    return audioEngine.getBandModel().isBandActive(index);
}

std::uint32_t StrataAudioProcessor::activeBandMask() const
{
    return audioEngine.getBandModel().activeBandMask();
}

strata::SpectrumAnalyser& StrataAudioProcessor::getSpectrumAnalyser()
{
    return audioEngine.getPostSpectrumAnalyser();
}

strata::SpectrumAnalyser& StrataAudioProcessor::getPreSpectrumAnalyser()
{
    return audioEngine.getPreSpectrumAnalyser();
}

strata::SpectrumAnalyser& StrataAudioProcessor::getPostSpectrumAnalyser()
{
    return audioEngine.getPostSpectrumAnalyser();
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
    state.active = parameterValues.bandActiveParameters[slot]->load(std::memory_order_relaxed) >= 0.5f;
    state.frequencyHz = parameterValues.bandFrequencyParameters[slot]->load(std::memory_order_relaxed);
    state.gainDb = parameterValues.bandGainParameters[slot]->load(std::memory_order_relaxed);
    state.q = parameterValues.bandQParameters[slot]->load(std::memory_order_relaxed);
    state.shape = strata::shapeFromParameter(parameterValues.bandShapeParameters[slot]->load(std::memory_order_relaxed));
    state.slopeDbPerOctave = strata::slopeFromParameter(parameterValues.bandSlopeParameters[slot]->load(std::memory_order_relaxed));
    state.dynamicRangeDb = parameterValues.bandDynamicRangeParameters[slot]->load(std::memory_order_relaxed);
    state.isRegion = juce::roundToInt(parameterValues.bandTypeParameters[slot]->load(std::memory_order_relaxed)) == 1;
    state.lowFrequencyHz = parameterValues.bandLowFrequencyParameters[slot]->load(std::memory_order_relaxed);
    state.highFrequencyHz = parameterValues.bandHighFrequencyParameters[slot]->load(std::memory_order_relaxed);
    state.dynamicsMode = juce::roundToInt(parameterValues.bandDynamicsModeParameters[slot]->load(std::memory_order_relaxed));
    state.thresholdDb = parameterValues.bandThresholdParameters[slot]->load(std::memory_order_relaxed);
    state.ratio = parameterValues.bandRatioParameters[slot]->load(std::memory_order_relaxed);
    state.kneeDb = parameterValues.bandKneeParameters[slot]->load(std::memory_order_relaxed);
    state.attackMs = parameterValues.bandAttackParameters[slot]->load(std::memory_order_relaxed);
    state.releaseMs = parameterValues.bandReleaseParameters[slot]->load(std::memory_order_relaxed);
    state.autoRelease = parameterValues.bandAutoReleaseParameters[slot]->load(std::memory_order_relaxed) >= 0.5f;
    state.rangeDb = parameterValues.bandRangeParameters[slot]->load(std::memory_order_relaxed);
    state.gainReductionDb = getRegionGainReductionDb(index);
    state.envelopeDb = getRegionEnvelopeDb(index);
    state.routing = juce::roundToInt(parameterValues.bandRoutingParameters[slot]->load(std::memory_order_relaxed));
    state.detector = juce::roundToInt(parameterValues.bandDetectorParameters[slot]->load(std::memory_order_relaxed));
    state.lookahead = juce::roundToInt(parameterValues.bandLookaheadParameters[slot]->load(std::memory_order_relaxed));
    state.direction = juce::roundToInt(parameterValues.bandDirectionParameters[slot]->load(std::memory_order_relaxed));
    state.sidechain = juce::roundToInt(parameterValues.bandSidechainParameters[slot]->load(std::memory_order_relaxed));
    state.audition = parameterValues.bandAuditionParameters[slot]->load(std::memory_order_relaxed) >= 0.5f;
    state.muted = parameterValues.bandMuteParameters[slot]->load(std::memory_order_relaxed) >= 0.5f;
    state.soloed = parameterValues.bandSoloParameters[slot]->load(std::memory_order_relaxed) >= 0.5f;
    state.bypassed = parameterValues.bandBypassParameters[slot]->load(std::memory_order_relaxed) >= 0.5f;
    state.outputGainDb = parameterValues.bandOutputGainParameters[slot]->load(std::memory_order_relaxed);
    state.limiter = parameterValues.bandLimiterParameters[slot]->load(std::memory_order_relaxed) >= 0.5f;
    state.saturationEnabled = parameterValues.bandSaturationEnabledParameters[slot]->load(std::memory_order_relaxed) >= 0.5f;
    state.saturationModel = juce::roundToInt(parameterValues.bandSaturationModelParameters[slot]->load(std::memory_order_relaxed));
    state.saturationDriveDb = parameterValues.bandSaturationDriveParameters[slot]->load(std::memory_order_relaxed);
    state.saturationMixPercent = parameterValues.bandSaturationMixParameters[slot]->load(std::memory_order_relaxed);
    state.saturationOversamplingFactor = strata::saturationFactorFromParameter(parameterValues.bandSaturationOversamplingParameters[slot]->load(std::memory_order_relaxed));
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
        if (parameterValues.bandActiveParameters[static_cast<std::size_t>(index)]->load(std::memory_order_relaxed) >= 0.5f)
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
        if (parameterValues.bandActiveParameters[static_cast<std::size_t>(index)]->load(std::memory_order_relaxed) >= 0.5f)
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
    return audioEngine.getRegionGainReductionDb(index);
}

float StrataAudioProcessor::getRegionEnvelopeDb(int index) const
{
    return audioEngine.getRegionEnvelopeDb(index);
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
    auto state = parameters.copyState();
    state.setProperty("stateVersion", currentStateVersion, nullptr);

    if (auto xml = state.createXml())
        copyXmlToBinary(*xml, destData);
}

void StrataAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary(data, sizeInBytes))
        if (xml->hasTagName(parameters.state.getType()))
        {
            auto state = juce::ValueTree::fromXml(*xml);

            if (migrateStateTree(state))
                applyValueTreeState(state);
        }
}

bool StrataAudioProcessor::migrateStateTree(juce::ValueTree& state)
{
    auto version = static_cast<int>(state.getProperty("stateVersion", 0));

    if (version < 0 || version > currentStateVersion)
        return false;

    while (version < currentStateVersion)
    {
        state.setProperty("stateVersion", version + 1, nullptr);
        ++version;
    }

    return true;
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new StrataAudioProcessor();
}
