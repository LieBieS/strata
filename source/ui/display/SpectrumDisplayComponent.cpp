#include "SpectrumDisplayComponent.h"

#include <array>
#include <complex>

namespace strata
{
namespace
{
constexpr std::array<float, 10> gridFrequencies {
    20.0f, 50.0f, 100.0f, 200.0f, 500.0f,
    1000.0f, 2000.0f, 5000.0f, 10000.0f, 20000.0f
};

constexpr std::array<float, 5> gridDecibels { 12.0f, 6.0f, 0.0f, -6.0f, -12.0f };
constexpr int curvePointCount = 360;

juce::String frequencyLabel(float frequencyHz)
{
    if (frequencyHz >= 1000.0f)
        return juce::String(static_cast<int>(frequencyHz / 1000.0f)) + "k";

    return juce::String(static_cast<int>(frequencyHz));
}

float curveY(juce::Rectangle<float> bounds, double magnitudeDb)
{
    return SpectrumDisplayComponent::decibelsToY(static_cast<float>(magnitudeDb), bounds);
}

std::complex<double> bellResponse(double frequencyHz,
                                  double centreFrequencyHz,
                                  double q,
                                  double gainDb,
                                  double sampleRate) noexcept
{
    constexpr double pi = 3.14159265358979323846264338327950288;
    const auto frequencyRatio = std::tan(pi * frequencyHz / sampleRate)
                                / std::tan(pi * centreFrequencyHz / sampleRate);
    const auto centreGain = std::pow(10.0, gainDb / 20.0);
    const auto realDenominator = 1.0 - frequencyRatio * frequencyRatio;
    const auto imaginaryDenominator = frequencyRatio / q;
    const auto denominatorMagnitudeSquared = realDenominator * realDenominator
                                             + imaginaryDenominator * imaginaryDenominator;
    const auto bandReal = imaginaryDenominator * imaginaryDenominator
                          / denominatorMagnitudeSquared;
    const auto bandImaginary = imaginaryDenominator * realDenominator
                               / denominatorMagnitudeSquared;

    return { 1.0 + (centreGain - 1.0) * bandReal,
             -(centreGain - 1.0) * bandImaginary };
}
}

SpectrumDisplayComponent::SpectrumDisplayComponent(SpectrumAnalyser& analyserToUse,
                                                   const BandVisualStateProvider& bandProviderToUse)
    : analyser(analyserToUse),
      bandProvider(bandProviderToUse)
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

float SpectrumDisplayComponent::xToFrequency(float x, juce::Rectangle<float> bounds) noexcept
{
    const auto position = std::clamp((x - bounds.getX()) / bounds.getWidth(), 0.0f, 1.0f);
    return minimumFrequencyHz * std::pow(maximumFrequencyHz / minimumFrequencyHz, position);
}

float SpectrumDisplayComponent::decibelsToY(float decibels, juce::Rectangle<float> bounds) noexcept
{
    const auto clamped = std::clamp(decibels, -displayRangeDb, displayRangeDb);
    const auto position = (displayRangeDb - clamped) / (displayRangeDb * 2.0f);
    return bounds.getY() + position * bounds.getHeight();
}

double SpectrumDisplayComponent::bellMagnitudeDb(double frequencyHz,
                                                  double centreFrequencyHz,
                                                  double q,
                                                  double gainDb,
                                                  double sampleRate) noexcept
{
    const auto magnitude = std::abs(bellResponse(frequencyHz, centreFrequencyHz, q, gainDb, sampleRate));
    return juce::Decibels::gainToDecibels(magnitude, -100.0);
}

juce::Colour SpectrumDisplayComponent::bandColour(int index) noexcept
{
    static constexpr std::array<juce::uint32, 12> palette {
        0xffff8067, 0xff35d6c1, 0xffe9b84d, 0xff61a9f2,
        0xffa88bea, 0xff65d98a, 0xffff6f9f, 0xff83d8ed,
        0xffc4dc64, 0xffd99a73, 0xff9fa8ff, 0xff62d0ae
    };

    return juce::Colour(palette[static_cast<std::size_t>(index) % palette.size()]);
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
    drawBands(graphics, bounds);

    graphics.setColour(juce::Colour(0x33000000));
    graphics.drawRoundedRectangle(getLocalBounds().toFloat().reduced(0.5f), 7.0f, 1.0f);
}

void SpectrumDisplayComponent::drawGrid(juce::Graphics& graphics, juce::Rectangle<float> bounds) const
{
    const auto gridColour = juce::Colour(0xff243541).withAlpha(0.36f);
    const auto zeroColour = juce::Colour(0xff4a626f).withAlpha(0.48f);
    const auto labelColour = juce::Colour(0xff627987).withAlpha(0.72f);

    graphics.setFont(juce::Font { juce::FontOptions(10.0f) });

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

std::span<const BandVisualState> SpectrumDisplayComponent::collectBandStates(BandStates& states) const
{
    const auto count = std::min(bandProvider.getNumVisualBands(), static_cast<int>(states.size()));

    for (int index = 0; index < count; ++index)
        states[static_cast<std::size_t>(index)] = bandProvider.getVisualBandState(index);

    return { states.data(), static_cast<std::size_t>(std::max(0, count)) };
}

void SpectrumDisplayComponent::drawBands(juce::Graphics& graphics, juce::Rectangle<float> bounds) const
{
    BandStates stateStorage {};
    const auto states = collectBandStates(stateStorage);
    const auto sampleRate = bandProvider.getVisualSampleRate();

    for (std::size_t index = 0; index < states.size(); ++index)
    {
        const auto& band = states[index];

        if (band.active)
            drawBandCurve(graphics, bounds, band, static_cast<int>(index), sampleRate);
    }

    drawCompositeCurve(graphics, bounds, states, sampleRate);

    for (std::size_t index = 0; index < states.size(); ++index)
    {
        const auto& band = states[index];

        if (band.active)
            drawBandBlob(graphics, bounds, band, static_cast<int>(index));
    }
}

void SpectrumDisplayComponent::drawBandCurve(juce::Graphics& graphics,
                                             juce::Rectangle<float> bounds,
                                             const BandVisualState& band,
                                             int index,
                                             double sampleRate) const
{
    juce::Path curve;

    for (int point = 0; point < curvePointCount; ++point)
    {
        const auto proportion = static_cast<float>(point) / static_cast<float>(curvePointCount - 1);
        const auto x = bounds.getX() + proportion * bounds.getWidth();
        const auto frequencyHz = xToFrequency(x, bounds);
        const auto magnitudeDb = bellMagnitudeDb(frequencyHz, band.frequencyHz, band.q, band.gainDb, sampleRate);
        const auto y = curveY(bounds, magnitudeDb);

        if (point == 0)
            curve.startNewSubPath(x, y);
        else
            curve.lineTo(x, y);
    }

    const auto colour = bandColour(index);
    auto fill = curve;
    fill.lineTo(bounds.getRight(), decibelsToY(0.0f, bounds));
    fill.lineTo(bounds.getX(), decibelsToY(0.0f, bounds));
    fill.closeSubPath();

    graphics.setColour(colour.withAlpha(0.075f));
    graphics.fillPath(fill);
    graphics.setColour(colour.withAlpha(0.84f));
    graphics.strokePath(curve, juce::PathStrokeType(1.45f));
}

void SpectrumDisplayComponent::drawCompositeCurve(juce::Graphics& graphics,
                                                  juce::Rectangle<float> bounds,
                                                  std::span<const BandVisualState> bands,
                                                  double sampleRate) const
{
    auto hasActiveBand = false;

    for (const auto& band : bands)
        hasActiveBand = hasActiveBand || band.active;

    if (! hasActiveBand)
        return;

    juce::Path curve;

    for (int point = 0; point < curvePointCount; ++point)
    {
        const auto proportion = static_cast<float>(point) / static_cast<float>(curvePointCount - 1);
        const auto x = bounds.getX() + proportion * bounds.getWidth();
        const auto frequencyHz = xToFrequency(x, bounds);
        auto totalDb = 0.0;

        for (const auto& band : bands)
            if (band.active)
                totalDb += bellMagnitudeDb(frequencyHz, band.frequencyHz, band.q, band.gainDb, sampleRate);

        const auto y = curveY(bounds, totalDb);

        if (point == 0)
            curve.startNewSubPath(x, y);
        else
            curve.lineTo(x, y);
    }

    graphics.setColour(juce::Colour(0xffe7eef1).withAlpha(0.78f));
    graphics.strokePath(curve, juce::PathStrokeType(1.15f));
}

void SpectrumDisplayComponent::drawBandBlob(juce::Graphics& graphics,
                                            juce::Rectangle<float> bounds,
                                            const BandVisualState& band,
                                            int index) const
{
    const auto x = frequencyToX(band.frequencyHz, bounds);
    const auto y = decibelsToY(band.gainDb, bounds);
    const auto colour = bandColour(index);
    constexpr float radius = 9.0f;
    const auto outer = juce::Rectangle<float>(radius * 2.0f, radius * 2.0f).withCentre({ x, y });

    graphics.setColour(juce::Colour(0xff0d151b).withAlpha(0.92f));
    graphics.fillEllipse(outer);
    graphics.setColour(colour.withAlpha(0.95f));
    graphics.drawEllipse(outer.reduced(0.7f), 2.0f);

    graphics.setColour(juce::Colour(0xffeef6f6));
    graphics.setFont(juce::Font { juce::FontOptions(9.5f, juce::Font::bold) });
    graphics.drawText(juce::String(index + 1), outer, juce::Justification::centred, false);
}
}
