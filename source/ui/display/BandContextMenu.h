#pragma once

#include "BandInteractionController.h"
#include "BandVisualState.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace strata
{
// Builds and shows the complete band editing menu shared by the spectrum
// display and the control strip. All entries drive the real interaction
// controller; nothing is a placeholder.
void showBandContextMenu(const BandVisualStateProvider& bandProvider,
                         BandInteractionController* interactionController,
                         int bandIndex,
                         juce::Point<int> screenPosition);

// Applies a result id produced by showBandContextMenu. Returns true when the
// id was recognised.
bool applyBandContextMenuResult(const BandVisualStateProvider& bandProvider,
                                BandInteractionController* interactionController,
                                int bandIndex,
                                int result);
}
