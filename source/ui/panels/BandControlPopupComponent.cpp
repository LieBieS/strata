#include "BandControlPopupComponent.h"

namespace strata
{
BandControlPopupComponent::BandControlPopupComponent(const BandVisualStateProvider& bandProviderToUse,
                                                     BandInteractionController& interactionControllerToUse)
    : interactionController(interactionControllerToUse),
      controlStrip(bandProviderToUse, interactionControllerToUse)
{
    setOpaque(false);
    setWantsKeyboardFocus(true);
    setTitle("Selected band controls");
    setDescription("Floating controls for the selected band. Press Escape to close.");
    addAndMakeVisible(controlStrip);
}

void BandControlPopupComponent::paint(juce::Graphics& graphics)
{
    auto bounds = getLocalBounds().toFloat();
    graphics.setColour(juce::Colour(0x73000000));
    graphics.fillRoundedRectangle(bounds.translated(2.0f, 3.0f), 10.0f);
    graphics.setColour(juce::Colour(0xf6121821));
    graphics.fillRoundedRectangle(bounds.reduced(1.0f), 10.0f);
    graphics.setColour(juce::Colour(0x6635d6c1));
    graphics.drawRoundedRectangle(bounds.reduced(1.5f), 10.0f, 1.0f);
    graphics.setColour(juce::Colour(0x30273342));
    graphics.drawRoundedRectangle(bounds.reduced(3.5f), 8.0f, 1.0f);
}

void BandControlPopupComponent::resized()
{
    controlStrip.setBounds(getLocalBounds().reduced(6));
}

bool BandControlPopupComponent::keyPressed(const juce::KeyPress& key)
{
    if (key != juce::KeyPress::escapeKey)
        return false;

    interactionController.selectBand(-1);
    setVisible(false);
    return true;
}

void BandControlPopupComponent::refresh()
{
    controlStrip.refresh();
}
}
