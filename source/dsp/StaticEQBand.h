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
        if (! requiresProcessing())
        {
            frequencySmoothed.setCurrentAndTargetValue(frequencyHz);
            qSmoothed.setCurrentAndTargetValue(q);
        }
        else
        {
            frequencySmoothed.setTargetValue(frequencyHz);
            qSmoothed.setTargetValue(q);
        }

        gainSmoothed.setTargetValue(gainDb);
    }

    bool requiresProcessing() const noexcept
    {
        return gainSmoothed.isSmoothing()
               || ! juce::approximatelyEqual(gainSmoothed.getTargetValue(), 0.0f);
    }

    void processUnityBypass() noexcept
    {
        if (! statesAreClean)
            resetStates();
    }

    void processBlock(juce::AudioBuffer<float>& buffer, bool active) noexcept
    {
        if (! active)
        {
            if (! wasInactive)
            {
                wasInactive = true;
                resetStates();
            }

            return;
        }

        if (wasInactive)
        {
            wasInactive = false;
            snapToTargets();
            resetStates();
        }

        const auto numSamples = buffer.getNumSamples();

        if (! requiresProcessing())
        {
            if (frequencySmoothed.isSmoothing())
                frequencySmoothed.skip(numSamples);

            if (qSmoothed.isSmoothing())
                qSmoothed.skip(numSamples);

            if (gainSmoothed.isSmoothing())
                gainSmoothed.skip(numSamples);

            if (! statesAreClean)
                resetStates();

            return;
        }

        statesAreClean = false;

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

        statesAreClean = true;
    }

private:
    void snapToTargets() noexcept
    {
        frequencySmoothed.setCurrentAndTargetValue(frequencySmoothed.getTargetValue());
        qSmoothed.setCurrentAndTargetValue(qSmoothed.getTargetValue());
        gainSmoothed.setCurrentAndTargetValue(gainSmoothed.getTargetValue());
        coefficients.setParameters(frequencySmoothed.getTargetValue(),
                                   qSmoothed.getTargetValue(),
                                   gainSmoothed.getTargetValue());
    }

    bool wasInactive = false;
    bool statesAreClean = true;
    TPTBellCoefficients coefficients;
    std::array<TPTBellState, maximumChannels> states;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> frequencySmoothed { 1000.0f };
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> qSmoothed { 1.0f };
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> gainSmoothed { 0.0f };
};
}
