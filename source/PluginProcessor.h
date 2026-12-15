#pragma once

#include <JuceHeader.h>

#include "engine/BandModel.h"
#include "dsp/StaticEQBand.h"
#include "dsp/analysis/SpectrumAnalyser.h"
#include "ui/display/BandVisualState.h"
#include "ui/display/BandInteractionController.h"

class StrataAudioProcessor final : public juce::AudioProcessor,
                                     public strata::BandController,
                                     public strata::SpectrumAnalyserProvider,
                                     public strata::BandVisualStateProvider,
                                     public strata::BandInteractionController
{
public:
    StrataAudioProcessor();
    ~StrataAudioProcessor() override = default;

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
    void beginBandGesture(int index) override;
    void endBandGesture(int index) override;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    juce::String bandParameterId(int index, const char* suffix) const;
    juce::RangedAudioParameter* bandParameter(int index, const char* suffix);
    void setBandParameterValue(int index, const char* suffix, float value);
    void setBandParameterNormalised(int index, const char* suffix, float value);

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

    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> inputGainSmoothed { 1.0f };
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> outputGainSmoothed { 1.0f };
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> wetSmoothed { 1.0f };
    juce::AudioBuffer<float> dryBuffer;
    strata::BandModel bands;
    strata::SpectrumAnalyser spectrumAnalyser;
    std::array<strata::StaticEQBand, strata::BandModel::maxBands> staticEqBands;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(StrataAudioProcessor)
};
