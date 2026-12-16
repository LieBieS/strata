#include "SpectrumDisplayComponent.h"

#include <array>
#include <functional>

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
        graphics.drawLine(x, y, x, std::min(y + dash, bottom), 1.6f);
}

juce::Path responsePath(juce::Rectangle<float> bounds, std::function<double(double)> response)
{
    juce::Path path;

    for (int point = 0; point < curvePointCount; ++point)
    {
        const auto proportion = static_cast<float>(point) / static_cast<float>(curvePointCount - 1);
        const auto x = bounds.getX() + proportion * bounds.getWidth();
        const auto frequencyHz = SpectrumDisplayComponent::xToFrequency(x, bounds);
        const auto y = curveY(bounds, response(frequencyHz));

        if (point == 0)
            path.startNewSubPath(x, y);
        else
            path.lineTo(x, y);
    }

    return path;
}

juce::Path closedToZero(juce::Path path, juce::Rectangle<float> bounds)
{
    const auto zeroY = SpectrumDisplayComponent::decibelsToY(0.0f, bounds);
    path.lineTo(bounds.getRight(), zeroY);
    path.lineTo(bounds.getX(), zeroY);
    path.closeSubPath();
    return path;
}

juce::Path fillBetween(juce::Rectangle<float> bounds,
                       std::function<double(double)> upperResponse,
                       std::function<double(double)> lowerResponse)
{
    juce::Path path;

    for (int point = 0; point < curvePointCount; ++point)
    {
        const auto proportion = static_cast<float>(point) / static_cast<float>(curvePointCount - 1);
        const auto x = bounds.getX() + proportion * bounds.getWidth();
        const auto frequencyHz = SpectrumDisplayComponent::xToFrequency(x, bounds);
        const auto y = curveY(bounds, upperResponse(frequencyHz));

        if (point == 0)
            path.startNewSubPath(x, y);
        else
            path.lineTo(x, y);
    }

    for (int point = curvePointCount - 1; point >= 0; --point)
    {
        const auto proportion = static_cast<float>(point) / static_cast<float>(curvePointCount - 1);
        const auto x = bounds.getX() + proportion * bounds.getWidth();
        const auto frequencyHz = SpectrumDisplayComponent::xToFrequency(x, bounds);
        path.lineTo(x, curveY(bounds, lowerResponse(frequencyHz)));
    }

    path.closeSubPath();
    return path;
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
    setTitle("Frequency display");
    setDescription("Interactive frequency display. Double-click creates a band, drag empty space selects bands, and right-click a band opens editing actions.");

    numericEntry.setVisible(false);
    numericEntry.setMultiLine(false);
    numericEntry.setReturnKeyStartsNewLine(false);
    numericEntry.setSelectAllWhenFocused(true);
    numericEntry.setCaretVisible(true);
    numericEntry.setPopupMenuEnabled(false);
    numericEntry.addListener(this);
    numericEntry.setTitle("Exact frequency entry");
    addChildComponent(numericEntry);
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
    const auto bounds = getLocalBounds().toFloat();
    return { bounds.getX() + 40.0f, bounds.getY() + 24.0f,
             bounds.getRight() - 20.0f, bounds.getBottom() - 40.0f };
}

juce::Rectangle<float> SpectrumDisplayComponent::blobBounds(const BandVisualState& band) const noexcept
{
    const auto bounds = getPlotBounds();
    const auto usesGainHandle = band.shape != TPTShape::lowCut
                                && band.shape != TPTShape::highCut
                                && band.shape != TPTShape::notch
                                && band.shape != TPTShape::bandPass;
    const auto x = frequencyToX(centreFrequency(band), bounds);
    const auto y = decibelsToY(usesGainHandle ? band.gainDb : 0.0f, bounds);
    return juce::Rectangle<float>(30.0f, 30.0f).withCentre({ x, y });
}

int SpectrumDisplayComponent::hitTestBand(juce::Point<float> position) const
{
    constexpr float hitRadius = 17.0f;
    auto bestDistanceSquared = hitRadius * hitRadius;
    auto bestIndex = -1;

    for (int index = bandProvider.getNumVisualBands() - 1; index >= 0; --index)
    {
        const auto band = bandProvider.getVisualBandState(index);

        if (! band.active)
            continue;

        const auto centre = blobBounds(band).getCentre();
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

juce::Rectangle<float> SpectrumDisplayComponent::getFrequencyReadoutBounds(int part) const noexcept
{
    if (interactionController == nullptr)
        return {};

    const auto selected = interactionController->getSelectedBand();

    if (selected < 0 || selected >= bandProvider.getNumVisualBands())
        return {};

    const auto band = bandProvider.getVisualBandState(selected);

    if (! band.active)
        return {};

    const auto plot = getPlotBounds();
    const auto height = 18.0f;

    if (! band.isRegion)
        return part == 1
               ? juce::Rectangle<float>(plot.getRight() - 112.0f, plot.getBottom() - height - 3.0f, 108.0f, height)
               : juce::Rectangle<float>();

    if (part == 1)
        return juce::Rectangle<float>(plot.getRight() - 184.0f, plot.getBottom() - height - 3.0f, 86.0f, height);

    if (part == 2)
        return juce::Rectangle<float>(plot.getRight() - 94.0f, plot.getBottom() - height - 3.0f, 86.0f, height);

    return {};
}

int SpectrumDisplayComponent::hitTestFrequencyReadout(juce::Point<float> position) const
{
    for (int part = 1; part <= 2; ++part)
    {
        const auto bounds = getFrequencyReadoutBounds(part);

        if (! bounds.isEmpty() && bounds.contains(position))
            return part;
    }

    return 0;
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
    auto bounds = getPlotBounds();
    graphics.fillAll(juce::Colour(0xff131820));
    drawSpectrum(graphics, bounds);
    drawGrid(graphics, bounds);
    drawBands(graphics, bounds);
    drawFrequencyReadouts(graphics, bounds);
    drawLegend(graphics);
    drawRubberBand(graphics);
}

void SpectrumDisplayComponent::mouseDown(const juce::MouseEvent& event)
{
    if (interactionController == nullptr)
        return;

    grabKeyboardFocus();
    dismissFrequencyEditor(false);

    if (event.mods.isRightButtonDown())
    {
        const auto hitBand = hitTestBand(event.position);

        if (hitBand >= 0)
        {
            interactionController->selectBand(hitBand);
            showBandMenu(hitBand, event.position);
        }

        return;
    }

    const auto readoutPart = hitTestFrequencyReadout(event.position);

    if (readoutPart != 0)
    {
        showFrequencyEditor(readoutPart);
        return;
    }

    const auto hitBand = hitTestBand(event.position);
    auto edge = 0;
    const auto hitEdgeBand = hitBand < 0 ? hitTestRegionEdge(event.position, edge) : -1;

    if (hitBand >= 0 && event.mods.isShiftDown())
    {
        interactionController->toggleBandSelection(hitBand);
        draggedBand = -1;
        return;
    }

    if (hitBand < 0 && hitEdgeBand < 0)
    {
        beginRubberBandSelection(event.position, event.mods.isShiftDown());
        draggedBand = -1;
        draggedEdge = 0;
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
    if (interactionController == nullptr)
        return;

    if (rubberBandActive)
    {
        updateRubberBandSelection(event.position);
        return;
    }

    if (draggedBand < 0)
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
    const auto gainDb = dragStartGainDb - deltaY * (displayRangeDb * 2.0f / bounds.getHeight());
    const auto draggedState = bandProvider.getVisualBandState(draggedBand);

    if (draggedState.isRegion)
    {
        const auto lowX = frequencyToX(dragStartLowFrequencyHz, bounds);
        const auto highX = frequencyToX(dragStartHighFrequencyHz, bounds);
        interactionController->setBandRegionFrequencies(draggedBand,
                                                        xToFrequency(lowX + deltaX, bounds),
                                                        xToFrequency(highX + deltaX, bounds));
        interactionController->setBandGain(draggedBand, gainDb);
        return;
    }

    const auto startX = frequencyToX(dragStartFrequencyHz, bounds);
    const auto frequencyHz = xToFrequency(startX + deltaX, bounds);

    interactionController->setBandFrequency(draggedBand, frequencyHz);
    interactionController->setBandGain(draggedBand, gainDb);
}

std::vector<int> SpectrumDisplayComponent::bandsIntersecting(juce::Rectangle<float> rectangle) const
{
    std::vector<int> result;

    for (int index = 0; index < bandProvider.getNumVisualBands(); ++index)
    {
        const auto band = bandProvider.getVisualBandState(index);

        if (band.active && rectangle.intersects(blobBounds(band).expanded(3.0f)))
            result.push_back(index);
    }

    return result;
}


void SpectrumDisplayComponent::beginRubberBandSelection(juce::Point<float> position, bool additive)
{
    rubberBandActive = true;
    rubberBandAdditive = additive;
    rubberBandStart = position;
    rubberBandBounds = juce::Rectangle<float>(position, position);

    if (! rubberBandAdditive && interactionController != nullptr)
        interactionController->selectBand(-1);

    repaint();
}

void SpectrumDisplayComponent::updateRubberBandSelection(juce::Point<float> position)
{
    if (! rubberBandActive)
        return;

    rubberBandBounds = juce::Rectangle<float>::leftTopRightBottom(std::min(rubberBandStart.x, position.x),
                                                                  std::min(rubberBandStart.y, position.y),
                                                                  std::max(rubberBandStart.x, position.x),
                                                                  std::max(rubberBandStart.y, position.y));
    repaint();
}

void SpectrumDisplayComponent::endRubberBandSelection()
{
    if (! rubberBandActive)
        return;

    const auto rectangle = rubberBandBounds;
    const auto wasClick = rectangle.getWidth() < 4.0f && rectangle.getHeight() < 4.0f;
    const auto indices = bandsIntersecting(rectangle);

    if (interactionController != nullptr)
    {
        if (! wasClick)
        {
            if (! rubberBandAdditive)
                interactionController->selectBand(indices.empty() ? -1 : indices.front());

            for (const auto index : indices)
                if (! interactionController->isBandSelected(index))
                    interactionController->toggleBandSelection(index);
        }
        else if (! rubberBandAdditive)
        {
            interactionController->selectBand(-1);
        }
    }

    rubberBandActive = false;
    rubberBandBounds = {};
    repaint();
}

void SpectrumDisplayComponent::mouseUp(const juce::MouseEvent&)
{
    if (interactionController != nullptr && rubberBandActive)
    {
        endRubberBandSelection();
        return;
    }

    if (interactionController != nullptr && draggedBand >= 0)
        interactionController->endBandGesture(draggedBand);

    draggedBand = -1;
    draggedEdge = 0;
}

void SpectrumDisplayComponent::mouseMove(const juce::MouseEvent& event)
{
    const auto band = hitTestBand(event.position);

    if (band != hoveredBand)
    {
        hoveredBand = band;
        repaint();
    }
}


void SpectrumDisplayComponent::mouseEnter(const juce::MouseEvent&)
{
    if (interactionController != nullptr && interactionController->supportsBandPlaybackStateControl())
        grabKeyboardFocus();
}

void SpectrumDisplayComponent::mouseExit(const juce::MouseEvent&)
{
    if (hoveredBand != -1)
    {
        hoveredBand = -1;
        repaint();
    }
}

void SpectrumDisplayComponent::mouseDoubleClick(const juce::MouseEvent& event)
{
    if (interactionController == nullptr || hitTestBand(event.position) >= 0)
        return;

    rubberBandActive = false;
    rubberBandBounds = {};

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
    if (interactionController == nullptr)
        return false;

    if (key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey)
    {
        auto deletedAny = false;

        for (int index = bandProvider.getNumVisualBands() - 1; index >= 0; --index)
        {
            if (! interactionController->isBandSelected(index))
                continue;

            interactionController->deleteBand(index);
            deletedAny = true;
        }

        if (! deletedAny)
            return false;

        interactionController->selectBand(-1);
        return true;
    }

    const auto keyCharacter = key.getTextCharacter() != 0 ? key.getTextCharacter()
                                                          : static_cast<juce::juce_wchar>(key.getKeyCode());
    const auto character = static_cast<juce::juce_wchar>(juce::CharacterFunctions::toLowerCase(keyCharacter));

    if (character != 's' && character != 'm' && character != 'b')
        return false;

    const auto target = hoveredBand >= 0 ? hoveredBand : interactionController->getSelectedBand();

    if (target < 0 || ! interactionController->supportsBandPlaybackStateControl())
        return false;

    const auto state = bandProvider.getVisualBandState(target);

    if (character == 's')
        interactionController->setBandSoloed(target, ! state.soloed);
    else if (character == 'm')
        interactionController->setBandMuted(target, ! state.muted);
    else
        interactionController->setBandBypassed(target, ! state.bypassed);

    return true;
}

void SpectrumDisplayComponent::showBandMenu(int index, juce::Point<float> position)
{
    if (interactionController == nullptr)
        return;

    static constexpr std::array<const char*, 8> shapeNames {
        "Bell", "Low Shelf", "High Shelf", "Low Cut", "High Cut", "Notch", "Tilt", "Band Pass"
    };
    static constexpr std::array<const char*, 3> modeNames { "Off", "DynEQ", "Full Dynamics" };
    static constexpr std::array<const char*, 5> routingNames { "Stereo", "Mid", "Side", "Left", "Right" };

    const auto band = bandProvider.getVisualBandState(index);
    juce::PopupMenu shapeMenu;

    for (std::size_t shapeIndex = 0; shapeIndex < shapeNames.size(); ++shapeIndex)
        shapeMenu.addItem(static_cast<int>(shapeIndex) + 1,
                          shapeNames[shapeIndex],
                          ! band.isRegion,
                          static_cast<int>(band.shape) == static_cast<int>(shapeIndex));

    juce::PopupMenu modeMenu;

    for (int mode = 0; mode < static_cast<int>(modeNames.size()); ++mode)
        modeMenu.addItem(20 + mode, modeNames[static_cast<std::size_t>(mode)], band.isRegion, band.dynamicsMode == mode);

    juce::PopupMenu routingMenu;

    for (int routing = 0; routing < static_cast<int>(routingNames.size()); ++routing)
        routingMenu.addItem(30 + routing, routingNames[static_cast<std::size_t>(routing)], band.isRegion, band.routing == routing);

    juce::PopupMenu menu;
    menu.addSubMenu("Shape", shapeMenu, ! band.isRegion);
    menu.addSubMenu("Dynamics Mode", modeMenu, band.isRegion);
    menu.addSubMenu("Routing", routingMenu, band.isRegion);
    menu.addSeparator();
    menu.addItem(100, band.isRegion ? "Convert to Point EQ" : "Convert to Region");
    menu.addSeparator();
    menu.addItem(200, "Delete Band");

    const auto screenPoint = getScreenPosition() + position.roundToInt();
    juce::Component::SafePointer<SpectrumDisplayComponent> safeThis(this);
    menu.showMenuAsync(juce::PopupMenu::Options()
                           .withTargetScreenArea(juce::Rectangle<int>(screenPoint.x, screenPoint.y, 1, 1)),
                       [safeThis, index](int result)
                       {
                           if (safeThis != nullptr)
                               safeThis->applyBandMenuAction(index, result);
                       });
}


void SpectrumDisplayComponent::commitFrequencyEditor()
{
    dismissFrequencyEditor(true);
    grabKeyboardFocus();
}

void SpectrumDisplayComponent::cancelFrequencyEditor()
{
    dismissFrequencyEditor(false);
    grabKeyboardFocus();
}

bool SpectrumDisplayComponent::applyBandMenuAction(int index, int result)
{
    if (interactionController == nullptr || result == 0)
        return false;

    if (result == 200)
    {
        interactionController->deleteBand(index);
        interactionController->selectBand(-1);
        return true;
    }

    if (result == 100)
    {
        const auto band = bandProvider.getVisualBandState(index);

        if (band.isRegion)
        {
            interactionController->setBandFrequency(index, std::sqrt(band.lowFrequencyHz * band.highFrequencyHz));
            interactionController->setBandType(index, false);
        }
        else
        {
            interactionController->setBandRegionFrequencies(index, band.frequencyHz / 1.5f, band.frequencyHz * 1.5f);
            interactionController->setBandType(index, true);
        }

        interactionController->selectBand(index);
        return true;
    }

    if (result >= 1 && result <= 8)
    {
        interactionController->setBandShape(index, static_cast<TPTShape>(result - 1));
        return true;
    }

    if (result >= 20 && result <= 22)
    {
        interactionController->setBandDynamicsControl(index, "DynamicsMode", static_cast<float>(result - 20));
        return true;
    }

    if (result >= 30 && result <= 34)
    {
        interactionController->setBandDynamicsControl(index, "Routing", static_cast<float>(result - 30));
        return true;
    }

    return false;
}

void SpectrumDisplayComponent::showFrequencyEditor(int part)
{
    if (interactionController == nullptr)
        return;

    const auto selected = interactionController->getSelectedBand();

    if (selected < 0)
        return;

    const auto readout = getFrequencyReadoutBounds(part);

    if (readout.isEmpty())
        return;

    const auto band = bandProvider.getVisualBandState(selected);
    numericEntryPart = part;
    numericEntryBand = selected;
    numericEntry.setBounds(readout.expanded(2.0f, 3.0f).getSmallestIntegerContainer());
    numericEntry.setColour(juce::TextEditor::backgroundColourId, juce::Colour(0xff14232c));
    numericEntry.setColour(juce::TextEditor::textColourId, juce::Colour(0xffe8f1f4));
    numericEntry.setColour(juce::TextEditor::outlineColourId, juce::Colour(0xff35d6c1));

    const auto value = ! band.isRegion || part == 1
                       ? (band.isRegion ? band.lowFrequencyHz : band.frequencyHz)
                       : band.highFrequencyHz;
    numericEntry.setText(formatFrequency(value), false);
    numericEntry.setVisible(true);
    numericEntry.grabKeyboardFocus();
    numericEntry.selectAll();
}

double SpectrumDisplayComponent::parseFrequencyText(const juce::String& text) noexcept
{
    const auto trimmed = text.trim().toLowerCase();
    const auto multiplier = trimmed.endsWith("k") || trimmed.endsWith("khz") ? 1000.0 : 1.0;
    return trimmed.retainCharacters("0123456789.").getDoubleValue() * multiplier;
}

void SpectrumDisplayComponent::applyFrequencyEditor()
{
    if (interactionController == nullptr || numericEntryBand < 0)
        return;

    const auto band = bandProvider.getVisualBandState(numericEntryBand);
    const auto entered = parseFrequencyText(numericEntry.getText());

    if (entered < 20.0 || entered > 20000.0)
        return;

    if (! band.isRegion)
    {
        interactionController->setBandFrequency(numericEntryBand, static_cast<float>(entered));
        return;
    }

    if (numericEntryPart == 2)
        interactionController->setBandRegionFrequencies(numericEntryBand, band.lowFrequencyHz, static_cast<float>(entered));
    else
        interactionController->setBandRegionFrequencies(numericEntryBand, static_cast<float>(entered), band.highFrequencyHz);
}

void SpectrumDisplayComponent::dismissFrequencyEditor(bool applyText)
{
    if (! numericEntry.isVisible())
        return;

    if (applyText)
        applyFrequencyEditor();

    numericEntry.setVisible(false);
    numericEntryPart = 0;
    numericEntryBand = -1;
}

void SpectrumDisplayComponent::textEditorReturnKeyPressed(juce::TextEditor& editor)
{
    if (&editor == &numericEntry)
    {
        dismissFrequencyEditor(true);
        grabKeyboardFocus();
    }
}

void SpectrumDisplayComponent::textEditorEscapeKeyPressed(juce::TextEditor& editor)
{
    if (&editor == &numericEntry)
    {
        dismissFrequencyEditor(false);
        grabKeyboardFocus();
    }
}

void SpectrumDisplayComponent::textEditorFocusLost(juce::TextEditor& editor)
{
    if (&editor == &numericEntry)
        dismissFrequencyEditor(true);
}

void SpectrumDisplayComponent::drawGrid(juce::Graphics& graphics, juce::Rectangle<float> bounds) const
{
    const auto gridColour = juce::Colours::white.withAlpha(0.045f);
    const auto zeroColour = juce::Colours::white.withAlpha(0.10f);
    const auto labelColour = juce::Colours::white.withAlpha(0.30f);

    graphics.setFont(juce::Font { juce::FontOptions(8.5f) });

    for (const auto frequencyHz : gridFrequencies)
    {
        const auto x = frequencyToX(frequencyHz, bounds);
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
        const auto y = decibelsToY(decibels, bounds);
        graphics.setColour(std::abs(decibels) < 0.01f ? zeroColour : gridColour);
        graphics.drawHorizontalLine(juce::roundToInt(y), bounds.getX(), bounds.getRight());

        graphics.setColour(labelColour);
        graphics.drawText((decibels > 0.0f ? "+" : "") + juce::String(static_cast<int>(decibels)),
                          juce::Rectangle<float>(bounds.getX() + 5.0f, y - 5.0f, 24.0f, 10.0f),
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

    juce::ColourGradient spectrumGradient(juce::Colour(0x3850a0b4),
                                          bounds.getX(), bounds.getY(),
                                          juce::Colour(0x0550a0b4),
                                          bounds.getX(), bounds.getBottom(),
                                          false);
    graphics.setGradientFill(spectrumGradient);
    graphics.fillPath(spectrumFill);
    graphics.setColour(juce::Colour(0xff5fc8e8).withAlpha(0.52f));
    graphics.strokePath(spectrumLine, juce::PathStrokeType(1.35f));
}

std::span<const BandVisualState> SpectrumDisplayComponent::collectBandStates(BandStates& states) const
{
    const auto count = std::min(bandProvider.getNumVisualBands(), static_cast<int>(states.size()));

    for (int index = 0; index < count; ++index)
        states[static_cast<std::size_t>(index)] = bandProvider.getVisualBandState(index);

    return { states.data(), static_cast<std::size_t>(std::max(0, count)) };
}

bool SpectrumDisplayComponent::dynamicsVisible(const BandVisualState& band) noexcept
{
    if (band.isRegion)
        return band.dynamicsMode != 0;

    return std::abs(band.dynamicRangeDb) > 0.01f;
}

float SpectrumDisplayComponent::liveGainDb(const BandVisualState& band) noexcept
{
    if (band.isRegion)
        return band.gainDb + band.gainReductionDb;

    return band.gainDb + band.dynamicRangeDb;
}

double SpectrumDisplayComponent::regionPlateauDb(const BandVisualState& band, double frequencyHz, float gainDb) noexcept
{
    const auto frequency = std::max(1.0, frequencyHz);
    const auto low = std::max(1.0f, band.lowFrequencyHz);
    const auto high = std::max(low * 1.001f, band.highFrequencyHz);
    const auto rise = 1.0 / (1.0 + std::exp(-std::log(frequency / low) * 10.0));
    const auto fall = 1.0 / (1.0 + std::exp(-std::log(high / frequency) * 10.0));
    return static_cast<double>(gainDb) * std::min(rise, fall);
}

void SpectrumDisplayComponent::drawBands(juce::Graphics& graphics, juce::Rectangle<float> bounds) const
{
    BandStates stateStorage {};
    const auto states = collectBandStates(stateStorage);
    const auto sampleRate = bandProvider.getVisualSampleRate();

    auto activeCount = 0;
    auto anySoloed = false;

    for (const auto& band : states)
    {
        if (band.active)
            ++activeCount;

        anySoloed = anySoloed || (band.active && band.soloed);
    }

    const auto dense = activeCount > 10;

    for (std::size_t index = 0; index < states.size(); ++index)
    {
        const auto& band = states[index];

        if (! band.active)
            continue;

        const auto dimmed = anySoloed && ! band.soloed;
        drawBandCurve(graphics, bounds, band, static_cast<int>(index), sampleRate, dense, dimmed);
    }

    drawCompositeCurve(graphics, bounds, states, sampleRate);

    for (std::size_t index = 0; index < states.size(); ++index)
    {
        const auto& band = states[index];

        if (! band.active)
            continue;

        const auto dimmed = anySoloed && ! band.soloed;
        drawBandBlob(graphics, bounds, band, static_cast<int>(index), dimmed);
    }
}

void SpectrumDisplayComponent::drawBandCurve(juce::Graphics& graphics,
                                             juce::Rectangle<float> bounds,
                                             const BandVisualState& band,
                                             int index,
                                             double sampleRate,
                                             bool dense,
                                             bool dimmed) const
{
    if (band.isRegion)
    {
        drawRegionBand(graphics, bounds, band, index, dense, dimmed);
        return;
    }

    const auto colour = bandColour(index);
    const auto stateAlpha = band.bypassed ? 0.40f : dimmed ? 0.25f : 1.0f;
    const auto staticResponse = [&band, sampleRate](double frequencyHz)
    {
        return shapeMagnitudeDb(band.shape, frequencyHz, band.frequencyHz, band.q,
                                band.gainDb, band.slopeDbPerOctave, sampleRate);
    };
    const auto curve = responsePath(bounds, staticResponse);

    if (! dense)
    {
        graphics.setColour(colour.withAlpha(0.075f * stateAlpha));
        graphics.fillPath(closedToZero(curve, bounds));
    }

    if (dynamicsVisible(band))
    {
        const auto liveResponse = [&band, sampleRate](double frequencyHz)
        {
            return shapeMagnitudeDb(band.shape, frequencyHz, band.frequencyHz, band.q,
                                    liveGainDb(band), band.slopeDbPerOctave, sampleRate);
        };
        graphics.setColour(colour.withAlpha((dense ? 0.18f : 0.24f) * stateAlpha));
        graphics.fillPath(fillBetween(bounds, staticResponse, liveResponse));
    }

    const auto selected = interactionController != nullptr && interactionController->isBandSelected(index);
    graphics.setColour(colour.withAlpha((band.muted ? 0.38f : 0.86f) * stateAlpha));
    graphics.strokePath(curve, juce::PathStrokeType(dense ? 1.2f : selected ? 2.5f : 2.1f));

    if (dynamicsVisible(band))
    {
        const auto liveResponse = [&band, sampleRate](double frequencyHz)
        {
            return shapeMagnitudeDb(band.shape, frequencyHz, band.frequencyHz, band.q,
                                    liveGainDb(band), band.slopeDbPerOctave, sampleRate);
        };
        graphics.setColour(juce::Colours::white.withAlpha(0.90f * stateAlpha));
        graphics.strokePath(responsePath(bounds, liveResponse), juce::PathStrokeType(dense ? 1.9f : selected ? 3.4f : 2.8f));
    }
}

void SpectrumDisplayComponent::drawRegionBand(juce::Graphics& graphics,
                                              juce::Rectangle<float> bounds,
                                              const BandVisualState& band,
                                              int index,
                                              bool dense,
                                              bool dimmed) const
{
    const auto lowX = frequencyToX(band.lowFrequencyHz, bounds);
    const auto highX = frequencyToX(band.highFrequencyHz, bounds);
    const auto colour = bandColour(index);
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
            graphics.fillPath(closedToZero(responsePath(bounds, layerResponse), bounds));
        }

        if (dynamicsVisible(band))
        {
            graphics.setColour(colour.withAlpha(0.24f * stateAlpha));
            graphics.fillPath(fillBetween(bounds, staticResponse, liveResponse));
        }
    }
    else if (dynamicsVisible(band))
    {
        graphics.setColour(colour.withAlpha(0.13f * stateAlpha));
        graphics.fillPath(fillBetween(bounds, staticResponse, liveResponse));
    }

    const auto selected = interactionController != nullptr && interactionController->isBandSelected(index);
    graphics.setColour(colour.withAlpha(0.58f * stateAlpha));
    drawDashedVertical(graphics, lowX, bounds.getY(), bounds.getBottom(), 4.0f);
    drawDashedVertical(graphics, highX, bounds.getY(), bounds.getBottom(), 4.0f);

    graphics.setColour(colour.withAlpha((band.muted ? 0.40f : 0.90f) * stateAlpha));
    graphics.strokePath(responsePath(bounds, staticResponse), juce::PathStrokeType(dense ? 1.2f : selected ? 3.2f : 2.4f));

    if (dynamicsVisible(band))
    {
        graphics.setColour(juce::Colours::white.withAlpha(0.92f * stateAlpha));
        graphics.strokePath(responsePath(bounds, liveResponse), juce::PathStrokeType(dense ? 1.4f : selected ? 3.4f : 2.8f));
    }
}

void SpectrumDisplayComponent::drawCompositeCurve(juce::Graphics& graphics,
                                                  juce::Rectangle<float> bounds,
                                                  std::span<const BandVisualState> bands,
                                                  double sampleRate) const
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
                totalDb += shapeMagnitudeDb(band.shape, frequencyHz, band.frequencyHz, band.q,
                                            band.gainDb, band.slopeDbPerOctave, sampleRate);
        }

        return totalDb;
    };

    graphics.setColour(juce::Colour(0xffe7eef1).withAlpha(0.78f));
    graphics.strokePath(responsePath(bounds, totalResponse), juce::PathStrokeType(1.8f));
}

juce::String SpectrumDisplayComponent::routingTag(int routing)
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

juce::String SpectrumDisplayComponent::formatFrequency(float frequencyHz)
{
    if (frequencyHz >= 1000.0f)
        return juce::String(frequencyHz / 1000.0f, 2) + " kHz";

    return juce::String(frequencyHz, 1) + " Hz";
}

void SpectrumDisplayComponent::drawBandBlob(juce::Graphics& graphics,
                                            juce::Rectangle<float> bounds,
                                            const BandVisualState& band,
                                            int index,
                                            bool dimmed) const
{
    juce::ignoreUnused(bounds);
    const auto colour = bandColour(index);
    const auto outer = blobBounds(band);
    const auto x = outer.getCentreX();
    const auto y = outer.getCentreY();
    const auto stateAlpha = band.bypassed ? 0.40f : dimmed ? 0.25f : 1.0f;

    graphics.setColour(juce::Colour(0xff0d151b).withAlpha(0.92f * stateAlpha));
    graphics.fillEllipse(outer);
    const auto selected = interactionController != nullptr
                          && interactionController->isBandSelected(index);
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
        graphics.drawText(text,
                          juce::Rectangle<float>(x - 22.0f, y + 14.0f, 44.0f, 11.0f),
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

void SpectrumDisplayComponent::drawFrequencyReadouts(juce::Graphics& graphics, juce::Rectangle<float> bounds) const
{
    juce::ignoreUnused(bounds);

    if (interactionController == nullptr)
        return;

    const auto selected = interactionController->getSelectedBand();

    if (selected < 0 || selected >= bandProvider.getNumVisualBands())
        return;

    const auto band = bandProvider.getVisualBandState(selected);

    if (! band.active)
        return;

    graphics.setFont(juce::Font { juce::FontOptions(9.0f, juce::Font::bold) });

    for (int part = 1; part <= 2; ++part)
    {
        const auto area = getFrequencyReadoutBounds(part);

        if (area.isEmpty())
            continue;

        const auto value = band.isRegion
                           ? (part == 1 ? band.lowFrequencyHz : band.highFrequencyHz)
                           : band.frequencyHz;
        graphics.setColour(juce::Colour(0xff111e27).withAlpha(0.86f));
        graphics.fillRoundedRectangle(area, 4.0f);
        graphics.setColour(juce::Colour(0xff29424e));
        graphics.drawRoundedRectangle(area, 4.0f, 1.0f);
        graphics.setColour(juce::Colour(0xffaac0ca));
        graphics.drawText(formatFrequency(value), area, juce::Justification::centred, false);
    }
}


void SpectrumDisplayComponent::drawLegend(juce::Graphics& graphics) const
{
    BandStates stateStorage {};
    const auto states = collectBandStates(stateStorage);
    juce::String regionNumbers;
    juce::String pointNumbers;

    for (std::size_t index = 0; index < states.size(); ++index)
    {
        const auto& band = states[index];

        if (! band.active)
            continue;

        auto& numbers = band.isRegion ? regionNumbers : pointNumbers;

        if (! numbers.isEmpty())
            numbers += " ";

        numbers += juce::String(static_cast<int>(index) + 1);
    }

    if (regionNumbers.isEmpty() && pointNumbers.isEmpty())
        return;

    const auto drawLine = [&graphics, this](const juce::String& numbers,
                                            const juce::String& label,
                                            float y)
    {
        auto x = static_cast<float>(getWidth()) - 158.0f;
        const auto width = 148.0f;
        const auto height = 11.0f;

        const auto numbersFont = juce::Font { juce::FontOptions(9.0f, juce::Font::bold) };
        graphics.setFont(numbersFont);
        const auto numbersWidth = juce::GlyphArrangement::getStringWidth(numbersFont, numbers);
        graphics.setColour(juce::Colour(0xff8593a5));
        graphics.drawText(numbers,
                          juce::Rectangle<float>(x, y, numbersWidth + 2.0f, height),
                          juce::Justification::centredLeft, false);

        graphics.setFont(juce::Font { juce::FontOptions(9.0f) });
        graphics.setColour(juce::Colour(0xff4d5a6b));
        graphics.drawText(label,
                          juce::Rectangle<float>(x + numbersWidth + 5.0f, y,
                                                width - numbersWidth - 5.0f, height),
                          juce::Justification::centredLeft, false);
    };

    auto lineY = 8.0f;

    if (! regionNumbers.isEmpty())
        drawLine(regionNumbers, "REGION BANDS · STRATA", lineY);

    if (! pointNumbers.isEmpty())
        drawLine(pointNumbers, "POINT EQ BANDS · LINES", lineY + 13.0f);
}

void SpectrumDisplayComponent::drawRubberBand(juce::Graphics& graphics) const
{
    if (! rubberBandActive || rubberBandBounds.isEmpty())
        return;

    graphics.setColour(juce::Colour(0xff35d6c1).withAlpha(0.08f));
    graphics.fillRect(rubberBandBounds);
    graphics.setColour(juce::Colour(0xff35d6c1).withAlpha(0.55f));
    graphics.drawRect(rubberBandBounds, 1.0f);
}
}
