#include "SpectrumDisplayRenderer.h"

#include "SpectrumDisplayGeometry.h"

#include <algorithm>
#include <array>
#include <cmath>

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

void SpectrumDisplayRenderer::drawGrid(juce::Graphics& graphics,
                                       juce::Rectangle<float> bounds,
                                       float minimumFrequencyHz,
                                       float maximumFrequencyHz,
                                       float displayRangeDb)
{
    const auto gridColour = juce::Colours::white.withAlpha(0.045f);
    const auto zeroColour = juce::Colours::white.withAlpha(0.10f);
    const auto labelColour = juce::Colours::white.withAlpha(0.30f);

    graphics.setFont(juce::Font { juce::FontOptions(8.5f) });

    for (const auto frequencyHz : gridFrequencies)
    {
        const auto x = SpectrumDisplayGeometry::frequencyToX(
            frequencyHz, bounds, minimumFrequencyHz, maximumFrequencyHz);
        graphics.setColour(gridColour);
        graphics.drawVerticalLine(juce::roundToInt(x), bounds.getY(), bounds.getBottom());

        if (frequencyHz == 100.0f || frequencyHz == 1000.0f || frequencyHz == 10000.0f)
        {
            graphics.setColour(labelColour);
            graphics.drawText(frequencyLabel(frequencyHz),
                              juce::Rectangle<float>(x - 18.0f, bounds.getBottom() + 5.0f, 36.0f, 11.0f),
                              juce::Justification::centred, false);
        }
    }

    for (const auto decibels : gridDecibels)
    {
        const auto y = SpectrumDisplayGeometry::decibelsToY(decibels, bounds, displayRangeDb);
        graphics.setColour(std::abs(decibels) < 0.01f ? zeroColour : gridColour);
        graphics.drawHorizontalLine(juce::roundToInt(y), bounds.getX(), bounds.getRight());

        graphics.setColour(labelColour);
        graphics.drawText((decibels > 0.0f ? "+" : "") + juce::String(static_cast<int>(decibels)),
                          juce::Rectangle<float>(bounds.getX() + 5.0f, y - 5.0f, 24.0f, 10.0f),
                          juce::Justification::left, false);
    }
}

void SpectrumDisplayRenderer::drawSpectrum(juce::Graphics& graphics,
                                           juce::Rectangle<float> bounds,
                                           const SpectrumAnalyser& analyser,
                                           float minimumFrequencyHz,
                                           float maximumFrequencyHz)
{
    if (analyser.getFrameCount() == 0)
        return;

    constexpr int columns = 240;
    std::array<float, columns> levels {};
    const auto numBins = analyser.getNumBins();

    if (numBins <= 0)
        return;

    const auto binSpacing = std::max(1.0, analyser.getBinFrequency(1) - analyser.getBinFrequency(0));

    for (int column = 0; column < columns; ++column)
    {
        const auto proportion = static_cast<float>(column) / static_cast<float>(columns - 1);
        const auto x = bounds.getX() + proportion * bounds.getWidth();
        const auto frequencyHz = SpectrumDisplayGeometry::xToFrequency(
            x, bounds, minimumFrequencyHz, maximumFrequencyHz);
        const auto bin = juce::jlimit(0, numBins - 1,
                                      static_cast<int>(std::lround(frequencyHz / binSpacing)));
        const auto magnitude = analyser.getMagnitude(bin);
        const auto decibels = juce::Decibels::gainToDecibels(magnitude, -100.0f);
        levels[static_cast<std::size_t>(column)] = std::clamp((decibels + 90.0f) / 90.0f, 0.0f, 1.0f);
    }

    for (int pass = 0; pass < 2; ++pass)
    {
        std::array<float, columns> smoothed {};

        for (int column = 0; column < columns; ++column)
        {
            auto sum = 0.0f;
            auto count = 0.0f;

            for (int offset = -2; offset <= 2; ++offset)
            {
                const auto neighbour = column + offset;

                if (neighbour < 0 || neighbour >= columns)
                    continue;

                sum += levels[static_cast<std::size_t>(neighbour)];
                count += 1.0f;
            }

            smoothed[static_cast<std::size_t>(column)] = sum / count;
        }

        levels = smoothed;
    }

    juce::Path spectrumLine;

    for (int column = 0; column < columns; ++column)
    {
        const auto proportion = static_cast<float>(column) / static_cast<float>(columns - 1);
        const auto x = bounds.getX() + proportion * bounds.getWidth();
        const auto y = bounds.getBottom() - levels[static_cast<std::size_t>(column)] * bounds.getHeight();

        if (column == 0)
            spectrumLine.startNewSubPath(x, y);
        else
            spectrumLine.lineTo(x, y);
    }

    auto spectrumFill = spectrumLine;
    spectrumFill.lineTo(bounds.getRight(), bounds.getBottom());
    spectrumFill.lineTo(bounds.getX(), bounds.getBottom());
    spectrumFill.closeSubPath();

    juce::ColourGradient spectrumGradient(juce::Colour(0x4a4fc9e8),
                                          bounds.getX(), bounds.getY(),
                                          juce::Colour(0x064fc9e8),
                                          bounds.getX(), bounds.getBottom(),
                                          false);
    graphics.setGradientFill(spectrumGradient);
    graphics.fillPath(spectrumFill);
    graphics.setColour(juce::Colour(0xff4fc9e8).withAlpha(0.85f));
    graphics.strokePath(spectrumLine, juce::PathStrokeType(1.4f));
}
}
