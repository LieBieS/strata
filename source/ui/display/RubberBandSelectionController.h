#pragma once

#include "BandInteractionController.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <vector>

namespace strata
{
class RubberBandSelectionController final
{
public:
    void begin(juce::Point<float> position,
               bool additive,
               BandInteractionController* interaction);
    void update(juce::Point<float> position) noexcept;
    bool commit(const std::vector<int>& intersectingBands,
                BandInteractionController* interaction);
    void cancel() noexcept;

    bool isActive() const noexcept { return active; }
    bool isAdditive() const noexcept { return additive; }
    juce::Rectangle<float> getBounds() const noexcept { return bounds; }

private:
    bool active = false;
    bool additive = false;
    juce::Point<float> start;
    juce::Rectangle<float> bounds;
};
}
