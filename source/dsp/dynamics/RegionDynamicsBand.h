#pragma once

#include "../crossover/RegionExtractionFilter.h"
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
    bool autoRelease = false;
    DetectorMode detectorMode = DetectorMode::peak;
    int dynamicsMode = 0;
    bool dynamicsEnabled = false;
};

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

        detector.prepare(sampleRate);
        meterAttackCoefficient = std::exp(-1.0 / (sampleRate * 0.010));
        meterReleaseCoefficient = std::exp(-1.0 / (sampleRate * 0.150));
        staticGainSmoothed.reset(sampleRate, smoothingSeconds);
        staticGainSmoothed.setCurrentAndTargetValue(1.0f);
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

        detector.setParameters(settings.detectorMode, settings.attackMs, settings.releaseMs);
        detector.setAutoRelease(settings.autoRelease || settings.dynamicsMode == 1);
        staticGainSmoothed.setTargetValue(juce::Decibels::decibelsToGain(settings.staticGainDb));
    }

    void snapToTargets() noexcept
    {
        staticGainSmoothed.setCurrentAndTargetValue(staticGainSmoothed.getTargetValue());
    }

    void reset() noexcept
    {
        for (auto& extractor : audioExtractors)
            extractor.reset();

        for (auto& extractor : detectorExtractors)
            extractor.reset();

        detector.reset();
        meteredGainReductionDb = 0.0f;
        meterFifoWriteIndex.store(0, std::memory_order_relaxed);
        meterFifoReadIndex.store(0, std::memory_order_relaxed);
        currentGainReductionDb.store(0.0f, std::memory_order_relaxed);
        currentEnvelopeDb.store(-100.0f, std::memory_order_relaxed);
    }

    void extractBlock(const juce::AudioBuffer<float>& audioInput,
                      juce::AudioBuffer<float>& audioOutput,
                      const juce::AudioBuffer<float>& detectorInput,
                      juce::AudioBuffer<float>& detectorOutput,
                      int maximumNumSamples) noexcept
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

        for (int channel = 0; channel < numChannels; ++channel)
        {
            const auto* audioSource = audioInput.getReadPointer(channel);
            auto* audioDestination = audioOutput.getWritePointer(channel);
            const auto* detectorSource = detectorInput.getReadPointer(channel);
            auto* detectorDestination = detectorOutput.getWritePointer(channel);
            auto& audioExtractor = audioExtractors[static_cast<std::size_t>(channel)];
            auto& detectorExtractor = detectorExtractors[static_cast<std::size_t>(channel)];

            for (int sample = 0; sample < numSamples; ++sample)
            {
                audioDestination[sample] = audioExtractor.processSample(audioSource[sample]);
                detectorDestination[sample] = detectorExtractor.processSample(detectorSource[sample]);
            }
        }
    }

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

            if (currentSettings.dynamicsMode == 2)
            {
                dynamicGainDb = GainComputer::computeGainDb(envelopeDb,
                                                            currentSettings.thresholdDb,
                                                            currentSettings.ratio,
                                                            currentSettings.kneeDb,
                                                            currentSettings.rangeDb);
            }
            else if (currentSettings.dynamicsMode == 1)
            {
                const auto overThresholdDb = std::max(0.0f, envelopeDb - currentSettings.thresholdDb);
                const auto amount = std::clamp(overThresholdDb / 24.0f, 0.0f, 1.0f);
                dynamicGainDb = static_cast<double>(currentSettings.dynamicRangeDb) * amount;
            }
            const auto staticGain = staticGainSmoothed.getNextValue();
            const auto totalGain = staticGain * juce::Decibels::decibelsToGain(static_cast<float>(dynamicGainDb));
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
    EnvelopeDetector detector;
    RegionDynamicsSettings currentSettings;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> staticGainSmoothed { 1.0f };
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
