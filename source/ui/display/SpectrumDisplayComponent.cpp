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

float centreFrequency(const strata::BandVisualState& band)
{
    return band.isRegion ? std::sqrt(band.lowFrequencyHz * band.highFrequencyHz) : band.frequencyHz;
}

void drawDashedVertical(juce::Graphics& graphics, float x, float top, float bottom, float dash = 5.0f)
{
    for (float y = top; y < bottom; y += dash * 2.0f)
        graphics.drawLine(x, y, x, std::min(y + dash, bottom), 1.0f);
}

}

SpectrumDisplayComponent::SpectrumDisplayComponent(SpectrumAnalyser& analyserToUse,
                                                   const BandVisualStateProvider& bandProviderToUse,
                                                   BandInteractionController* interactionControllerToUse)
    : analyser(analyserToUse),
      bandProvider(bandProviderToUse),
      interactionController(interactionControllerToUse)
{
    setOpaque(true);
    setWantsKeyboardFocus(true);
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

float SpectrumDisplayComponent::yToDecibels(float y, juce::Rectangle<float> bounds) noexcept
{
    const auto position = std::clamp((y - bounds.getY()) / bounds.getHeight(), 0.0f, 1.0f);
    return displayRangeDb - position * displayRangeDb * 2.0f;
}

juce::Rectangle<float> SpectrumDisplayComponent::getPlotBounds() const noexcept
{
    return getLocalBounds().toFloat().reduced(8.0f, 8.0f);
}

int SpectrumDisplayComponent::hitTestBand(juce::Point<float> position) const
{
    const auto bounds = getPlotBounds();
    constexpr float hitRadius = 13.0f;
    auto bestDistanceSquared = hitRadius * hitRadius;
    auto bestIndex = -1;

    for (int index = bandProvider.getNumVisualBands() - 1; index >= 0; --index)
    {
        const auto band = bandProvider.getVisualBandState(index);

        if (! band.active)
            continue;

        const auto usesGainHandle = band.shape != TPTShape::lowCut
                                    && band.shape != TPTShape::highCut
                                    && band.shape != TPTShape::notch
                                    && band.shape != TPTShape::bandPass;
        const auto centre = juce::Point<float>(frequencyToX(centreFrequency(band), bounds),
                                               decibelsToY(usesGainHandle ? band.gainDb : 0.0f, bounds));
        const auto distanceSquared = centre.getDistanceSquaredFrom(position);

        if (distanceSquared <= bestDistanceSquared)
        {
            bestDistanceSquared = distanceSquared;
            bestIndex = index;
        }
    }

    return bestIndex;
}


int SpectrumDisplayComponent::hitTestRegionEdge(juce::Point<float> position, int& edge) const
{
    const auto bounds = getPlotBounds();

    if (! bounds.contains(position))
        return -1;

    for (int index = bandProvider.getNumVisualBands() - 1; index >= 0; --index)
    {
        const auto band = bandProvider.getVisualBandState(index);

        if (! band.active || ! band.isRegion)
            continue;

        const auto lowX = frequencyToX(band.lowFrequencyHz, bounds);
        const auto highX = frequencyToX(band.highFrequencyHz, bounds);

        if (std::abs(position.x - lowX) <= 6.0f)
        {
            edge = -1;
            return index;
        }

        if (std::abs(position.x - highX) <= 6.0f)
        {
            edge = 1;
            return index;
        }
    }

    edge = 0;
    return -1;
}

double SpectrumDisplayComponent::bellMagnitudeDb(double frequencyHz,
                                                  double centreFrequencyHz,
                                                  double q,
                                                  double gainDb,
                                                  double sampleRate) noexcept
{
    const auto magnitude = analyticBellMagnitude(frequencyHz, centreFrequencyHz, q, gainDb, sampleRate);
    return juce::Decibels::gainToDecibels(magnitude, -100.0);
}

double SpectrumDisplayComponent::shapeMagnitudeDb(TPTShape shape,
                                                   double frequencyHz,
                                                   double centreFrequencyHz,
                                                   double q,
                                                   double gainDb,
                                                   double slopeDbPerOctave,
                                                   double sampleRate) noexcept
{
    const auto magnitude = analyticShapeMagnitude(shape,
                                                  frequencyHz,
                                                  centreFrequencyHz,
                                                  q,
                                                  gainDb,
                                                  slopeDbPerOctave,
                                                  sampleRate);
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

void SpectrumDisplayComponent::mouseDown(const juce::MouseEvent& event)
{
    if (interactionController == nullptr)
        return;

    grabKeyboardFocus();
    const auto hitBand = hitTestBand(event.position);
    auto edge = 0;
    const auto hitEdgeBand = hitBand < 0 ? hitTestRegionEdge(event.position, edge) : -1;

    if (event.mods.isRightButtonDown())
    {
        if (hitBand >= 0)
        {
            interactionController->selectBand(hitBand);
            showBandMenu(hitBand, event.position);
        }

        return;
    }

    if (hitBand >= 0 && event.mods.isShiftDown())
    {
        interactionController->toggleBandSelection(hitBand);
        draggedBand = -1;
        return;
    }

    const auto selected = hitBand >= 0 ? hitBand : hitEdgeBand;
    interactionController->selectBand(selected);
    draggedBand = selected;
    draggedEdge = hitBand >= 0 ? 0 : edge;

    if (draggedBand >= 0)
    {
        const auto band = bandProvider.getVisualBandState(draggedBand);
        dragStartPosition = event.position;
        dragStartFrequencyHz = band.frequencyHz;
        dragStartGainDb = band.gainDb;
        dragStartLowFrequencyHz = band.lowFrequencyHz;
        dragStartHighFrequencyHz = band.highFrequencyHz;
        interactionController->beginBandGesture(draggedBand);
    }
}

void SpectrumDisplayComponent::mouseDrag(const juce::MouseEvent& event)
{
    if (interactionController == nullptr || draggedBand < 0)
        return;

    const auto bounds = getPlotBounds();

    if (draggedEdge != 0)
    {
        auto frequencyHz = xToFrequency(event.position.x, bounds);

        for (int index = 0; index < bandProvider.getNumVisualBands(); ++index)
        {
            if (index == draggedBand)
                continue;

            const auto other = bandProvider.getVisualBandState(index);

            if (! other.active || ! other.isRegion)
                continue;

            for (const auto edgeFrequency : { other.lowFrequencyHz, other.highFrequencyHz })
                if (std::abs(frequencyToX(edgeFrequency, bounds) - frequencyToX(frequencyHz, bounds)) < 7.0f)
                    frequencyHz = edgeFrequency;
        }

        if (draggedEdge < 0)
            interactionController->setBandRegionFrequencies(draggedBand,
                                                            std::min(frequencyHz, dragStartHighFrequencyHz / 1.02f),
                                                            dragStartHighFrequencyHz);
        else
            interactionController->setBandRegionFrequencies(draggedBand,
                                                            dragStartLowFrequencyHz,
                                                            std::max(frequencyHz, dragStartLowFrequencyHz * 1.02f));
        return;
    }

    const auto fineScale = event.mods.isShiftDown() ? 0.1f : 1.0f;
    const auto deltaX = (event.position.x - dragStartPosition.x) * fineScale;
    const auto deltaY = (event.position.y - dragStartPosition.y) * fineScale;
    const auto startX = frequencyToX(dragStartFrequencyHz, bounds);
    const auto frequencyHz = xToFrequency(startX + deltaX, bounds);
    const auto gainDb = dragStartGainDb - deltaY * (displayRangeDb * 2.0f / bounds.getHeight());

    interactionController->setBandFrequency(draggedBand, frequencyHz);
    interactionController->setBandGain(draggedBand, gainDb);
}

void SpectrumDisplayComponent::mouseUp(const juce::MouseEvent&)
{
    if (interactionController != nullptr && draggedBand >= 0)
        interactionController->endBandGesture(draggedBand);

    draggedBand = -1;
    draggedEdge = 0;
}

void SpectrumDisplayComponent::mouseDoubleClick(const juce::MouseEvent& event)
{
    if (interactionController == nullptr || hitTestBand(event.position) >= 0)
        return;

    const auto bounds = getPlotBounds();
    const auto frequencyHz = xToFrequency(event.position.x, bounds);
    const auto index = event.mods.isAltDown()
                       ? interactionController->createRegionBand(frequencyHz / 1.5f, frequencyHz * 1.5f)
                       : interactionController->createPointBand(frequencyHz, 0.0f);

    if (index < 0)
        return;

    interactionController->selectBand(index);
    interactionController->beginBandGesture(index);
    draggedBand = index;
    dragStartPosition = event.position;
    dragStartFrequencyHz = frequencyHz;
    dragStartGainDb = 0.0f;
}

void SpectrumDisplayComponent::mouseWheelMove(const juce::MouseEvent& event,
                                               const juce::MouseWheelDetails& details)
{
    if (interactionController == nullptr)
        return;

    const auto index = hitTestBand(event.position);

    if (index < 0)
        return;

    const auto band = bandProvider.getVisualBandState(index);
    const auto wheelSteps = details.deltaY * 8.0f;

    if (event.mods.isAltDown())
    {
        const auto stepDb = event.mods.isShiftDown() ? 0.25f : 1.0f;
        interactionController->setBandDynamicRange(index,
                                                   std::clamp(band.dynamicRangeDb + wheelSteps * stepDb,
                                                              -18.0f, 18.0f));
        return;
    }

    if (event.mods.isCtrlDown())
    {
        const auto direction = details.deltaY > 0.0f ? 6 : -6;
        interactionController->setBandSlope(index,
                                            std::clamp(band.slopeDbPerOctave + direction, 6, 48));
        return;
    }

    const auto factor = std::pow(event.mods.isShiftDown() ? 1.05f : 1.18f, wheelSteps);
    interactionController->setBandQ(index, std::clamp(band.q * factor, 0.1f, 18.0f));
}

bool SpectrumDisplayComponent::keyPressed(const juce::KeyPress& key)
{
    if (interactionController == nullptr
        || (key != juce::KeyPress::deleteKey && key != juce::KeyPress::backspaceKey))
        return false;

    const auto selected = interactionController->getSelectedBand();

    if (selected < 0)
        return false;

    interactionController->deleteBand(selected);
    interactionController->selectBand(-1);
    return true;
}

void SpectrumDisplayComponent::showBandMenu(int index, juce::Point<float> position)
{
    if (interactionController == nullptr)
        return;

    static constexpr std::array<const char*, 8> shapeNames {
        "Bell", "Low Shelf", "High Shelf", "Low Cut", "High Cut", "Notch", "Tilt", "Band Pass"
    };

    const auto band = bandProvider.getVisualBandState(index);
    juce::PopupMenu menu;

    for (std::size_t shapeIndex = 0; shapeIndex < shapeNames.size(); ++shapeIndex)
        menu.addItem(static_cast<int>(shapeIndex) + 1,
                     shapeNames[shapeIndex],
                     true,
                     static_cast<int>(band.shape) == static_cast<int>(shapeIndex));

    menu.addSeparator();
    menu.addItem(100, "Delete Band");

    const auto screenPoint = getScreenPosition() + position.roundToInt();
    juce::Component::SafePointer<SpectrumDisplayComponent> safeThis(this);
    menu.showMenuAsync(juce::PopupMenu::Options()
                           .withTargetScreenArea(juce::Rectangle<int>(screenPoint.x, screenPoint.y, 1, 1)),
                       [safeThis, index](int result)
                       {
                           if (safeThis == nullptr || safeThis->interactionController == nullptr || result == 0)
                               return;

                           if (result == 100)
                           {
                               safeThis->interactionController->deleteBand(index);
                               safeThis->interactionController->selectBand(-1);
                               return;
                           }

                           safeThis->interactionController->setBandShape(index,
                                                                         static_cast<TPTShape>(result - 1));
                       });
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

    auto activeCount = 0;

    for (const auto& band : states)
        if (band.active)
            ++activeCount;

    const auto dense = activeCount > 10;

    for (std::size_t index = 0; index < states.size(); ++index)
    {
        const auto& band = states[index];

        if (band.active)
            drawBandCurve(graphics, bounds, band, static_cast<int>(index), sampleRate, dense);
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
                                             double sampleRate,
                                             bool dense) const
{
    if (band.isRegion)
    {
        drawRegionBand(graphics, bounds, band, index, dense);
        return;
    }

    juce::Path curve;

    for (int point = 0; point < curvePointCount; ++point)
    {
        const auto proportion = static_cast<float>(point) / static_cast<float>(curvePointCount - 1);
        const auto x = bounds.getX() + proportion * bounds.getWidth();
        const auto frequencyHz = xToFrequency(x, bounds);
        const auto magnitudeDb = shapeMagnitudeDb(band.shape, frequencyHz, band.frequencyHz, band.q, band.gainDb, band.slopeDbPerOctave, sampleRate);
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

    if (! dense)
    {
        graphics.setColour(colour.withAlpha(0.075f));
        graphics.fillPath(fill);
    }
    graphics.setColour(colour.withAlpha(0.84f));
    graphics.strokePath(curve, juce::PathStrokeType(1.45f));
}


void SpectrumDisplayComponent::drawRegionBand(juce::Graphics& graphics,
                                              juce::Rectangle<float> bounds,
                                              const BandVisualState& band,
                                              int index,
                                              bool dense) const
{
    const auto lowX = frequencyToX(band.lowFrequencyHz, bounds);
    const auto highX = frequencyToX(band.highFrequencyHz, bounds);
    const auto centreX = frequencyToX(centreFrequency(band), bounds);
    const auto zeroY = decibelsToY(band.gainDb, bounds);
    const auto colour = bandColour(index);
    const auto compressionDepth = std::min(42.0f, std::max(0.0f, -band.gainReductionDb) * 2.2f);
    const auto layer = juce::Rectangle<float>(lowX, zeroY - 6.0f, highX - lowX, 12.0f + compressionDepth);

    if (! dense)
    {
        graphics.setColour(colour.withAlpha(0.10f));
        graphics.fillRoundedRectangle(layer, 5.0f);

        if (compressionDepth > 0.5f)
        {
            graphics.setColour(colour.withAlpha(0.16f));
            graphics.fillRect(juce::Rectangle<float>(lowX, zeroY, highX - lowX, compressionDepth));
        }
    }

    graphics.setColour(colour.withAlpha(0.40f));
    drawDashedVertical(graphics, lowX, bounds.getY(), bounds.getBottom());
    drawDashedVertical(graphics, highX, bounds.getY(), bounds.getBottom());

    graphics.setColour(colour.withAlpha(0.86f));
    graphics.drawLine(lowX, zeroY - 6.0f, highX, zeroY - 6.0f, dense ? 0.8f : 1.4f);
    graphics.drawLine(lowX, zeroY + 6.0f + compressionDepth, highX, zeroY + 6.0f + compressionDepth, dense ? 0.8f : 1.2f);

    if (! dense && band.dynamicsMode != 0)
    {
        graphics.setColour(juce::Colour(0xffe7eef1).withAlpha(0.72f));
        graphics.drawLine(lowX, zeroY + compressionDepth, centreX, zeroY + compressionDepth, 1.2f);
    }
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
            if (band.active && ! band.isRegion)
                totalDb += shapeMagnitudeDb(band.shape, frequencyHz, band.frequencyHz, band.q, band.gainDb, band.slopeDbPerOctave, sampleRate);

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
    const auto x = frequencyToX(centreFrequency(band), bounds);
    const auto usesGainHandle = band.shape != TPTShape::lowCut
                                && band.shape != TPTShape::highCut
                                && band.shape != TPTShape::notch
                                && band.shape != TPTShape::bandPass;
    const auto y = decibelsToY(usesGainHandle ? band.gainDb : 0.0f, bounds);
    const auto colour = bandColour(index);
    constexpr float radius = 9.0f;
    const auto outer = juce::Rectangle<float>(radius * 2.0f, radius * 2.0f).withCentre({ x, y });

    graphics.setColour(juce::Colour(0xff0d151b).withAlpha(0.92f));
    graphics.fillEllipse(outer);
    const auto selected = interactionController != nullptr
                          && interactionController->isBandSelected(index);

    if (selected)
    {
        graphics.setColour(colour.withAlpha(0.25f));
        graphics.drawEllipse(outer.expanded(2.4f), 3.0f);
    }

    graphics.setColour(colour.withAlpha(0.95f));
    graphics.drawEllipse(outer.reduced(0.7f), selected ? 2.6f : 2.0f);

    graphics.setColour(juce::Colour(0xffeef6f6));
    graphics.setFont(juce::Font { juce::FontOptions(9.5f, juce::Font::bold) });
    graphics.drawText(juce::String(index + 1), outer, juce::Justification::centred, false);
}
}
