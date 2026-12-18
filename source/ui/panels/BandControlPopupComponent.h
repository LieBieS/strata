#pragma once

#include "ControlStripComponent.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace strata
{
class BandControlPopupComponent final : public juce::Component
{
public:
    BandControlPopupComponent(const BandVisualStateProvider& bandProviderToUse,
                              BandInteractionController& interactionControllerToUse);

    void paint(juce::Graphics& graphics) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress& key) override;
    void refresh();

    ControlStripComponent& controls() noexcept { return controlStrip; }

    static constexpr int preferredWidth = 980;
    static constexpr int preferredHeight = ControlStripComponent::preferredHeight + 12;

private:
    BandInteractionController& interactionController;
    ControlStripComponent controlStrip;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(BandControlPopupComponent)
};
}
