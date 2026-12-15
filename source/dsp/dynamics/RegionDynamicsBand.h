#pragma once

#include "../crossover/RegionExtractionFilter.h"
#include "EnvelopeDetector.h"
#include "GainComputer.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <array>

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
    bool autoRelease = false;
    DetectorMode detectorMode = DetectorMode::peak;
    bool dynamicsEnabled = false;
};

class RegionDynamicsBand
{
public:
    static constexpr int maximumChannels = 2;

    void prepare(double sampleRate, double smoothingSeconds) noexcept
    {
        for (auto& extractor : extractors)
            extractor.prepare(sampleRate);

        detector.prepare(sampleRate);
        staticGainSmoothed.reset(sampleRate, smoothingSeconds);
        staticGainSmoothed.setCurrentAndTargetValue(1.0f);
    }

    void setSettings(const RegionDynamicsSettings& settings) noexcept
    {
        currentSettings = settings;

        for (auto& extractor : extractors)
            extractor.setRange(settings.lowFrequencyHz,
                               settings.highFrequencyHz,
                               settings.lowSlopeDbPerOctave,
                               settings.highSlopeDbPerOctave);

        detector.setParameters(settings.detectorMode, settings.attackMs, settings.releaseMs);
        detector.setAutoRelease(settings.autoRelease);
        staticGainSmoothed.setTargetValue(juce::Decibels::decibelsToGain(settings.staticGainDb));
    }

    void snapToTargets() noexcept
    {
        staticGainSmoothed.setCurrentAndTargetValue(staticGainSmoothed.getTargetValue());
    }

    void reset() noexcept
    {
        for (auto& extractor : extractors)
            extractor.reset();

        detector.reset();
    }

    void extractBlock(const juce::AudioBuffer<float>& input, juce::AudioBuffer<float>& output, int maximumNumSamples) noexcept
    {
        const auto numChannels = std::min({ input.getNumChannels(), output.getNumChannels(), maximumChannels });
        const auto numSamples = std::min({ input.getNumSamples(), output.getNumSamples(), maximumNumSamples });

        for (int channel = 0; channel < numChannels; ++channel)
        {
            const auto* source = input.getReadPointer(channel);
            auto* destination = output.getWritePointer(channel);
            auto& extractor = extractors[static_cast<std::size_t>(channel)];

            for (int sample = 0; sample < numSamples; ++sample)
                destination[sample] = extractor.processSample(source[sample]);
        }
    }

    void processBlock(juce::AudioBuffer<float>& buffer, int maximumNumSamples) noexcept
    {
        const auto numChannels = std::min(buffer.getNumChannels(), maximumChannels);
        const auto numSamples = std::min(buffer.getNumSamples(), maximumNumSamples);

        for (int sample = 0; sample < numSamples; ++sample)
        {
            auto detectorInput = 0.0f;

            if (currentSettings.detectorMode == DetectorMode::rms)
            {
                for (int channel = 0; channel < numChannels; ++channel)
                {
                    const auto value = buffer.getSample(channel, sample);
                    detectorInput += value * value;
                }

                detectorInput = std::sqrt(detectorInput / static_cast<float>(std::max(1, numChannels)));
            }
            else
            {
                for (int channel = 0; channel < numChannels; ++channel)
                    detectorInput = std::max(detectorInput, std::abs(buffer.getSample(channel, sample)));
            }

            const auto envelope = detector.processSample(detectorInput);
            const auto envelopeDb = juce::Decibels::gainToDecibels(envelope, -100.0f);
            const auto dynamicGainDb = currentSettings.dynamicsEnabled
                                       ? GainComputer::computeGainDb(envelopeDb,
                                                                     currentSettings.thresholdDb,
                                                                     currentSettings.ratio,
                                                                     currentSettings.kneeDb,
                                                                     currentSettings.rangeDb)
                                       : 0.0;
            const auto staticGain = staticGainSmoothed.getNextValue();
            const auto totalGain = staticGain * juce::Decibels::decibelsToGain(static_cast<float>(dynamicGainDb));
            currentGainReductionDb = static_cast<float>(dynamicGainDb);
            currentEnvelopeDb = envelopeDb;

            for (int channel = 0; channel < numChannels; ++channel)
            {
                auto* samples = buffer.getWritePointer(channel);
                samples[sample] *= totalGain;
            }
        }
    }

    float getCurrentGainReductionDb() const noexcept
    {
        return currentGainReductionDb;
    }

    float getCurrentEnvelopeDb() const noexcept
    {
        return currentEnvelopeDb;
    }

private:
    std::array<RegionExtractionFilter, maximumChannels> extractors;
    EnvelopeDetector detector;
    RegionDynamicsSettings currentSettings;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> staticGainSmoothed { 1.0f };
    float currentGainReductionDb = 0.0f;
    float currentEnvelopeDb = -100.0f;
};
}
