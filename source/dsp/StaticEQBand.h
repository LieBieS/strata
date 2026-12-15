#pragma once

#include "filters/TPTFilter.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <array>

namespace strata
{
class StaticEQBand
{
public:
    static constexpr int maximumChannels = 2;

    void prepare(double sampleRate, double smoothingSeconds) noexcept
    {
        coefficients.prepare(sampleRate);
        frequencySmoothed.reset(sampleRate, smoothingSeconds);
        qSmoothed.reset(sampleRate, smoothingSeconds);
        gainSmoothed.reset(sampleRate, smoothingSeconds);
        resetStates();
    }

    void setCurrentAndTargetValues(float frequencyHz, float q, float gainDb) noexcept
    {
        frequencySmoothed.setCurrentAndTargetValue(frequencyHz);
        qSmoothed.setCurrentAndTargetValue(q);
        gainSmoothed.setCurrentAndTargetValue(gainDb);
        coefficients.setParameters(frequencyHz, q, gainDb);
    }

    void setTargetValues(float frequencyHz, float q, float gainDb) noexcept
    {
        frequencySmoothed.setTargetValue(frequencyHz);
        qSmoothed.setTargetValue(q);
        gainSmoothed.setTargetValue(gainDb);
    }

    bool requiresProcessing() const noexcept
    {
        return gainSmoothed.isSmoothing()
               || ! juce::approximatelyEqual(gainSmoothed.getTargetValue(), 0.0f);
    }

    void processBlock(juce::AudioBuffer<float>& buffer) noexcept
    {
        const auto numSamples = buffer.getNumSamples();

        if (! requiresProcessing())
        {
            frequencySmoothed.skip(numSamples);
            qSmoothed.skip(numSamples);
            gainSmoothed.skip(numSamples);
            resetStates();
            return;
        }

        const auto numChannels = std::min(buffer.getNumChannels(), maximumChannels);

        if (frequencySmoothed.isSmoothing() || qSmoothed.isSmoothing() || gainSmoothed.isSmoothing())
        {
            for (int sample = 0; sample < numSamples; ++sample)
            {
                coefficients.setParameters(frequencySmoothed.getNextValue(),
                                           qSmoothed.getNextValue(),
                                           gainSmoothed.getNextValue());

                for (int channel = 0; channel < numChannels; ++channel)
                {
                    auto* samples = buffer.getWritePointer(channel);
                    samples[sample] = coefficients.processSample(samples[sample],
                                                                 states[static_cast<std::size_t>(channel)]);
                }
            }

            return;
        }

        coefficients.setParameters(frequencySmoothed.getTargetValue(),
                                   qSmoothed.getTargetValue(),
                                   gainSmoothed.getTargetValue());

        for (int channel = 0; channel < numChannels; ++channel)
        {
            auto* samples = buffer.getWritePointer(channel);
            auto& state = states[static_cast<std::size_t>(channel)];

            for (int sample = 0; sample < numSamples; ++sample)
                samples[sample] = coefficients.processSample(samples[sample], state);
        }
    }

    void resetStates() noexcept
    {
        for (auto& state : states)
            state.reset();
    }

private:
    TPTBellCoefficients coefficients;
    std::array<TPTBellState, maximumChannels> states;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> frequencySmoothed { 1000.0f };
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> qSmoothed { 1.0f };
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> gainSmoothed { 0.0f };
};
}
