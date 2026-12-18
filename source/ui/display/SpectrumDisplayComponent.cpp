#include "SpectrumDisplayComponent.h"
#include "BandContextMenu.h"
#include "SpectrumDisplayGeometry.h"
#include "SpectrumDisplayRenderer.h"

namespace strata
{
SpectrumDisplayComponent::SpectrumDisplayComponent(SpectrumAnalyser& analyserToUse,
                                                   const BandVisualStateProvider& bandProviderToUse,
                                                   BandInteractionController* interactionControllerToUse)
    : SpectrumDisplayComponent(analyserToUse, analyserToUse, bandProviderToUse, interactionControllerToUse)
{
}

SpectrumDisplayComponent::SpectrumDisplayComponent(SpectrumAnalyser& preAnalyserToUse,
                                                   SpectrumAnalyser& postAnalyserToUse,
                                                   const BandVisualStateProvider& bandProviderToUse,
                                                   BandInteractionController* interactionControllerToUse)
    : preAnalyser(preAnalyserToUse),
      postAnalyser(postAnalyserToUse),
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

void SpectrumDisplayComponent::setPostEmphasisProvider(std::function<bool()> provider)
{
    postEmphasisProvider = std::move(provider);
}

float SpectrumDisplayComponent::frequencyToX(float frequencyHz, juce::Rectangle<float> bounds) noexcept
{
    return SpectrumDisplayGeometry::frequencyToX(frequencyHz, bounds,
                                                  minimumFrequencyHz, maximumFrequencyHz);
}

float SpectrumDisplayComponent::xToFrequency(float x, juce::Rectangle<float> bounds) noexcept
{
    return SpectrumDisplayGeometry::xToFrequency(x, bounds,
                                                  minimumFrequencyHz, maximumFrequencyHz);
}

float SpectrumDisplayComponent::decibelsToY(float decibels, juce::Rectangle<float> bounds) noexcept
{
    return SpectrumDisplayGeometry::decibelsToY(decibels, bounds, displayRangeDb);
}

float SpectrumDisplayComponent::yToDecibels(float y, juce::Rectangle<float> bounds) noexcept
{
    return SpectrumDisplayGeometry::yToDecibels(y, bounds, displayRangeDb);
}

juce::Rectangle<float> SpectrumDisplayComponent::getPlotBounds() const noexcept
{
    return SpectrumDisplayGeometry::plotBounds(getLocalBounds().toFloat());
}

juce::Rectangle<float> SpectrumDisplayComponent::blobBounds(const BandVisualState& band) const noexcept
{
    return SpectrumDisplayGeometry::bandBlobBounds(band, getPlotBounds(),
                                                    minimumFrequencyHz, maximumFrequencyHz,
                                                    displayRangeDb);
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
    return SpectrumDisplayGeometry::bellMagnitudeDb(
        frequencyHz, centreFrequencyHz, q, gainDb, sampleRate);
}

double SpectrumDisplayComponent::shapeMagnitudeDb(TPTShape shape,
                                                   double frequencyHz,
                                                   double centreFrequencyHz,
                                                   double q,
                                                   double gainDb,
                                                   double slopeDbPerOctave,
                                                   double sampleRate) noexcept
{
    return SpectrumDisplayGeometry::shapeMagnitudeDb(
        shape, frequencyHz, centreFrequencyHz, q, gainDb, slopeDbPerOctave, sampleRate);
}

juce::Colour SpectrumDisplayComponent::bandColour(int index) noexcept
{
    return SpectrumDisplayGeometry::bandColour(index);
}

void SpectrumDisplayComponent::paint(juce::Graphics& graphics)
{
    auto bounds = getPlotBounds();
    graphics.fillAll(juce::Colour(0xff131820));
    const auto postEmphasised = postEmphasisProvider == nullptr || postEmphasisProvider();
    SpectrumDisplayRenderer::drawPrePostSpectrum(graphics, bounds, preAnalyser, postAnalyser,
                                                 minimumFrequencyHz, maximumFrequencyHz,
                                                 postEmphasised);
    SpectrumDisplayRenderer::drawGrid(graphics, bounds,
                                      minimumFrequencyHz, maximumFrequencyHz, displayRangeDb);
    SpectrumDisplayRenderer::drawBands(graphics, bounds, bandProvider, interactionController,
                                       hoveredBand, minimumFrequencyHz, maximumFrequencyHz,
                                       displayRangeDb);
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

    if (rubberBandSelection.isActive())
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
    rubberBandSelection.begin(position, additive, interactionController);
    repaint();
}

void SpectrumDisplayComponent::updateRubberBandSelection(juce::Point<float> position)
{
    if (rubberBandSelection.isActive())
    {
        rubberBandSelection.update(position);
        repaint();
    }
}

void SpectrumDisplayComponent::endRubberBandSelection()
{
    if (! rubberBandSelection.isActive())
        return;

    const auto indices = bandsIntersecting(rubberBandSelection.getBounds());
    rubberBandSelection.commit(indices, interactionController);
    repaint();
}

void SpectrumDisplayComponent::mouseUp(const juce::MouseEvent&)
{
    if (interactionController != nullptr && rubberBandSelection.isActive())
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

    rubberBandSelection.cancel();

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
    if (key == juce::KeyPress::escapeKey && interactionController != nullptr
        && interactionController->getSelectedBand() >= 0)
    {
        interactionController->selectBand(-1);
        return true;
    }

    if (key.getTextCharacter() == '?')
    {
        if (onShortcutListRequested != nullptr)
            onShortcutListRequested();
        return true;
    }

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

    const auto screenPoint = getScreenPosition() + position.roundToInt();
    showBandContextMenu(bandProvider, interactionController, index, screenPoint);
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
    if (interactionController == nullptr)
        return false;

    return applyBandContextMenuResult(bandProvider, interactionController, index, result);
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
    frequencyEntry.begin(selected, part);
    numericEntry.setBounds(readout.expanded(2.0f, 3.0f).getSmallestIntegerContainer());
    numericEntry.setColour(juce::TextEditor::backgroundColourId, juce::Colour(0xff14232c));
    numericEntry.setColour(juce::TextEditor::textColourId, juce::Colour(0xffe8f1f4));
    numericEntry.setColour(juce::TextEditor::outlineColourId, juce::Colour(0xff35d6c1));

    numericEntry.setText(FrequencyEntryController::formatFrequencyHz(
                             frequencyEntry.initialFrequencyHz(band)), false);
    numericEntry.setVisible(true);
    numericEntry.grabKeyboardFocus();
    numericEntry.selectAll();
}

void SpectrumDisplayComponent::applyFrequencyEditor()
{
    if (interactionController == nullptr || frequencyEntry.getBandIndex() < 0)
        return;

    const auto band = bandProvider.getVisualBandState(frequencyEntry.getBandIndex());
    frequencyEntry.apply(band, numericEntry.getText(), *interactionController);
}

void SpectrumDisplayComponent::dismissFrequencyEditor(bool applyText)
{
    if (! numericEntry.isVisible())
        return;

    if (applyText)
        applyFrequencyEditor();

    numericEntry.setVisible(false);
    frequencyEntry.reset();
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
        graphics.drawText(FrequencyEntryController::formatFrequencyHz(value),
                          area, juce::Justification::centred, false);
    }
}


void SpectrumDisplayComponent::drawLegend(juce::Graphics& graphics) const
{
    juce::String regionNumbers;
    juce::String pointNumbers;

    for (int index = 0; index < bandProvider.getNumVisualBands(); ++index)
    {
        const auto band = bandProvider.getVisualBandState(index);

        if (! band.active)
            continue;

        auto& numbers = band.isRegion ? regionNumbers : pointNumbers;

        if (! numbers.isEmpty())
            numbers += " ";

        numbers += juce::String(index + 1);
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

    auto lineY = getPlotBounds().getY() + 42.0f;

    if (! regionNumbers.isEmpty())
        drawLine(regionNumbers, juce::String(juce::CharPointer_UTF8("REGION BANDS \xC2\xB7 STRATA")), lineY);

    if (! pointNumbers.isEmpty())
        drawLine(pointNumbers, juce::String(juce::CharPointer_UTF8("POINT EQ BANDS \xC2\xB7 LINES")), lineY + 13.0f);
}

void SpectrumDisplayComponent::drawRubberBand(juce::Graphics& graphics) const
{
    const auto bounds = rubberBandSelection.getBounds();

    if (! rubberBandSelection.isActive() || bounds.isEmpty())
        return;

    graphics.setColour(juce::Colour(0xff35d6c1).withAlpha(0.08f));
    graphics.fillRect(bounds);
    graphics.setColour(juce::Colour(0xff35d6c1).withAlpha(0.55f));
    graphics.drawRect(bounds, 1.0f);
}
}
