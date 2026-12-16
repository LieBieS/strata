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
        for (auto& extractor : audioExtractors)
            extractor.prepare(sampleRate);

        for (auto& extractor : detectorExtractors)
            extractor.prepare(sampleRate);

        detector.prepare(sampleRate);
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
        detector.setAutoRelease(settings.autoRelease);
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
                auto* samples = audioBuffer.getWritePointer(channel);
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
    std::array<RegionExtractionFilter, maximumChannels> audioExtractors;
    std::array<RegionExtractionFilter, maximumChannels> detectorExtractors;
    EnvelopeDetector detector;
    RegionDynamicsSettings currentSettings;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> staticGainSmoothed { 1.0f };
    float currentGainReductionDb = 0.0f;
    float currentEnvelopeDb = -100.0f;
};
}
