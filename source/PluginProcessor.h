#pragma once

#include <JuceHeader.h>

#include "engine/BandModel.h"
#include "engine/PresetManager.h"
#include "engine/WorkflowController.h"
#include "dsp/analysis/SpectrumAnalyser.h"
#include "dsp/dynamics/RegionDynamicsBand.h"
#include "dsp/dynamics/PointDynamicsBand.h"
#include "dsp/saturation/BandSaturationProcessor.h"
#include "dsp/IntegerBlockDelayLine.h"
#include "ui/display/BandVisualState.h"
#include "ui/display/BandInteractionController.h"

class StrataAudioProcessor final : public juce::AudioProcessor,
                                     private juce::AudioProcessorParameter::Listener,
                                     public strata::BandController,
                                     public strata::SpectrumAnalyserProvider,
                                     public strata::BandVisualStateProvider,
                                     public strata::BandInteractionController,
                                     public strata::RegionDynamicsMeterProvider,
                                     public strata::WorkflowController
{
public:
    StrataAudioProcessor();
    ~StrataAudioProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override;

    const juce::String getName() const override;
    bool acceptsMidi() const override;
    bool producesMidi() const override;
    bool isMidiEffect() const override;
    double getTailLengthSeconds() const override;

    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override;
    void changeProgramName(int index, const juce::String& newName) override;

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;
    juce::AudioProcessorValueTreeState& getParameterState() noexcept { return parameters; }

    int addBand(const strata::BandSpec& spec) override;
    bool removeBand(int index) override;
    bool isBandActive(int index) const override;
    std::uint32_t activeBandMask() const override;
    strata::SpectrumAnalyser& getSpectrumAnalyser() override;
    int getNumVisualBands() const override;
    strata::BandVisualState getVisualBandState(int index) const override;
    double getVisualSampleRate() const override;

    int createPointBand(float frequencyHz, float gainDb) override;
    void deleteBand(int index) override;
    void selectBand(int index) override;
    void toggleBandSelection(int index) override;
    bool isBandSelected(int index) const override;
    int getSelectedBand() const override;
    void setBandFrequency(int index, float frequencyHz) override;
    void setBandGain(int index, float gainDb) override;
    void setBandQ(int index, float q) override;
    void setBandShape(int index, strata::TPTShape shape) override;
    void setBandSlope(int index, int slopeDbPerOctave) override;
    void setBandDynamicRange(int index, float rangeDb) override;
    int createRegionBand(float lowFrequencyHz, float highFrequencyHz) override;
    void setBandType(int index, bool isRegion) override;
    void setBandRegionFrequencies(int index, float lowFrequencyHz, float highFrequencyHz) override;
    void setBandDynamicsControl(int index, const char* control, float value) override;
    void beginBandGesture(int index) override;
    void endBandGesture(int index) override;
    bool supportsBandPlaybackStateControl() const override { return true; }
    void setBandSoloed(int index, bool soloed) override;
    void setBandMuted(int index, bool muted) override;
    void setBandBypassed(int index, bool bypassed) override;
    float getRegionGainReductionDb(int index) const override;
    float getRegionEnvelopeDb(int index) const override;

    void setInputGainDb(float value) override;
    void setOutputGainDb(float value) override;
    void setDryWetPercent(float value) override;
    void setProcessingMode(int modeIndex) override;
    void setLinearPhaseResolution(int resolutionIndex) override;
    void setMidSideEncode(bool enabled) override;
    void setAnalyserPost(bool enabled) override;
    void setBypassed(bool enabled) override;
    void setGainMatchBypass(bool enabled) override;
    void beginGlobalGesture() override;
    void endGlobalGesture() override;
    float getInputGainDb() const override;
    float getOutputGainDb() const override;
    float getDryWetPercent() const override;
    int getProcessingMode() const override;
    int getLinearPhaseResolution() const override;
    bool isMidSideEncodeEnabled() const override;
    bool isAnalyserPostEnabled() const override;
    bool isBypassed() const override;
    bool isGainMatchBypassEnabled() const override;
    double getCpuLoadPercentage() const override;
    int getLatencySampleCount() const override;
    int getPlaybackLatencySampleCount() const;
    double getSampleRateForReadouts() const override;
    int getOversamplingFactor() const override;
    bool supportsModeSwitching() const;
    bool supportsDynamicProcessing() const;
    juce::String getProcessingModeStatus() const override;
    bool undo() override;
    bool redo() override;
    bool canUndo() const override;
    bool canRedo() const override;
    juce::String getUndoDescription() const override;
    juce::String getRedoDescription() const override;
    void toggleAB() override;
    int getActiveCompareSlot() const override;
    void scanPresets() override;
    const std::vector<strata::PresetInfo>& getPresetList() const override;
    juce::Result loadPreset(const juce::File& file) override;
    juce::Result saveUserPreset(const juce::String& name) override;
    juce::String getCurrentPresetName() const override;

    juce::ValueTree copyParameterState();
    void applyValueTreeState(const juce::ValueTree& state);

private:
    enum class BandParameterKind : std::uint8_t
    {
        none,
        active,
        gain,
        shape,
        type,
        dynamicsMode,
        latency
    };

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    juce::String bandParameterId(int index, const char* suffix) const;
    juce::RangedAudioParameter* bandParameter(int index, const char* suffix);
    void setBandParameterValue(int index, const char* suffix, float value);
    void setBandParameterNormalised(int index, const char* suffix, float value);
    strata::RegionDynamicsSettings regionSettingsForBand(int index) const noexcept;
    strata::PointDynamicsSettings pointSettingsForBand(int index) const noexcept;
    void parameterValueChanged(int parameterIndex, float newValue) override;
    void parameterGestureChanged(int parameterIndex, bool gestureIsStarting) override;
    void updateCachedBandBits(int index,
                              BandParameterKind changedKind = BandParameterKind::none,
                              float changedValue = 0.0f) noexcept;
    void refreshCachedBandBits() noexcept;
    void refreshLatencyConfiguration(int changedBandIndex = -1,
                                     BandParameterKind changedKind = BandParameterKind::none,
                                     float changedValue = 0.0f);
    bool usesAnyDynamics(int changedBandIndex = -1,
                         BandParameterKind changedKind = BandParameterKind::none,
                         float changedValue = 0.0f) const noexcept;
    bool usesAnySaturation(int changedBandIndex = -1,
                           BandParameterKind changedKind = BandParameterKind::none,
                           float changedValue = 0.0f) const noexcept;
    bool usesLinearPhaseMode() const noexcept;
    int linearPhaseTapsFromParameter() const noexcept;
    int linearLatencySamplesForTaps(int taps) const noexcept;
    int latencySamplesForConfiguration(bool linearPhase, int taps) const noexcept;
    void commitModeTransition() noexcept;
    void setGlobalParameterValue(const char* parameterId, float value);
    void setGlobalParameterNormalised(const char* parameterId, float value);
    void beginUndoCapture();
    void endUndoCapture(const juce::String& transactionName);
    void resetCompareStates();
    std::vector<strata::FactoryPresetDefinition> createFactoryPresetDefinitions();
    void setParameterValueForFactory(const char* parameterId, float value);

    template <typename EditFunction>
    void performUndoableEdit(const juce::String& transactionName, EditFunction&& edit)
    {
        beginUndoCapture();
        edit();
        endUndoCapture(transactionName);
    }

    static constexpr int maximumParameterIndices = 1024;

    juce::UndoManager undoManager { 200, 40 };
    juce::AudioProcessorValueTreeState parameters;
    strata::PresetManager presetManager;
    std::array<juce::ValueTree, 2> compareStates;
    int activeCompareSlot = 0;
    juce::String currentPresetName;
    std::uint32_t selectedBandMask = 1;
    int selectedBand = 0;

    std::atomic<float>* inputGainParameter = nullptr;
    std::atomic<float>* outputGainParameter = nullptr;
    std::atomic<float>* dryWetParameter = nullptr;
    std::atomic<float>* modeParameter = nullptr;
    std::atomic<float>* msEncodeParameter = nullptr;
    std::atomic<float>* analyserPostParameter = nullptr;
    std::atomic<float>* bypassParameter = nullptr;
    std::atomic<float>* gainMatchBypassParameter = nullptr;
    std::array<std::atomic<float>*, strata::BandModel::maxBands> bandActiveParameters {};
    std::array<std::atomic<float>*, strata::BandModel::maxBands> bandFrequencyParameters {};
    std::array<std::atomic<float>*, strata::BandModel::maxBands> bandGainParameters {};
    std::array<std::atomic<float>*, strata::BandModel::maxBands> bandQParameters {};
    std::array<std::atomic<float>*, strata::BandModel::maxBands> bandShapeParameters {};
    std::array<std::atomic<float>*, strata::BandModel::maxBands> bandSlopeParameters {};
    std::array<std::atomic<float>*, strata::BandModel::maxBands> bandDynamicRangeParameters {};
    std::array<std::atomic<float>*, strata::BandModel::maxBands> bandTypeParameters {};
    std::array<std::atomic<float>*, strata::BandModel::maxBands> bandLowFrequencyParameters {};
    std::array<std::atomic<float>*, strata::BandModel::maxBands> bandHighFrequencyParameters {};
    std::array<std::atomic<float>*, strata::BandModel::maxBands> bandDynamicsModeParameters {};
    std::array<std::atomic<float>*, strata::BandModel::maxBands> bandThresholdParameters {};
    std::array<std::atomic<float>*, strata::BandModel::maxBands> bandRatioParameters {};
    std::array<std::atomic<float>*, strata::BandModel::maxBands> bandKneeParameters {};
    std::array<std::atomic<float>*, strata::BandModel::maxBands> bandAttackParameters {};
    std::array<std::atomic<float>*, strata::BandModel::maxBands> bandReleaseParameters {};
    std::array<std::atomic<float>*, strata::BandModel::maxBands> bandAutoReleaseParameters {};
    std::array<std::atomic<float>*, strata::BandModel::maxBands> bandRangeParameters {};
    std::array<std::atomic<float>*, strata::BandModel::maxBands> bandDetectorParameters {};
    std::array<std::atomic<float>*, strata::BandModel::maxBands> bandLookaheadParameters {};
    std::array<std::atomic<float>*, strata::BandModel::maxBands> bandRoutingParameters {};
    std::array<std::atomic<float>*, strata::BandModel::maxBands> bandDirectionParameters {};
    std::array<std::atomic<float>*, strata::BandModel::maxBands> bandSidechainParameters {};
    std::array<std::atomic<float>*, strata::BandModel::maxBands> bandAuditionParameters {};
    std::array<std::atomic<float>*, strata::BandModel::maxBands> bandMuteParameters {};
    std::array<std::atomic<float>*, strata::BandModel::maxBands> bandSoloParameters {};
    std::array<std::atomic<float>*, strata::BandModel::maxBands> bandBypassParameters {};
    std::array<std::atomic<float>*, strata::BandModel::maxBands> bandOutputGainParameters {};
    std::array<std::atomic<float>*, strata::BandModel::maxBands> bandLimiterParameters {};
    std::array<std::atomic<float>*, strata::BandModel::maxBands> bandSaturationEnabledParameters {};
    std::array<std::atomic<float>*, strata::BandModel::maxBands> bandSaturationModelParameters {};
    std::array<std::atomic<float>*, strata::BandModel::maxBands> bandSaturationDriveParameters {};
    std::array<std::atomic<float>*, strata::BandModel::maxBands> bandSaturationMixParameters {};
    std::array<std::atomic<float>*, strata::BandModel::maxBands> bandSaturationOversamplingParameters {};
    std::atomic<float>* linearPhaseResolutionParameter = nullptr;

    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> inputGainSmoothed { 1.0f };
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> outputGainSmoothed { 1.0f };
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> wetSmoothed { 1.0f };
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> bypassMixSmoothed { 0.0f };
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> bypassCompensationSmoothed { 1.0f };
    juce::AudioBuffer<float> dryBuffer;
    juce::AudioBuffer<float> inputBuffer;
    strata::BandModel bands;
    strata::SpectrumAnalyser spectrumAnalyser;
    std::array<strata::PointDynamicsBand, strata::BandModel::maxBands> pointDynamicsBands;
    std::array<strata::RegionDynamicsBand, strata::BandModel::maxBands> regionDynamicsBands;
    std::array<juce::AudioBuffer<float>, strata::BandModel::maxBands> regionBandBuffers;
    std::array<juce::AudioBuffer<float>, strata::BandModel::maxBands> regionDetectorBuffers;
    juce::AudioBuffer<float> regionInputBuffer;
    juce::AudioBuffer<float> detectorInputBuffer;
    juce::AudioBuffer<float> untouchedBuffer;
    juce::AudioBuffer<float> regionSourceBuffer;
    juce::AudioBuffer<float> pointDetectorBuffer;
    juce::AudioBuffer<float> auditionBuffer;
    juce::AudioBuffer<float> sidechainInputBuffer;
    juce::AudioBuffer<float> linearInputBuffer;
    juce::AudioBuffer<float> pointWorkBuffer;
    juce::AudioBuffer<float> pointReferenceBuffer;
    juce::AudioBuffer<float> saturationProcessedBuffer;
    juce::AudioBuffer<float> saturationReferenceBuffer;
    juce::AudioBuffer<float> saturationDeltaBuffer;
    std::array<strata::BandSaturationProcessor, strata::BandModel::maxBands> saturationProcessors;
    strata::IntegerBlockDelayLine lookaheadDelayLine;
    strata::IntegerBlockDelayLine sidechainDelayLine;
    strata::IntegerBlockDelayLine bypassDelayLine;
    std::array<int, maximumParameterIndices> parameterBandIndices {};
    std::array<BandParameterKind, maximumParameterIndices> parameterKinds {};
    std::array<juce::RangedAudioParameter*, maximumParameterIndices> parametersByIndex {};
    std::atomic<std::uint32_t> cachedActiveBandBits { 0 };
    std::atomic<std::uint32_t> cachedRegionBandBits { 0 };
    std::atomic<std::uint32_t> cachedStaticParameterBits { 0 };
    juce::ValueTree undoGestureStartState;
    int undoGestureDepth = 0;
    float inputLevelMeanSquare = 0.0f;
    float outputLevelMeanSquare = 0.0f;
    float measuredBypassCompensation = 1.0f;
    float levelSmoothingAmount = 0.05f;
    double millisecondsPerSample = 0.0;
    double preparedSampleRate = 0.0;
    double smoothedCpuLoad = 0.0;
    std::atomic<float> cpuLoadPercentage { 0.0f };
    int maximumDynamicsLookaheadSamples = 0;
    int lookaheadLatencySamples = 0;
    std::atomic<int> preparedSaturationLatencySamples { 0 };
    int currentProcessingMode = 0;
    int pendingProcessingMode = 0;
    int currentLinearPhaseTaps = 0;
    int pendingLinearPhaseTaps = 0;
    int modeTransitionPosition = -1;
    bool modeTransitionCommitted = true;
    int modeCrossfadeSamples = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(StrataAudioProcessor)
};
