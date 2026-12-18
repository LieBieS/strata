#include "SpectrumDisplayRenderer.h"

#include "SpectrumDisplayGeometry.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <span>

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
constexpr int spectrumColumnCount = 560;
constexpr int spectrumSmoothingPasses = 1;
constexpr int spectrumSmoothingRadius = 1;

using SpectrumLevels = std::array<float, spectrumColumnCount>;

SpectrumLevels spectrumLevels(const SpectrumAnalyser& analyser,
                              juce::Rectangle<float> bounds,
                              float minimumFrequencyHz,
                              float maximumFrequencyHz)
{
    SpectrumLevels levels {};
    const auto numBins = analyser.getNumBins();

    if (numBins <= 0)
        return levels;

    const auto binSpacing = std::max(1.0, analyser.getBinFrequency(1) - analyser.getBinFrequency(0));

    for (int column = 0; column < spectrumColumnCount; ++column)
    {
        const auto proportion = static_cast<float>(column) / static_cast<float>(spectrumColumnCount - 1);
        const auto x = bounds.getX() + proportion * bounds.getWidth();
        const auto frequencyHz = SpectrumDisplayGeometry::xToFrequency(
            x, bounds, minimumFrequencyHz, maximumFrequencyHz);
        const auto bin = juce::jlimit(0, numBins - 1,
                                      static_cast<int>(std::lround(frequencyHz / binSpacing)));
        const auto magnitude = analyser.getMagnitude(bin);
        const auto decibels = juce::Decibels::gainToDecibels(magnitude, -100.0f);
        levels[static_cast<std::size_t>(column)] = std::clamp((decibels + 90.0f) / 90.0f, 0.0f, 1.0f);
    }

    for (int pass = 0; pass < spectrumSmoothingPasses; ++pass)
    {
        SpectrumLevels smoothed {};

        for (int column = 0; column < spectrumColumnCount; ++column)
        {
            auto sum = 0.0f;
            auto count = 0.0f;

            for (int offset = -spectrumSmoothingRadius; offset <= spectrumSmoothingRadius; ++offset)
            {
                const auto neighbour = column + offset;

                if (neighbour < 0 || neighbour >= spectrumColumnCount)
                    continue;

                sum += levels[static_cast<std::size_t>(neighbour)];
                count += 1.0f;
            }

            smoothed[static_cast<std::size_t>(column)] = sum / count;
        }

        levels = smoothed;
    }

    return levels;
}

juce::Path spectrumLinePath(const SpectrumLevels& levels, juce::Rectangle<float> bounds)
{
    juce::Path line;

    for (int column = 0; column < spectrumColumnCount; ++column)
    {
        const auto proportion = static_cast<float>(column) / static_cast<float>(spectrumColumnCount - 1);
        const auto x = bounds.getX() + proportion * bounds.getWidth();
        const auto y = bounds.getBottom() - levels[static_cast<std::size_t>(column)] * bounds.getHeight();

        if (column == 0)
            line.startNewSubPath(x, y);
        else
            line.lineTo(x, y);
    }

    return line;
}

juce::Path closeSpectrumToBottom(juce::Path path, juce::Rectangle<float> bounds)
{
    path.lineTo(bounds.getRight(), bounds.getBottom());
    path.lineTo(bounds.getX(), bounds.getBottom());
    path.closeSubPath();
    return path;
}

void drawInputSpectrum(juce::Graphics& graphics,
                       juce::Rectangle<float> bounds,
                       const SpectrumAnalyser& analyser,
                       float minimumFrequencyHz,
                       float maximumFrequencyHz)
{
    if (analyser.getFrameCount() == 0)
        return;

    const auto levels = spectrumLevels(analyser, bounds, minimumFrequencyHz, maximumFrequencyHz);
    const auto spectrumLine = spectrumLinePath(levels, bounds);
    const auto spectrumFill = closeSpectrumToBottom(spectrumLine, bounds);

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

void drawOutputSpectrum(juce::Graphics& graphics,
                        juce::Rectangle<float> bounds,
                        const SpectrumAnalyser& analyser,
                        float minimumFrequencyHz,
                        float maximumFrequencyHz)
{
    if (analyser.getFrameCount() == 0)
        return;

    const auto levels = spectrumLevels(analyser, bounds, minimumFrequencyHz, maximumFrequencyHz);
    const auto line = spectrumLinePath(levels, bounds);
    const auto fill = closeSpectrumToBottom(line, bounds);

    graphics.setColour(juce::Colour(0x14ffc95e));
    graphics.fillPath(fill);
    graphics.setColour(juce::Colour(0x40ffc95e));
    graphics.strokePath(line, juce::PathStrokeType(3.4f));
    graphics.setColour(juce::Colour(0xf2ffc95e));
    graphics.strokePath(line, juce::PathStrokeType(1.5f));
}

void drawSpectrumLegend(juce::Graphics& graphics, juce::Rectangle<float> bounds)
{
    const auto legendX = bounds.getRight() - 218.0f;
    const auto legendY = bounds.getY() + 8.0f;
    graphics.setColour(juce::Colour(0xaa080b0f));
    graphics.fillRoundedRectangle(legendX - 8.0f, legendY - 4.0f, 216.0f, 34.0f, 5.0f);
    graphics.setFont(juce::Font(juce::FontOptions(10.5f, juce::Font::bold)));

    graphics.setColour(juce::Colour(0xff4fc9e8));
    graphics.fillRoundedRectangle(legendX, legendY + 2.0f, 10.0f, 3.0f, 1.5f);
    graphics.setColour(juce::Colours::white.withAlpha(0.85f));
    graphics.drawText("input (pre)", static_cast<int>(legendX + 16.0f), static_cast<int>(legendY - 2.0f),
                      180, 13, juce::Justification::left, false);

    graphics.setColour(juce::Colour(0xffffc95e));
    graphics.fillRoundedRectangle(legendX, legendY + 19.0f, 10.0f, 3.0f, 1.5f);
    graphics.setColour(juce::Colours::white.withAlpha(0.85f));
    graphics.drawText("processed output (post)", static_cast<int>(legendX + 16.0f),
                      static_cast<int>(legendY + 13.0f), 190, 13, juce::Justification::left, false);
}

juce::String frequencyLabel(float frequencyHz)
{
    if (frequencyHz >= 1000.0f)
        return juce::String(static_cast<int>(frequencyHz / 1000.0f)) + "k";

    return juce::String(static_cast<int>(frequencyHz));
}

bool dynamicsVisible(const BandVisualState& band) noexcept
{
    return band.isRegion ? band.dynamicsMode != 0 : std::abs(band.dynamicRangeDb) > 0.01f;
}

float liveGainDb(const BandVisualState& band) noexcept
{
    return band.gainDb + (band.isRegion ? band.gainReductionDb : band.dynamicRangeDb);
}

double regionPlateauDb(const BandVisualState& band, double frequencyHz, float gainDb) noexcept
{
    const auto frequency = std::max(1.0, frequencyHz);
    const auto low = std::max(1.0f, band.lowFrequencyHz);
    const auto high = std::max(low * 1.001f, band.highFrequencyHz);
    const auto rise = 1.0 / (1.0 + std::exp(-std::log(frequency / low) * 10.0));
    const auto fall = 1.0 / (1.0 + std::exp(-std::log(high / frequency) * 10.0));
    return static_cast<double>(gainDb) * std::min(rise, fall);
}

juce::Path responsePath(juce::Rectangle<float> bounds,
                        const std::function<double(double)>& response,
                        float minimumFrequencyHz,
                        float maximumFrequencyHz,
                        float displayRangeDb)
{
    juce::Path path;

    for (int point = 0; point < curvePointCount; ++point)
    {
        const auto proportion = static_cast<float>(point) / static_cast<float>(curvePointCount - 1);
        const auto x = bounds.getX() + proportion * bounds.getWidth();
        const auto frequencyHz = SpectrumDisplayGeometry::xToFrequency(
            x, bounds, minimumFrequencyHz, maximumFrequencyHz);
        const auto y = SpectrumDisplayGeometry::decibelsToY(
            static_cast<float>(response(frequencyHz)), bounds, displayRangeDb);

        if (point == 0)
            path.startNewSubPath(x, y);
        else
            path.lineTo(x, y);
    }

    return path;
}

juce::Path closedToZero(juce::Path path, juce::Rectangle<float> bounds, float displayRangeDb)
{
    const auto zeroY = SpectrumDisplayGeometry::decibelsToY(0.0f, bounds, displayRangeDb);
    path.lineTo(bounds.getRight(), zeroY);
    path.lineTo(bounds.getX(), zeroY);
    path.closeSubPath();
    return path;
}

juce::Path fillBetween(juce::Rectangle<float> bounds,
                       const std::function<double(double)>& upperResponse,
                       const std::function<double(double)>& lowerResponse,
                       float minimumFrequencyHz,
                       float maximumFrequencyHz,
                       float displayRangeDb)
{
    juce::Path path;

    for (int point = 0; point < curvePointCount; ++point)
    {
        const auto proportion = static_cast<float>(point) / static_cast<float>(curvePointCount - 1);
        const auto x = bounds.getX() + proportion * bounds.getWidth();
        const auto frequencyHz = SpectrumDisplayGeometry::xToFrequency(
            x, bounds, minimumFrequencyHz, maximumFrequencyHz);
        const auto y = SpectrumDisplayGeometry::decibelsToY(
            static_cast<float>(upperResponse(frequencyHz)), bounds, displayRangeDb);

        if (point == 0)
            path.startNewSubPath(x, y);
        else
            path.lineTo(x, y);
    }

    for (int point = curvePointCount - 1; point >= 0; --point)
    {
        const auto proportion = static_cast<float>(point) / static_cast<float>(curvePointCount - 1);
        const auto x = bounds.getX() + proportion * bounds.getWidth();
        const auto frequencyHz = SpectrumDisplayGeometry::xToFrequency(
            x, bounds, minimumFrequencyHz, maximumFrequencyHz);
        const auto y = SpectrumDisplayGeometry::decibelsToY(
            static_cast<float>(lowerResponse(frequencyHz)), bounds, displayRangeDb);
        path.lineTo(x, y);
    }

    path.closeSubPath();
    return path;
}

void drawDashedVertical(juce::Graphics& graphics, float x, float top, float bottom, float dash)
{
    for (float y = top; y < bottom; y += dash * 2.0f)
        graphics.drawLine(x, y, x, std::min(y + dash, bottom), 1.6f);
}

juce::String routingTag(int routing)
{
    switch (routing)
    {
        case 1: return "MID";
        case 2: return "SIDE";
        case 3: return "L";
        case 4: return "R";
        default: return {};
    }
}

void drawBandCurve(juce::Graphics& graphics,
                   juce::Rectangle<float> bounds,
                   const BandVisualState& band,
                   int index,
                   double sampleRate,
                   bool dense,
                   bool dimmed,
                   const BandInteractionController* interactionController,
                   float minimumFrequencyHz,
                   float maximumFrequencyHz,
                   float displayRangeDb);

void drawRegionBand(juce::Graphics& graphics,
                    juce::Rectangle<float> bounds,
                    const BandVisualState& band,
                    int index,
                    bool dense,
                    bool dimmed,
                    const BandInteractionController* interactionController,
                    float minimumFrequencyHz,
                    float maximumFrequencyHz,
                    float displayRangeDb)
{
    const auto lowX = SpectrumDisplayGeometry::frequencyToX(
        band.lowFrequencyHz, bounds, minimumFrequencyHz, maximumFrequencyHz);
    const auto highX = SpectrumDisplayGeometry::frequencyToX(
        band.highFrequencyHz, bounds, minimumFrequencyHz, maximumFrequencyHz);
    const auto colour = SpectrumDisplayGeometry::bandColour(index);
    const auto stateAlpha = band.bypassed ? 0.40f : dimmed ? 0.25f : 1.0f;
    const auto staticResponse = [&band](double frequencyHz)
    {
        return regionPlateauDb(band, frequencyHz, band.gainDb);
    };
    const auto liveResponse = [&band](double frequencyHz)
    {
        return regionPlateauDb(band, frequencyHz, liveGainDb(band));
    };

    if (! dense)
    {
        for (int pass = 3; pass >= 1; --pass)
        {
            const auto fraction = static_cast<float>(pass) / 3.0f;
            const auto layerResponse = [&band, fraction](double frequencyHz)
            {
                return regionPlateauDb(band, frequencyHz, band.gainDb * fraction);
            };
            const auto alpha = pass == 3 ? 0.16f : pass == 2 ? 0.10f : 0.055f;
            graphics.setColour(colour.withAlpha(alpha * stateAlpha));
            graphics.fillPath(closedToZero(responsePath(bounds, layerResponse, minimumFrequencyHz,
                                                        maximumFrequencyHz, displayRangeDb),
                                           bounds, displayRangeDb));
        }

        if (dynamicsVisible(band))
        {
            graphics.setColour(colour.withAlpha(0.24f * stateAlpha));
            graphics.fillPath(fillBetween(bounds, staticResponse, liveResponse, minimumFrequencyHz,
                                          maximumFrequencyHz, displayRangeDb));
        }
    }
    else if (dynamicsVisible(band))
    {
        graphics.setColour(colour.withAlpha(0.13f * stateAlpha));
        graphics.fillPath(fillBetween(bounds, staticResponse, liveResponse, minimumFrequencyHz,
                                      maximumFrequencyHz, displayRangeDb));
    }

    const auto selected = interactionController != nullptr && interactionController->isBandSelected(index);
    graphics.setColour(colour.withAlpha(0.58f * stateAlpha));
    drawDashedVertical(graphics, lowX, bounds.getY(), bounds.getBottom(), 4.0f);
    drawDashedVertical(graphics, highX, bounds.getY(), bounds.getBottom(), 4.0f);

    graphics.setColour(colour.withAlpha((band.muted ? 0.40f : 0.90f) * stateAlpha));
    graphics.strokePath(responsePath(bounds, staticResponse, minimumFrequencyHz,
                                     maximumFrequencyHz, displayRangeDb),
                        juce::PathStrokeType(dense ? 1.2f : selected ? 3.2f : 2.4f));

    if (dynamicsVisible(band))
    {
        graphics.setColour(juce::Colours::white.withAlpha(0.92f * stateAlpha));
        graphics.strokePath(responsePath(bounds, liveResponse, minimumFrequencyHz,
                                         maximumFrequencyHz, displayRangeDb),
                            juce::PathStrokeType(dense ? 1.4f : selected ? 3.4f : 2.8f));
    }
}

void drawBandCurve(juce::Graphics& graphics,
                   juce::Rectangle<float> bounds,
                   const BandVisualState& band,
                   int index,
                   double sampleRate,
                   bool dense,
                   bool dimmed,
                   const BandInteractionController* interactionController,
                   float minimumFrequencyHz,
                   float maximumFrequencyHz,
                   float displayRangeDb)
{
    if (band.isRegion)
    {
        drawRegionBand(graphics, bounds, band, index, dense, dimmed, interactionController,
                       minimumFrequencyHz, maximumFrequencyHz, displayRangeDb);
        return;
    }

    const auto colour = SpectrumDisplayGeometry::bandColour(index);
    const auto stateAlpha = band.bypassed ? 0.40f : dimmed ? 0.25f : 1.0f;
    const auto staticResponse = [&band, sampleRate](double frequencyHz)
    {
        return SpectrumDisplayGeometry::shapeMagnitudeDb(
            band.shape, frequencyHz, band.frequencyHz, band.q, band.gainDb,
            band.slopeDbPerOctave, sampleRate);
    };
    const auto curve = responsePath(bounds, staticResponse, minimumFrequencyHz,
                                   maximumFrequencyHz, displayRangeDb);

    if (! dense)
    {
        graphics.setColour(colour.withAlpha(0.075f * stateAlpha));
        graphics.fillPath(closedToZero(curve, bounds, displayRangeDb));
    }

    if (dynamicsVisible(band))
    {
        const auto liveResponse = [&band, sampleRate](double frequencyHz)
        {
            return SpectrumDisplayGeometry::shapeMagnitudeDb(
                band.shape, frequencyHz, band.frequencyHz, band.q, liveGainDb(band),
                band.slopeDbPerOctave, sampleRate);
        };
        graphics.setColour(colour.withAlpha((dense ? 0.18f : 0.24f) * stateAlpha));
        graphics.fillPath(fillBetween(bounds, staticResponse, liveResponse, minimumFrequencyHz,
                                      maximumFrequencyHz, displayRangeDb));
    }

    const auto selected = interactionController != nullptr && interactionController->isBandSelected(index);
    graphics.setColour(colour.withAlpha((band.muted ? 0.38f : 0.86f) * stateAlpha));
    graphics.strokePath(curve, juce::PathStrokeType(dense ? 1.2f : selected ? 2.5f : 2.1f));

    if (dynamicsVisible(band))
    {
        const auto liveResponse = [&band, sampleRate](double frequencyHz)
        {
            return SpectrumDisplayGeometry::shapeMagnitudeDb(
                band.shape, frequencyHz, band.frequencyHz, band.q, liveGainDb(band),
                band.slopeDbPerOctave, sampleRate);
        };
        graphics.setColour(juce::Colours::white.withAlpha(0.90f * stateAlpha));
        graphics.strokePath(responsePath(bounds, liveResponse, minimumFrequencyHz,
                                         maximumFrequencyHz, displayRangeDb),
                            juce::PathStrokeType(dense ? 1.9f : selected ? 3.4f : 2.8f));
    }
}

void drawCompositeCurve(juce::Graphics& graphics,
                        juce::Rectangle<float> bounds,
                        std::span<const BandVisualState> bands,
                        double sampleRate,
                        float minimumFrequencyHz,
                        float maximumFrequencyHz,
                        float displayRangeDb)
{
    auto hasActiveBand = false;

    for (const auto& band : bands)
        hasActiveBand = hasActiveBand || (band.active && ! band.muted);

    if (! hasActiveBand)
        return;

    const auto totalResponse = [&bands, sampleRate](double frequencyHz)
    {
        auto totalDb = 0.0;

        for (const auto& band : bands)
        {
            if (! band.active || band.muted)
                continue;

            if (band.isRegion)
                totalDb += regionPlateauDb(band, frequencyHz, band.gainDb);
            else
                totalDb += SpectrumDisplayGeometry::shapeMagnitudeDb(
                    band.shape, frequencyHz, band.frequencyHz, band.q, band.gainDb,
                    band.slopeDbPerOctave, sampleRate);
        }

        return totalDb;
    };

    graphics.setColour(juce::Colour(0xffe7eef1).withAlpha(0.78f));
    graphics.strokePath(responsePath(bounds, totalResponse, minimumFrequencyHz,
                                     maximumFrequencyHz, displayRangeDb),
                        juce::PathStrokeType(1.8f));
}

void drawBandBlob(juce::Graphics& graphics,
                  const BandVisualState& band,
                  int index,
                  bool dimmed,
                  int hoveredBand,
                  const BandInteractionController* interactionController,
                  juce::Rectangle<float> plot,
                  float minimumFrequencyHz,
                  float maximumFrequencyHz,
                  float displayRangeDb)
{
    const auto colour = SpectrumDisplayGeometry::bandColour(index);
    const auto outer = SpectrumDisplayGeometry::bandBlobBounds(
        band, plot, minimumFrequencyHz, maximumFrequencyHz, displayRangeDb);
    const auto x = outer.getCentreX();
    const auto y = outer.getCentreY();
    const auto stateAlpha = band.bypassed ? 0.40f : dimmed ? 0.25f : 1.0f;

    graphics.setColour(juce::Colour(0xff0d151b).withAlpha(0.92f * stateAlpha));
    graphics.fillEllipse(outer);
    const auto selected = interactionController != nullptr && interactionController->isBandSelected(index);
    const auto hovered = index == hoveredBand;

    if (selected || hovered)
    {
        graphics.setColour(colour.withAlpha((hovered ? 0.32f : 0.25f) * stateAlpha));
        graphics.drawEllipse(outer.expanded(2.4f), hovered && ! selected ? 2.0f : 3.0f);
    }

    if (dynamicsVisible(band) && ! band.isRegion)
    {
        const auto pulse = 0.5f + 0.5f * std::sin(static_cast<float>(juce::Time::getMillisecondCounterHiRes() * 0.006));
        graphics.setColour(colour.withAlpha((0.20f + pulse * 0.28f) * stateAlpha));
        graphics.drawEllipse(outer.expanded(4.5f + pulse * 1.5f), 1.8f);
    }

    graphics.setColour((band.muted ? juce::Colour(0xff74838b) : colour).withAlpha(0.95f * stateAlpha));
    graphics.drawEllipse(outer.reduced(0.7f), selected ? 2.6f : 2.0f);

    graphics.setColour(juce::Colour(0xffeef6f6).withAlpha(stateAlpha));
    graphics.setFont(juce::Font { juce::FontOptions(10.5f, juce::Font::bold) });
    graphics.drawText(juce::String(index + 1), outer, juce::Justification::centred, false);

    if (band.saturationEnabled)
    {
        graphics.setColour(juce::Colour(0xffff9d42).withAlpha(stateAlpha));
        graphics.fillEllipse(juce::Rectangle<float>(7.0f, 7.0f).withCentre({ x + 10.5f, y + 8.0f }));
    }

    const auto tag = routingTag(band.routing);

    if (tag.isNotEmpty())
    {
        graphics.setColour(juce::Colour(0xff8ff5e4).withAlpha(stateAlpha));
        graphics.setFont(juce::Font { juce::FontOptions(8.0f, juce::Font::bold) });
        graphics.drawText(tag, juce::Rectangle<float>(x - 20.0f, y - 28.0f, 40.0f, 10.0f),
                          juce::Justification::centred, false);
    }

    if (dynamicsVisible(band))
    {
        const auto offsetDb = band.isRegion ? band.gainReductionDb : band.dynamicRangeDb;
        const auto magnitude = std::abs(offsetDb);
        const auto text = (offsetDb > 0.0f ? "+" : "-") + juce::String(magnitude, 1);
        graphics.setColour((magnitude > 0.2f ? colour : juce::Colour(0xff72838d)).withAlpha(stateAlpha));
        graphics.setFont(juce::Font { juce::FontOptions(8.2f, juce::Font::bold) });
        graphics.drawText(text, juce::Rectangle<float>(x - 22.0f, y + 14.0f, 44.0f, 11.0f),
                          juce::Justification::centred, false);
    }

    if (band.bypassed || band.muted || band.soloed)
    {
        const auto stateText = band.bypassed ? "BYP" : band.muted ? "MUTE" : "SOLO";
        graphics.setColour(juce::Colour(0xffd7e0e4).withAlpha(0.72f));
        graphics.setFont(juce::Font { juce::FontOptions(7.5f, juce::Font::bold) });
        graphics.drawText(stateText, juce::Rectangle<float>(x - 22.0f, y - 13.0f, 44.0f, 9.0f),
                          juce::Justification::centred, false);
    }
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
    drawInputSpectrum(graphics, bounds, analyser, minimumFrequencyHz, maximumFrequencyHz);
}

void SpectrumDisplayRenderer::drawPrePostSpectrum(juce::Graphics& graphics,
                                                  juce::Rectangle<float> bounds,
                                                  const SpectrumAnalyser& preAnalyser,
                                                  const SpectrumAnalyser& postAnalyser,
                                                  float minimumFrequencyHz,
                                                  float maximumFrequencyHz,
                                                  bool postEmphasised)
{
    if (&preAnalyser == &postAnalyser)
    {
        drawInputSpectrum(graphics, bounds, preAnalyser, minimumFrequencyHz, maximumFrequencyHz);
        return;
    }

    if (postEmphasised)
    {
        drawInputSpectrum(graphics, bounds, preAnalyser, minimumFrequencyHz, maximumFrequencyHz);
        drawOutputSpectrum(graphics, bounds, postAnalyser, minimumFrequencyHz, maximumFrequencyHz);
    }
    else
    {
        drawOutputSpectrum(graphics, bounds, postAnalyser, minimumFrequencyHz, maximumFrequencyHz);
        drawInputSpectrum(graphics, bounds, preAnalyser, minimumFrequencyHz, maximumFrequencyHz);
    }

    drawSpectrumLegend(graphics, bounds);
}

void SpectrumDisplayRenderer::drawBands(juce::Graphics& graphics,
                                        juce::Rectangle<float> bounds,
                                        const BandVisualStateProvider& bandProvider,
                                        const BandInteractionController* interactionController,
                                        int hoveredBand,
                                        float minimumFrequencyHz,
                                        float maximumFrequencyHz,
                                        float displayRangeDb)
{
    std::array<BandVisualState, 32> states {};
    const auto count = std::clamp(bandProvider.getNumVisualBands(), 0,
                                  static_cast<int>(states.size()));

    for (int index = 0; index < count; ++index)
        states[static_cast<std::size_t>(index)] = bandProvider.getVisualBandState(index);

    const auto bands = std::span<const BandVisualState>(states.data(), static_cast<std::size_t>(count));
    const auto sampleRate = bandProvider.getVisualSampleRate();
    auto activeCount = 0;
    auto anySoloed = false;

    for (const auto& band : bands)
    {
        if (band.active)
            ++activeCount;

        anySoloed = anySoloed || (band.active && band.soloed);
    }

    const auto dense = activeCount > 10;

    for (std::size_t index = 0; index < bands.size(); ++index)
    {
        const auto& band = bands[index];

        if (band.active)
            drawBandCurve(graphics, bounds, band, static_cast<int>(index), sampleRate, dense,
                          anySoloed && ! band.soloed, interactionController,
                          minimumFrequencyHz, maximumFrequencyHz, displayRangeDb);
    }

    drawCompositeCurve(graphics, bounds, bands, sampleRate,
                       minimumFrequencyHz, maximumFrequencyHz, displayRangeDb);

    const auto plot = bounds;

    for (std::size_t index = 0; index < bands.size(); ++index)
    {
        const auto& band = bands[index];

        if (band.active)
            drawBandBlob(graphics, band, static_cast<int>(index), anySoloed && ! band.soloed,
                         hoveredBand, interactionController, plot,
                         minimumFrequencyHz, maximumFrequencyHz, displayRangeDb);
    }
}
}
