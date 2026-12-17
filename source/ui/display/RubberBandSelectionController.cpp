#include "RubberBandSelectionController.h"

#include <algorithm>

namespace strata
{
void RubberBandSelectionController::begin(juce::Point<float> position,
                                          bool additiveSelection,
                                          BandInteractionController* interaction)
{
    active = true;
    additive = additiveSelection;
    start = position;
    bounds = juce::Rectangle<float>(position, position);

    if (! additive && interaction != nullptr)
        interaction->selectBand(-1);
}

void RubberBandSelectionController::update(juce::Point<float> position) noexcept
{
    if (! active)
        return;

    bounds = juce::Rectangle<float>::leftTopRightBottom(std::min(start.x, position.x),
                                                        std::min(start.y, position.y),
                                                        std::max(start.x, position.x),
                                                        std::max(start.y, position.y));
}

bool RubberBandSelectionController::commit(const std::vector<int>& intersectingBands,
                                           BandInteractionController* interaction)
{
    if (! active)
        return false;

    const auto wasClick = bounds.getWidth() < 4.0f && bounds.getHeight() < 4.0f;

    if (interaction != nullptr)
    {
        if (! wasClick)
        {
            if (! additive)
                interaction->selectBand(intersectingBands.empty() ? -1 : intersectingBands.front());

            for (const auto index : intersectingBands)
                if (! interaction->isBandSelected(index))
                    interaction->toggleBandSelection(index);
        }
        else if (! additive)
        {
            interaction->selectBand(-1);
        }
    }

    cancel();
    return true;
}

void RubberBandSelectionController::cancel() noexcept
{
    active = false;
    bounds = {};
}
}
