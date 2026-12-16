#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>

namespace strata
{
class ShortcutOverlayComponent final : public juce::Component
{
public:
    ShortcutOverlayComponent();

    void paint(juce::Graphics& graphics) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent& event) override;
    bool keyPressed(const juce::KeyPress& key) override;

    void showOverlay();
    void hideOverlay();
    void toggleOverlay();

private:
    juce::Rectangle<int> panelBounds;
    juce::Rectangle<int> closeButtonBounds;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ShortcutOverlayComponent)
};
}
