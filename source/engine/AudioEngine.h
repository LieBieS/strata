#pragma once

#include <JuceHeader.h>

#include "BandModel.h"
#include "ParameterConversions.h"
#include "ProcessorParameterValues.h"
#include "../dsp/analysis/SpectrumAnalyser.h"
#include "../dsp/dynamics/PointDynamicsBand.h"
#include "../dsp/dynamics/RegionDynamicsBand.h"
#include "../dsp/saturation/BandSaturationProcessor.h"
#include "../dsp/IntegerBlockDelayLine.h"

#include <functional>

namespace strata
{
// Coordinates the complete realtime processing graph for one Strata instance.
//
// The processor shell owns parameter lifecycle and host interaction; this
// engine owns sample routing, latency bookkeeping, band DSP objects and all
// audio thread work buffers. Once prepare() has run, process() must not
// allocate or take locks. Any control data crossing from the UI or parameter
// thread is therefore either copied into POD settings for one block or
// exchanged through atomics and lock free fifos.
class AudioEngine final
{
public:
    explicit AudioEngine(ProcessorParameterValues& parameterValues);

    void setLatencyChangedCallback(std::function<void(int)> callback);
    void prepare(double sampleRate, int samplesPerBlock, int outputChannels);
    void process(juce::AudioBuffer<float>& mainBuffer,
                 const juce::AudioBuffer<float>* sidechainBuffer,
                 bool externalSidechainAvailable,
                 int reportedLatencySamples);

    BandModel& getBandModel() noexcept { return bands; }
    const BandModel& getBandModel() const noexcept { return bands; }
    SpectrumAnalyser& getSpectrumAnalyser() noexcept { return postSpectrumAnalyser; }
    SpectrumAnalyser& getPreSpectrumAnalyser() noexcept { return preSpectrumAnalyser; }
    SpectrumAnalyser& getPostSpectrumAnalyser() noexcept { return postSpectrumAnalyser; }

    void updateCachedBandBits(int index,
                              BandParameterKind changedKind = BandParameterKind::none,
                              float changedValue = 0.0f) noexcept;
    void refreshCachedBandBits() noexcept;
    void refreshLatencyConfiguration(int changedBandIndex = -1,
                                     BandParameterKind changedKind = BandParameterKind::none,
                                     float changedValue = 0.0f,
                                     double fallbackSampleRate = 0.0);

    double getCpuLoadPercentage() const noexcept;
    double getPreparedSampleRate() const noexcept { return preparedSampleRate; }
    int getOversamplingFactor() const noexcept;
    float getRegionGainReductionDb(int index) const noexcept;
    float getRegionEnvelopeDb(int index) const noexcept;

private:
    // Immutable per block routing context. Freezing these decisions before
    // the pipeline starts prevents a parameter update from changing latency
    // coordinates or solo behaviour halfway through a buffer.
    struct ProcessingFrame
    {
        juce::AudioBuffer<float>& mainBuffer;
        int numSamples;
        int numChannels;
        bool inputGainActive;
        bool midSideActive;
        bool wetActive;
        bool linearPhaseActive;
        bool auditionActive;
        bool soloActive;
        int totalLatencySamples;
        int linearLatencySamples;
        int saturationLatencySamples;
        std::uint32_t activeBandBits;
        std::uint32_t regionBandBits;
        bool externalSidechainAvailable;
    };

    struct PlaybackState
    {
        bool auditionActive = false;
        bool soloActive = false;
    };

    void updateSmoothedControlTargets();
    void updatePendingProcessingMode() noexcept;
    PlaybackState analysePlaybackState(std::uint32_t activeBits, std::uint32_t regionBits) const noexcept;
    void captureSidechain(const juce::AudioBuffer<float>* sidechainBuffer, const ProcessingFrame& frame);
    void prepareMainInput(const ProcessingFrame& frame);
    void processRegionBands(const ProcessingFrame& frame);
    void processPointBands(const ProcessingFrame& frame);
    void applyDryWetMix(const ProcessingFrame& frame);
    void applyModeTransition(const ProcessingFrame& frame);
    void applyBypassMix(const ProcessingFrame& frame);
    void updateCpuLoadMeasurement(int numSamples, std::int64_t startTime) noexcept;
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
    RegionDynamicsSettings regionSettingsForBand(int index) const noexcept;
    PointDynamicsSettings pointSettingsForBand(int index) const noexcept;
    void reportLatencySamples(int latencySamples) noexcept;

    // parameters is a reference to processor owned atomic value slots. The
    // engine never takes ownership of parameter lifetime, which keeps the
    // threading contract explicit: host parameter objects must outlive the
    // audio engine.
    ProcessorParameterValues& parameters;
    std::function<void(int)> latencyChangedCallback;

    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> inputGainSmoothed { 1.0f };
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> outputGainSmoothed { 1.0f };
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> wetSmoothed { 1.0f };
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> bypassMixSmoothed { 0.0f };
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> bypassCompensationSmoothed { 1.0f };
    // Every buffer below is preallocated in prepare(). They are members
    // rather than locals so the audio callback never depends on the JUCE or
    // system allocator, and so recursive DSP state never aliases a temporary
    // whose lifetime accidentally ends inside the callback.
    juce::AudioBuffer<float> dryBuffer;
    juce::AudioBuffer<float> inputBuffer;
    BandModel bands;
    SpectrumAnalyser preSpectrumAnalyser;
    SpectrumAnalyser postSpectrumAnalyser;
    std::array<PointDynamicsBand, BandModel::maxBands> pointDynamicsBands;
    std::array<RegionDynamicsBand, BandModel::maxBands> regionDynamicsBands;
    std::array<juce::AudioBuffer<float>, BandModel::maxBands> regionBandBuffers;
    std::array<juce::AudioBuffer<float>, BandModel::maxBands> regionDetectorBuffers;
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
    std::array<BandSaturationProcessor, BandModel::maxBands> saturationProcessors;
    IntegerBlockDelayLine lookaheadDelayLine;
    IntegerBlockDelayLine sidechainDelayLine;
    IntegerBlockDelayLine bypassDelayLine;
    // Cached masks collapse inexpensive yes/no routing decisions into a
    // single relaxed load on the audio thread. They are optimisation state,
    // not authoritative parameter state, and can always be rebuilt from the
    // parameter atomics.
    std::atomic<std::uint32_t> cachedActiveBandBits { 0 };
    std::atomic<std::uint32_t> cachedRegionBandBits { 0 };
    std::atomic<std::uint32_t> cachedStaticParameterBits { 0 };
    float inputLevelMeanSquare = 0.0f;
    float outputLevelMeanSquare = 0.0f;
    float measuredBypassCompensation = 1.0f;
    float levelSmoothingAmount = 0.05f;
    double millisecondsPerSample = 0.0;
    double preparedSampleRate = 0.0;
    double smoothedCpuLoad = 0.0;
    std::atomic<float> cpuLoadPercentage { 0.0f };
    // Latency and mode transition state is deliberately explicit. Linear
    // phase changes alter the latency reported to the host, so the engine
    // separates the currently sounding configuration from the pending target
    // until the output has been faded through silence.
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

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AudioEngine)
};
}
