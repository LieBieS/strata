#include "SpectrumDisplayGeometry.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <algorithm>
#include <array>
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

double SpectrumDisplayGeometry::bellMagnitudeDb(double frequencyHz,
                                                double centreFrequencyHz,
                                                double q,
                                                double gainDb,
                                                double sampleRate) noexcept
{
    return juce::Decibels::gainToDecibels(
        analyticBellMagnitude(frequencyHz, centreFrequencyHz, q, gainDb, sampleRate), -100.0);
}

double SpectrumDisplayGeometry::shapeMagnitudeDb(TPTShape shape,
                                                 double frequencyHz,
                                                 double centreFrequencyHz,
                                                 double q,
                                                 double gainDb,
                                                 double slopeDbPerOctave,
                                                 double sampleRate) noexcept
{
    return juce::Decibels::gainToDecibels(
        analyticShapeMagnitude(shape, frequencyHz, centreFrequencyHz, q, gainDb,
                               slopeDbPerOctave, sampleRate), -100.0);
}

juce::Colour SpectrumDisplayGeometry::bandColour(int index) noexcept
{
    static constexpr std::array<juce::uint32, 12> palette {
        0xffff8067, 0xff35d6c1, 0xffe9b84d, 0xff61a9f2,
        0xffa88bea, 0xff65d98a, 0xffff6f9f, 0xff83d8ed,
        0xffc4dc64, 0xffd99a73, 0xff9fa8ff, 0xff62d0ae
    };

    return juce::Colour(palette[static_cast<std::size_t>(index) % palette.size()]);
}
}
