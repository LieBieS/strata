#include "SpectrumDisplayGeometry.h"

#include <algorithm>
#include <cmath>

namespace strata
{
juce::Rectangle<float> SpectrumDisplayGeometry::plotBounds(juce::Rectangle<float> componentBounds) noexcept
{
    return { componentBounds.getX() + 40.0f, componentBounds.getY() + 24.0f,
             componentBounds.getRight() - 20.0f, componentBounds.getBottom() - 40.0f };
}

juce::Rectangle<float> SpectrumDisplayGeometry::bandBlobBounds(const BandVisualState& band,
                                                               juce::Rectangle<float> plot,
                                                               float minimumFrequencyHz,
                                                               float maximumFrequencyHz,
                                                               float displayRangeDb) noexcept
{
    const auto usesGainHandle = band.shape != TPTShape::lowCut
                                && band.shape != TPTShape::highCut
                                && band.shape != TPTShape::notch
                                && band.shape != TPTShape::bandPass;
    const auto centreHz = band.isRegion
                              ? std::sqrt(band.lowFrequencyHz * band.highFrequencyHz)
                              : band.frequencyHz;
    const auto x = frequencyToX(centreHz, plot, minimumFrequencyHz, maximumFrequencyHz);
    const auto y = decibelsToY(usesGainHandle ? band.gainDb : 0.0f, plot, displayRangeDb);
    return juce::Rectangle<float>(30.0f, 30.0f).withCentre({ x, y });
}

float SpectrumDisplayGeometry::frequencyToX(float frequencyHz,
                                            juce::Rectangle<float> bounds,
                                            float minimumFrequencyHz,
                                            float maximumFrequencyHz) noexcept
{
    const auto frequency = std::clamp(frequencyHz, minimumFrequencyHz, maximumFrequencyHz);
    const auto position = std::log(frequency / minimumFrequencyHz)
                          / std::log(maximumFrequencyHz / minimumFrequencyHz);
    return bounds.getX() + position * bounds.getWidth();
}

float SpectrumDisplayGeometry::xToFrequency(float x,
                                            juce::Rectangle<float> bounds,
                                            float minimumFrequencyHz,
                                            float maximumFrequencyHz) noexcept
{
    const auto position = std::clamp((x - bounds.getX()) / bounds.getWidth(), 0.0f, 1.0f);
    return minimumFrequencyHz * std::pow(maximumFrequencyHz / minimumFrequencyHz, position);
}

float SpectrumDisplayGeometry::decibelsToY(float decibels,
                                           juce::Rectangle<float> bounds,
                                           float displayRangeDb) noexcept
{
    const auto clamped = std::clamp(decibels, -displayRangeDb, displayRangeDb);
    const auto position = (displayRangeDb - clamped) / (displayRangeDb * 2.0f);
    return bounds.getY() + position * bounds.getHeight();
}

float SpectrumDisplayGeometry::yToDecibels(float y,
                                           juce::Rectangle<float> bounds,
                                           float displayRangeDb) noexcept
{
    const auto position = std::clamp((y - bounds.getY()) / bounds.getHeight(), 0.0f, 1.0f);
    return displayRangeDb - position * displayRangeDb * 2.0f;
}
}
