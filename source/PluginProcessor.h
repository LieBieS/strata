#pragma once

#include <JuceHeader.h>

#include "engine/BandModel.h"
#include "dsp/StaticEQBand.h"
#include "dsp/analysis/SpectrumAnalyser.h"
#include "dsp/dynamics/RegionDynamicsBand.h"
#include "dsp/IntegerBlockDelayLine.h"
#include "ui/display/BandVisualState.h"
#include "ui/display/BandInteractionController.h"

class StrataAudioProcessor final : public juce::AudioProcessor,
                                     private juce::AudioProcessorParameter::Listener,
                                     public strata::BandController,
                                     public strata::SpectrumAnalyserProvider,
                                     public strata::BandVisualStateProvider,
                                     public strata::BandInteractionController,
                                     public strata::RegionDynamicsMeterProvider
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
    float getRegionGainReductionDb(int index) const override;
    float getRegionEnvelopeDb(int index) const override;

private:
    enum class BandParameterKind : std::uint8_t
    {
        none,
        active,
        gain,
        shape,
        type
    };

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    juce::String bandParameterId(int index, const char* suffix) const;
    juce::RangedAudioParameter* bandParameter(int index, const char* suffix);
    void setBandParameterValue(int index, const char* suffix, float value);
    void setBandParameterNormalised(int index, const char* suffix, float value);
    strata::RegionDynamicsSettings regionSettingsForBand(int index) const noexcept;
    void parameterValueChanged(int parameterIndex, float newValue) override;
    void parameterGestureChanged(int parameterIndex, bool gestureIsStarting) override;
    void updateCachedBandBits(int index,
                              BandParameterKind changedKind = BandParameterKind::none,
                              float changedValue = 0.0f) noexcept;

    static constexpr int maximumParameterIndices = 1024;

    juce::AudioProcessorValueTreeState parameters;
    std::uint32_t selectedBandMask = 1;
    int selectedBand = 0;

    std::atomic<float>* inputGainParameter = nullptr;
    std::atomic<float>* outputGainParameter = nullptr;
    std::atomic<float>* dryWetParameter = nullptr;
    std::atomic<float>* modeParameter = nullptr;
    std::atomic<float>* msEncodeParameter = nullptr;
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

    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> inputGainSmoothed { 1.0f };
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> outputGainSmoothed { 1.0f };
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> wetSmoothed { 1.0f };
    juce::AudioBuffer<float> dryBuffer;
    strata::BandModel bands;
    strata::SpectrumAnalyser spectrumAnalyser;
    std::array<strata::StaticEQBand, strata::BandModel::maxBands> staticEqBands;
    std::array<strata::RegionDynamicsBand, strata::BandModel::maxBands> regionDynamicsBands;
    std::array<juce::AudioBuffer<float>, strata::BandModel::maxBands> regionBandBuffers;
    std::array<juce::AudioBuffer<float>, strata::BandModel::maxBands> regionDetectorBuffers;
    juce::AudioBuffer<float> regionInputBuffer;
    juce::AudioBuffer<float> detectorInputBuffer;
    juce::AudioBuffer<float> untouchedBuffer;
    strata::IntegerBlockDelayLine lookaheadDelayLine;
    std::array<int, maximumParameterIndices> parameterBandIndices {};
    std::array<BandParameterKind, maximumParameterIndices> parameterKinds {};
    std::array<juce::RangedAudioParameter*, maximumParameterIndices> parametersByIndex {};
    std::atomic<std::uint32_t> cachedActiveBandBits { 0 };
    std::atomic<std::uint32_t> cachedRegionBandBits { 0 };
    std::atomic<std::uint32_t> cachedStaticParameterBits { 0 };
    std::uint32_t staticTailBits = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(StrataAudioProcessor)
};
