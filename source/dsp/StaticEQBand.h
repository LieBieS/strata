#pragma once

#include "filters/TPTShapeFilter.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <array>

namespace strata
{
// Lightweight stereo static EQ node retained for measurement and simple
// processing paths. Unlike PointDynamicsBand it has no detector machinery,
// which keeps its behaviour easier to validate against analytic filter
// responses.
class StaticEQBand
{
public:
    static constexpr int maximumChannels = 2;

    void prepare(double sampleRate, double smoothingSeconds) noexcept
    {
        frequencySmoothed.reset(sampleRate, smoothingSeconds);
        qSmoothed.reset(sampleRate, smoothingSeconds);
        gainSmoothed.reset(sampleRate, smoothingSeconds);

        for (auto& filter : filters)
            filter.prepare(sampleRate);

        resetStates();
    }

    void setCurrentAndTargetValues(TPTShape shape,
                                   float frequencyHz,
                                   float q,
                                   float gainDb,
                                   int slopeDbPerOctave) noexcept
    {
        currentShape = shape;
        currentSlopeDbPerOctave = slopeDbPerOctave;
        frequencySmoothed.setCurrentAndTargetValue(frequencyHz);
        qSmoothed.setCurrentAndTargetValue(q);
        gainSmoothed.setCurrentAndTargetValue(gainDb);
        updateFilters(frequencyHz, q, gainDb);
    }

    void setTargetValues(TPTShape shape,
                         float frequencyHz,
                         float q,
                         float gainDb,
                         int slopeDbPerOctave) noexcept
    {
        currentShape = shape;
        currentSlopeDbPerOctave = slopeDbPerOctave;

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
        return shapeIsNonUnity(currentShape)
               || gainSmoothed.isSmoothing()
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

        // Smoothing frequency or Q means coefficients genuinely change every
        // sample. The slow path accepts that cost only during transitions;
        // settled processing updates coefficients once per channel outside
        // the sample loop.
        if (frequencySmoothed.isSmoothing() || qSmoothed.isSmoothing() || gainSmoothed.isSmoothing())
        {
            for (int sample = 0; sample < numSamples; ++sample)
            {
                const auto frequencyHz = frequencySmoothed.getNextValue();
                const auto q = qSmoothed.getNextValue();
                const auto gainDb = gainSmoothed.getNextValue();

                for (int channel = 0; channel < numChannels; ++channel)
                {
                    auto& filter = filters[static_cast<std::size_t>(channel)];
                    filter.setParameters(currentShape, frequencyHz, q, gainDb, currentSlopeDbPerOctave);
                    auto* samples = buffer.getWritePointer(channel);
                    samples[sample] = filter.processSample(samples[sample]);
                }
            }

            return;
        }

        const auto frequencyHz = frequencySmoothed.getTargetValue();
        const auto q = qSmoothed.getTargetValue();
        const auto gainDb = gainSmoothed.getTargetValue();

        for (int channel = 0; channel < numChannels; ++channel)
        {
            auto& filter = filters[static_cast<std::size_t>(channel)];
            filter.setParameters(currentShape, frequencyHz, q, gainDb, currentSlopeDbPerOctave);
            auto* samples = buffer.getWritePointer(channel);

            for (int sample = 0; sample < numSamples; ++sample)
                samples[sample] = filter.processSample(samples[sample]);
        }
    }

    void resetStates() noexcept
    {
        for (auto& filter : filters)
            filter.reset();

        statesAreClean = true;
    }

private:
    static bool shapeIsNonUnity(TPTShape shape) noexcept
    {
        return shape == TPTShape::lowCut
               || shape == TPTShape::highCut
               || shape == TPTShape::notch
               || shape == TPTShape::bandPass;
    }

    void updateFilters(float frequencyHz, float q, float gainDb) noexcept
    {
        for (auto& filter : filters)
            filter.setParameters(currentShape, frequencyHz, q, gainDb, currentSlopeDbPerOctave);
    }

    void snapToTargets() noexcept
    {
        frequencySmoothed.setCurrentAndTargetValue(frequencySmoothed.getTargetValue());
        qSmoothed.setCurrentAndTargetValue(qSmoothed.getTargetValue());
        gainSmoothed.setCurrentAndTargetValue(gainSmoothed.getTargetValue());
        updateFilters(frequencySmoothed.getTargetValue(),
                      qSmoothed.getTargetValue(),
                      gainSmoothed.getTargetValue());
    }

    bool wasInactive = false;
    bool statesAreClean = true;
    TPTShape currentShape = TPTShape::bell;
    int currentSlopeDbPerOctave = 12;
    std::array<TPTShapeFilter, maximumChannels> filters;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> frequencySmoothed { 1000.0f };
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> qSmoothed { 1.0f };
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> gainSmoothed { 0.0f };
};
}
