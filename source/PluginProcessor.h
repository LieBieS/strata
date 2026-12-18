#pragma once

#include <JuceHeader.h>

#include "engine/AudioEngine.h"
#include "engine/BandModel.h"
#include "engine/ProcessorParameterValues.h"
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
    explicit StrataAudioProcessor(juce::File presetRoot = {});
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
    strata::SpectrumAnalyser& getPreSpectrumAnalyser() override;
    strata::SpectrumAnalyser& getPostSpectrumAnalyser() override;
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

    static constexpr int currentStateVersion = 1;

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    static bool migrateStateTree(juce::ValueTree& state);

    juce::String bandParameterId(int index, const char* suffix) const;
    juce::RangedAudioParameter* bandParameter(int index, const char* suffix);
    void setBandParameterValue(int index, const char* suffix, float value);
    void setBandParameterNormalised(int index, const char* suffix, float value);
    void parameterValueChanged(int parameterIndex, float newValue) override;
    void parameterGestureChanged(int parameterIndex, bool gestureIsStarting) override;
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

    strata::ProcessorParameterValues parameterValues;
    strata::AudioEngine audioEngine;


    std::array<int, maximumParameterIndices> parameterBandIndices {};
    std::array<strata::BandParameterKind, maximumParameterIndices> parameterKinds {};
    std::array<juce::RangedAudioParameter*, maximumParameterIndices> parametersByIndex {};
    juce::ValueTree undoGestureStartState;
    int undoGestureDepth = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(StrataAudioProcessor)
};
