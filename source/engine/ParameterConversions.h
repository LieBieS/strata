#pragma once

#include <JuceHeader.h>

#include "../dsp/filters/TPTShapeFilter.h"
#include "../dsp/saturation/BandSaturationProcessor.h"

namespace strata
{
inline TPTShape shapeFromParameter(float value) noexcept
{
    const auto index = juce::jlimit(0, 7, juce::roundToInt(value));
    return static_cast<TPTShape>(index);
}

inline int slopeFromParameter(float value) noexcept
{
    return (juce::jlimit(0, 7, juce::roundToInt(value)) + 1) * 6;
}

inline float lookaheadMsFromParameter(float value) noexcept
{
    constexpr float lookaheadMs[] = { 0.0f, 1.0f, 5.0f, 10.0f, 20.0f };
    return lookaheadMs[static_cast<std::size_t>(juce::jlimit(0, 4, juce::roundToInt(value)))];
}

inline SaturationModel saturationModelFromParameter(float value) noexcept
{
    return static_cast<SaturationModel>(juce::jlimit(0, 2, juce::roundToInt(value)));
}

inline int saturationFactorFromParameter(float value) noexcept
{
    constexpr int factors[] = { 2, 4, 8 };
    return factors[static_cast<std::size_t>(juce::jlimit(0, 2, juce::roundToInt(value)))];
}
}
