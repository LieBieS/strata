#include "SpectrumDisplayComponent.h"

#include <array>

namespace strata
{
namespace
{
constexpr std::array<float, 10> gridFrequencies {
    20.0f, 50.0f, 100.0f, 200.0f, 500.0f,
    1000.0f, 2000.0f, 5000.0f, 10000.0f, 20000.0f
};

constexpr std::array<float, 5> gridDecibels { 12.0f, 6.0f, 0.0f, -6.0f, -12.0f };

juce::String frequencyLabel(float frequencyHz)
{
    if (frequencyHz >= 1000.0f)
        return juce::String(static_cast<int>(frequencyHz / 1000.0f)) + "k";

    return juce::String(static_cast<int>(frequencyHz));
}
}

SpectrumDisplayComponent::SpectrumDisplayComponent(SpectrumAnalyser& analyserToUse)
    : analyser(analyserToUse)
{
    setOpaque(true);
}

float SpectrumDisplayComponent::frequencyToX(float frequencyHz, juce::Rectangle<float> bounds) noexcept
{
    const auto frequency = std::clamp(frequencyHz, minimumFrequencyHz, maximumFrequencyHz);
    const auto position = std::log(frequency / minimumFrequencyHz)
                          / std::log(maximumFrequencyHz / minimumFrequencyHz);
    return bounds.getX() + position * bounds.getWidth();
}

float SpectrumDisplayComponent::decibelsToY(float decibels, juce::Rectangle<float> bounds) noexcept
{
    const auto clamped = std::clamp(decibels, -displayRangeDb, displayRangeDb);
    const auto position = (displayRangeDb - clamped) / (displayRangeDb * 2.0f);
    return bounds.getY() + position * bounds.getHeight();
}

void SpectrumDisplayComponent::paint(juce::Graphics& graphics)
{
    auto bounds = getLocalBounds().toFloat();
    graphics.fillAll(juce::Colour(0xff0d151b));

    graphics.setColour(juce::Colour(0xff101b23));
    graphics.fillRoundedRectangle(bounds, 7.0f);

    bounds = bounds.reduced(8.0f, 8.0f);
    drawSpectrum(graphics, bounds);
    drawGrid(graphics, bounds);

    graphics.setColour(juce::Colour(0x33000000));
    graphics.drawRoundedRectangle(getLocalBounds().toFloat().reduced(0.5f), 7.0f, 1.0f);
}

void SpectrumDisplayComponent::drawGrid(juce::Graphics& graphics, juce::Rectangle<float> bounds) const
{
    const auto gridColour = juce::Colour(0xff243541).withAlpha(0.36f);
    const auto zeroColour = juce::Colour(0xff4a626f).withAlpha(0.48f);
    const auto labelColour = juce::Colour(0xff627987).withAlpha(0.72f);

    graphics.setFont(10.0f);

    for (const auto frequencyHz : gridFrequencies)
    {
        const auto x = frequencyToX(frequencyHz, bounds);
        graphics.setColour(gridColour);
        graphics.drawVerticalLine(juce::roundToInt(x), bounds.getY(), bounds.getBottom());
        graphics.setColour(labelColour);
        graphics.drawText(frequencyLabel(frequencyHz),
                          juce::Rectangle<float>(x - 18.0f, bounds.getBottom() - 14.0f, 36.0f, 12.0f),
                          juce::Justification::centred, false);
    }

    for (const auto decibels : gridDecibels)
    {
        const auto y = decibelsToY(decibels, bounds);
        graphics.setColour(std::abs(decibels) < 0.01f ? zeroColour : gridColour);
        graphics.drawHorizontalLine(juce::roundToInt(y), bounds.getX(), bounds.getRight());

        graphics.setColour(labelColour);
        graphics.drawText((decibels > 0.0f ? "+" : "") + juce::String(static_cast<int>(decibels)),
                          juce::Rectangle<float>(bounds.getX() + 2.0f, y - 11.0f, 24.0f, 10.0f),
                          juce::Justification::left, false);
    }
}

void SpectrumDisplayComponent::drawSpectrum(juce::Graphics& graphics, juce::Rectangle<float> bounds) const
{
    if (analyser.getFrameCount() == 0)
        return;

    juce::Path spectrumLine;
    auto started = false;

    for (int bin = 0; bin < analyser.getNumBins(); ++bin)
    {
        const auto frequencyHz = static_cast<float>(analyser.getBinFrequency(bin));

        if (frequencyHz < minimumFrequencyHz || frequencyHz > maximumFrequencyHz)
            continue;

        const auto magnitude = analyser.getMagnitude(bin);
        const auto decibels = juce::Decibels::gainToDecibels(magnitude, -100.0f);
        const auto normalised = std::clamp((decibels + 90.0f) / 90.0f, 0.0f, 1.0f);
        const auto x = frequencyToX(frequencyHz, bounds);
        const auto y = bounds.getBottom() - normalised * bounds.getHeight();

        if (! started)
        {
            spectrumLine.startNewSubPath(x, y);
            started = true;
        }
        else
        {
            spectrumLine.lineTo(x, y);
        }
    }

    if (! started)
        return;

    auto spectrumFill = spectrumLine;
    spectrumFill.lineTo(bounds.getRight(), bounds.getBottom());
    spectrumFill.lineTo(bounds.getX(), bounds.getBottom());
    spectrumFill.closeSubPath();

    graphics.setColour(juce::Colour(0xff204f5c).withAlpha(0.24f));
    graphics.fillPath(spectrumFill);
    graphics.setColour(juce::Colour(0xff4e93a2).withAlpha(0.22f));
    graphics.strokePath(spectrumLine, juce::PathStrokeType(1.1f));
}
}
