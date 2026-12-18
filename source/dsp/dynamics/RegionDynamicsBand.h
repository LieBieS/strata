#pragma once

#include "../crossover/RegionExtractionFilter.h"
#include "../crossover/LinearPhaseExtractionFilter.h"
#include "EnvelopeDetector.h"
#include "GainComputer.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <array>
#include <atomic>

namespace strata
{

class RegionDynamicsMeterProvider
{
public:
    virtual ~RegionDynamicsMeterProvider() = default;
    virtual float getRegionGainReductionDb(int index) const = 0;
    virtual float getRegionEnvelopeDb(int index) const = 0;
};
// Plain block scoped settings for one extracted frequency region. Region
// bands have both static and dynamic gain because their extracted slice is
// later reconstructed as an additive delta by AudioEngine.
struct RegionDynamicsSettings
{
    float lowFrequencyHz = 20.0f;
    float highFrequencyHz = 20000.0f;
    int lowSlopeDbPerOctave = 24;
    int highSlopeDbPerOctave = 24;
    float staticGainDb = 0.0f;
    float thresholdDb = -24.0f;
    float ratio = 4.0f;
    float kneeDb = 6.0f;
    float attackMs = 10.0f;
    float releaseMs = 100.0f;
    float rangeDb = 60.0f;
    float dynamicRangeDb = 0.0f;
    float outputGainDb = 0.0f;
    bool autoRelease = false;
    DetectorMode detectorMode = DetectorMode::peak;
    DynamicsDirection direction = DynamicsDirection::downward;
    int dynamicsMode = 0;
    bool dynamicsEnabled = false;
    bool bypassed = false;
    bool muted = false;
    bool soloed = false;
    bool audition = false;
    bool externalSidechain = false;
    int linearPhaseTaps = 2049;
};

// Dynamics processor for one frequency region.
//
// Extraction and gain application are split into separate calls. AudioEngine
// needs the untouched extracted slice as a reference so it can convert the
// processed slice into an additive delta. This class therefore exposes the
// intermediate representation instead of hiding extraction inside
// processBlock().
class RegionDynamicsBand
{
public:
    static constexpr int maximumChannels = 2;

    void prepare(double sampleRate, double smoothingSeconds) noexcept
    {
        for (auto& extractor : audioExtractors)
            extractor.prepare(sampleRate);

        for (auto& extractor : detectorExtractors)
            extractor.prepare(sampleRate);

        linearPhaseExtractor.prepare(sampleRate);
        detector.prepare(sampleRate);
        meterAttackCoefficient = std::exp(-1.0 / (sampleRate * 0.010));
        meterReleaseCoefficient = std::exp(-1.0 / (sampleRate * 0.150));
        staticGainSmoothed.reset(sampleRate, smoothingSeconds);
        staticGainSmoothed.setCurrentAndTargetValue(1.0f);
        outputGainSmoothed.reset(sampleRate, smoothingSeconds);
        outputGainSmoothed.setCurrentAndTargetValue(1.0f);
    }

    void setSettings(const RegionDynamicsSettings& settings) noexcept
    {
        currentSettings = settings;

        for (auto& extractor : audioExtractors)
            extractor.setRange(settings.lowFrequencyHz,
                               settings.highFrequencyHz,
                               settings.lowSlopeDbPerOctave,
                               settings.highSlopeDbPerOctave);

        for (auto& extractor : detectorExtractors)
            extractor.setRange(settings.lowFrequencyHz,
                               settings.highFrequencyHz,
                               settings.lowSlopeDbPerOctave,
                               settings.highSlopeDbPerOctave);

        linearPhaseExtractor.setRange(settings.lowFrequencyHz,
                                      settings.highFrequencyHz,
                                      settings.linearPhaseTaps);
        detector.setParameters(settings.detectorMode, settings.attackMs, settings.releaseMs);
        detector.setAutoRelease(settings.autoRelease || settings.dynamicsMode == 1);
        staticGainSmoothed.setTargetValue(juce::Decibels::decibelsToGain(settings.staticGainDb));
        outputGainSmoothed.setTargetValue(juce::Decibels::decibelsToGain(settings.outputGainDb));
    }

    void snapToTargets() noexcept
    {
        staticGainSmoothed.setCurrentAndTargetValue(staticGainSmoothed.getTargetValue());
        outputGainSmoothed.setCurrentAndTargetValue(outputGainSmoothed.getTargetValue());
    }

    void reset() noexcept
    {
        for (auto& extractor : audioExtractors)
            extractor.reset();

        for (auto& extractor : detectorExtractors)
            extractor.reset();

        linearPhaseExtractor.reset();
        detector.reset();
        meteredGainReductionDb = 0.0f;
        meterFifoWriteIndex.store(0, std::memory_order_relaxed);
        meterFifoReadIndex.store(0, std::memory_order_relaxed);
        currentGainReductionDb.store(0.0f, std::memory_order_relaxed);
        currentEnvelopeDb.store(-100.0f, std::memory_order_relaxed);
    }

    // Extract matching regions from audio and detector inputs. Separate
    // minimum phase filters are required because their input histories are
    // different. Linear phase mode instead uses additional convolution
    // streams, indexed after the audio streams, so independent detector
    // material can share exactly the same kernel and latency.
    void extractBlock(const juce::AudioBuffer<float>& audioInput,
                      juce::AudioBuffer<float>& audioOutput,
                      const juce::AudioBuffer<float>& detectorInput,
                      juce::AudioBuffer<float>& detectorOutput,
                      int maximumNumSamples,
                      bool useLinearPhase = false) noexcept
    {
        const auto numChannels = std::min({ audioInput.getNumChannels(),
                                            audioOutput.getNumChannels(),
                                            detectorInput.getNumChannels(),
                                            detectorOutput.getNumChannels(),
                                            maximumChannels });
        const auto numSamples = std::min({ audioInput.getNumSamples(),
                                           audioOutput.getNumSamples(),
                                           detectorInput.getNumSamples(),
                                           detectorOutput.getNumSamples(),
                                           maximumNumSamples });

        std::array<const float*, maximumChannels> audioSources {};
        std::array<float*, maximumChannels> audioDestinations {};
        std::array<const float*, maximumChannels> detectorSources {};
        std::array<float*, maximumChannels> detectorDestinations {};
        std::array<RegionExtractionFilter*, maximumChannels> audioExtractorsPtr {};
        std::array<RegionExtractionFilter*, maximumChannels> detectorExtractorsPtr {};

        for (int channel = 0; channel < numChannels; ++channel)
        {
            audioSources[static_cast<std::size_t>(channel)] = audioInput.getReadPointer(channel);
            audioDestinations[static_cast<std::size_t>(channel)] = audioOutput.getWritePointer(channel);
            detectorSources[static_cast<std::size_t>(channel)] = detectorInput.getReadPointer(channel);
            detectorDestinations[static_cast<std::size_t>(channel)] = detectorOutput.getWritePointer(channel);
            audioExtractorsPtr[static_cast<std::size_t>(channel)] = &audioExtractors[static_cast<std::size_t>(channel)];
            detectorExtractorsPtr[static_cast<std::size_t>(channel)] = &detectorExtractors[static_cast<std::size_t>(channel)];
        }

        for (int sample = 0; sample < numSamples; ++sample)
        {
            for (int channel = 0; channel < numChannels; ++channel)
            {
                const auto channelIndex = static_cast<std::size_t>(channel);
                const auto audioValue = audioSources[channelIndex][sample];
                const auto detectorValue = detectorSources[channelIndex][sample];

                // When internal detector input is the same buffer as audio
                // input, reuse the already convolved sample. Running the same
                // convolution twice would double cost and can introduce a
                // needless stream synchronisation edge during kernel changes.
                if (useLinearPhase)
                {
                    audioDestinations[channelIndex][sample] = linearPhaseExtractor.processSample(channel, audioValue);

                    if (audioSources[channelIndex] == detectorSources[channelIndex])
                        detectorDestinations[channelIndex][sample] = audioDestinations[channelIndex][sample];
                    else
                        detectorDestinations[channelIndex][sample] = linearPhaseExtractor.processSample(maximumChannels + channel, detectorValue);
                }
                else
                {
                    audioDestinations[channelIndex][sample] = audioExtractorsPtr[channelIndex]->processSample(audioValue);
                    detectorDestinations[channelIndex][sample] = detectorExtractorsPtr[channelIndex]->processSample(detectorValue);
                }
            }
        }
    }

    // Applies one stereo-linked gain trajectory to the already extracted
    // region slice. No crossover reconstruction happens here; reconstruction
    // is deliberately owned by AudioEngine because it must account for mute,
    // solo, saturation and overlapping regions.
    void processBlock(const juce::AudioBuffer<float>& detectorBuffer,
                      juce::AudioBuffer<float>& audioBuffer,
                      int maximumNumSamples) noexcept
    {
        const auto numChannels = std::min({ detectorBuffer.getNumChannels(), audioBuffer.getNumChannels(), maximumChannels });
        const auto numSamples = std::min({ detectorBuffer.getNumSamples(), audioBuffer.getNumSamples(), maximumNumSamples });
        auto latestEnvelopeDb = -100.0f;

        for (int sample = 0; sample < numSamples; ++sample)
        {
            auto detectorInput = 0.0f;

            if (currentSettings.detectorMode == DetectorMode::rms)
            {
                for (int channel = 0; channel < numChannels; ++channel)
                {
                    const auto value = detectorBuffer.getSample(channel, sample);
                    detectorInput += value * value;
                }

                detectorInput = std::sqrt(detectorInput / static_cast<float>(std::max(1, numChannels)));
            }
            else
            {
                for (int channel = 0; channel < numChannels; ++channel)
                    detectorInput = std::max(detectorInput, std::abs(detectorBuffer.getSample(channel, sample)));
            }

            const auto envelope = detector.processSample(detectorInput);
            const auto envelopeDb = juce::Decibels::gainToDecibels(envelope, -100.0f);
            auto dynamicGainDb = 0.0;

            // Mode 2 uses the conventional threshold, ratio and knee gain
            // computer. Mode 1 instead uses the simpler signed DynEQ target;
            // both ultimately become one gain multiplier on the region slice.
            if (currentSettings.dynamicsMode == 2)
            {
                dynamicGainDb = GainComputer::computeGainDb(envelopeDb,
                                                            currentSettings.thresholdDb,
                                                            currentSettings.ratio,
                                                            currentSettings.kneeDb,
                                                            currentSettings.rangeDb,
                                                            currentSettings.direction);
            }
            else if (currentSettings.dynamicsMode == 1)
            {
                dynamicGainDb = GainComputer::computeDynEqGainDb(envelopeDb,
                                                                 currentSettings.thresholdDb,
                                                                 currentSettings.dynamicRangeDb);
            }
            const auto staticGain = staticGainSmoothed.getNextValue();
            const auto outputGain = outputGainSmoothed.getNextValue();
            const auto totalGain = staticGain * outputGain * juce::Decibels::decibelsToGain(static_cast<float>(dynamicGainDb));
            const auto meterTarget = static_cast<float>(dynamicGainDb);
            const auto meterCoefficient = meterTarget < meteredGainReductionDb ? meterAttackCoefficient : meterReleaseCoefficient;
            meteredGainReductionDb = meterTarget + static_cast<float>(meterCoefficient) * (meteredGainReductionDb - meterTarget);
            latestEnvelopeDb = envelopeDb;

            for (int channel = 0; channel < numChannels; ++channel)
            {
                auto* samples = audioBuffer.getWritePointer(channel);
                samples[sample] *= totalGain;
            }
        }

        if (numSamples > 0)
            pushMeterReading(meteredGainReductionDb, latestEnvelopeDb);
    }

    float getCurrentGainReductionDb() const noexcept
    {
        updateMeterCache();
        return currentGainReductionDb.load(std::memory_order_relaxed);
    }

    float getCurrentEnvelopeDb() const noexcept
    {
        updateMeterCache();
        return currentEnvelopeDb.load(std::memory_order_relaxed);
    }

private:
    static constexpr int meterFifoCapacity = 128;

    // Meter readings cross to the UI through a drop oldest style single
    // producer ring. Accuracy of the current visual trend matters more than
    // lossless delivery of every block, while blocking is not acceptable on
    // the audio thread.
    void pushMeterReading(float gainReductionDb, float envelopeDb) noexcept
    {
        const auto write = meterFifoWriteIndex.load(std::memory_order_relaxed);
        const auto nextWrite = (write + 1) % meterFifoCapacity;

        if (nextWrite == meterFifoReadIndex.load(std::memory_order_acquire))
            return;

        meterFifoData[static_cast<std::size_t>(write)] = { gainReductionDb, envelopeDb };
        meterFifoWriteIndex.store(nextWrite, std::memory_order_release);
    }

    void updateMeterCache() const noexcept
    {
        auto read = meterFifoReadIndex.load(std::memory_order_relaxed);
        const auto write = meterFifoWriteIndex.load(std::memory_order_acquire);
        auto hasReading = false;
        float gainReductionDb = 0.0f;
        float envelopeDb = -100.0f;

        while (read != write)
        {
            const auto reading = meterFifoData[static_cast<std::size_t>(read)];
            gainReductionDb = reading.gainReductionDb;
            envelopeDb = reading.envelopeDb;
            hasReading = true;
            read = (read + 1) % meterFifoCapacity;
        }

        if (! hasReading)
            return;

        meterFifoReadIndex.store(read, std::memory_order_release);
        currentGainReductionDb.store(gainReductionDb, std::memory_order_relaxed);
        currentEnvelopeDb.store(envelopeDb, std::memory_order_relaxed);
    }

    struct MeterReading
    {
        float gainReductionDb = 0.0f;
        float envelopeDb = -100.0f;
    };

    std::array<RegionExtractionFilter, maximumChannels> audioExtractors;
    std::array<RegionExtractionFilter, maximumChannels> detectorExtractors;
    LinearPhaseExtractionFilter linearPhaseExtractor;
    EnvelopeDetector detector;
    RegionDynamicsSettings currentSettings;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> staticGainSmoothed { 1.0f };
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> outputGainSmoothed { 1.0f };
    double meterAttackCoefficient = 0.0;
    double meterReleaseCoefficient = 0.0;
    float meteredGainReductionDb = 0.0f;
    mutable std::atomic<float> currentGainReductionDb { 0.0f };
    mutable std::atomic<float> currentEnvelopeDb { -100.0f };
    std::array<MeterReading, meterFifoCapacity> meterFifoData {};
    std::atomic<int> meterFifoWriteIndex { 0 };
    mutable std::atomic<int> meterFifoReadIndex { 0 };
};
}
