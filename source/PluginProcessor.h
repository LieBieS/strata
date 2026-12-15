#pragma once

#include <JuceHeader.h>

#include "engine/BandModel.h"
#include "dsp/StaticEQBand.h"
#include "dsp/analysis/SpectrumAnalyser.h"
#include "ui/display/BandVisualState.h"

class StrataAudioProcessor final : public juce::AudioProcessor,
                                     public strata::BandController,
                                     public strata::SpectrumAnalyserProvider,
                                     public strata::BandVisualStateProvider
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

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    juce::AudioProcessorValueTreeState parameters;

    std::atomic<float>* inputGainParameter = nullptr;
    std::atomic<float>* outputGainParameter = nullptr;
    std::atomic<float>* dryWetParameter = nullptr;
    std::atomic<float>* modeParameter = nullptr;
    std::atomic<float>* msEncodeParameter = nullptr;
    std::array<std::atomic<float>*, strata::BandModel::maxBands> bandActiveParameters {};
    std::array<std::atomic<float>*, strata::BandModel::maxBands> bandFrequencyParameters {};
    std::array<std::atomic<float>*, strata::BandModel::maxBands> bandGainParameters {};
    std::array<std::atomic<float>*, strata::BandModel::maxBands> bandQParameters {};

    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> inputGainSmoothed { 1.0f };
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> outputGainSmoothed { 1.0f };
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> wetSmoothed { 1.0f };
    juce::AudioBuffer<float> dryBuffer;
    strata::BandModel bands;
    strata::SpectrumAnalyser spectrumAnalyser;
    std::array<strata::StaticEQBand, strata::BandModel::maxBands> staticEqBands;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(StrataAudioProcessor)
};
