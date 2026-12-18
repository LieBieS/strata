#include "ShortcutOverlayComponent.h"

namespace strata
{
namespace
{
struct ShortcutRow
{
    const char* keys;
    const char* action;
};

void drawSection(juce::Graphics& graphics,
                 const juce::String& title,
                 std::initializer_list<ShortcutRow> rows,
                 juce::Rectangle<int> area,
                 int& y)
{
    graphics.setColour(juce::Colour(0xff16f0d8));
    graphics.setFont(juce::Font { juce::FontOptions(11.0f, juce::Font::bold) });
    graphics.drawText(title, area.getX(), y, area.getWidth(), 14, juce::Justification::left, false);
    y += 18;

    for (const auto& row : rows)
    {
        graphics.setColour(juce::Colour(0xff8ff5e4));
        graphics.setFont(juce::Font { juce::FontOptions(11.0f, juce::Font::bold) });
        graphics.drawText(row.keys, area.getX(), y, 174, 14, juce::Justification::left, false);

        graphics.setColour(juce::Colour(0xffb7c3d2));
        graphics.setFont(juce::Font { juce::FontOptions(11.0f) });
        graphics.drawText(row.action, area.getX() + 184, y, area.getWidth() - 184, 14,
                          juce::Justification::left, false);
        y += 16;
    }

    y += 6;
}
}

ShortcutOverlayComponent::ShortcutOverlayComponent()
{
    setWantsKeyboardFocus(true);
    setInterceptsMouseClicks(true, true);
}

void ShortcutOverlayComponent::paint(juce::Graphics& graphics)
{
    graphics.fillAll(juce::Colour(0xba05070a));

    if (panelBounds.isEmpty())
        return;

    graphics.setColour(juce::Colour(0xff141a23));
    graphics.fillRoundedRectangle(panelBounds.toFloat(), 8.0f);
    graphics.setColour(juce::Colour(0xff2f3948));
    graphics.drawRoundedRectangle(panelBounds.toFloat().reduced(0.5f), 8.0f, 1.0f);

    auto content = panelBounds.reduced(28, 22);
    graphics.setColour(juce::Colour(0xffe4edf7));
    graphics.setFont(juce::Font { juce::FontOptions(17.0f, juce::Font::bold) });
    graphics.drawText("Shortcuts and gestures", content.getX(), content.getY(),
                      content.getWidth() - 40, 23, juce::Justification::left, false);

    graphics.setColour(juce::Colour(0xff8593a5));
    graphics.setFont(juce::Font { juce::FontOptions(11.0f) });
    graphics.drawText("Every display action is also available from a context menu or the selected-band popup.",
                      content.getX(), content.getY() + 27, content.getWidth(), 16,
                      juce::Justification::left, false);

    graphics.setColour(juce::Colour(0xff8ff5e4));
    graphics.setFont(juce::Font { juce::FontOptions(13.0f, juce::Font::bold) });
    graphics.drawText("x", closeButtonBounds, juce::Justification::centred, false);

    auto y = content.getY() + 56;
    drawSection(graphics, "CREATE", {
        { "Double-click", "Create a point EQ band at that frequency" },
        { "Alt+double-click", "Create a region dynamics band" },
        { "Double-click+drag", "Create a band and set gain in one movement" }
    }, content, y);

    drawSection(graphics, "SELECT", {
        { "Click blob", "Select one band" },
        { "Shift+click blob", "Add or remove one band from the selection" },
        { "Drag empty display", "Rubber-band select every intersecting band" },
        { "Shift+drag empty display", "Add rubber-band selection to the current selection" },
        { "Click empty display", "Clear the selection" }
    }, content, y);

    drawSection(graphics, "EDIT", {
        { "Drag blob", "Move frequency horizontally and gain vertically" },
        { "Shift+drag", "Fine adjustment" },
        { "Wheel over blob", "Change Q or bandwidth" },
        { "Shift+wheel", "Fine Q or bandwidth adjustment" },
        { "Alt+wheel", "Change dynamic range" },
        { "Alt+Shift+wheel", "Fine dynamic-range adjustment" },
        { "Ctrl+wheel", "Change filter slope" },
        { "Drag dashed edge", "Move a region crossover edge" },
        { "Click frequency readout", "Type an exact centre or edge frequency" },
        { "Return", "Apply typed frequency" },
        { "Right-click blob", "Open shape, dynamics, routing and saturation menu" }
    }, content, y);

    drawSection(graphics, "BAND STATE", {
        { "S", "Solo the hovered or selected band" },
        { "M", "Mute the hovered or selected band" },
        { "B", "Bypass the hovered or selected band" },
        { "Delete/Backspace", "Delete every selected band" }
    }, content, y);

    drawSection(graphics, "HELP", {
        { "?", "Show or hide this shortcut list" },
        { "Escape", "Close this list, numeric entry or band popup" }
    }, content, y);
}

void ShortcutOverlayComponent::resized()
{
    const auto panelWidth = juce::jmin(760, getWidth() - 60);
    const auto panelHeight = juce::jmin(640, getHeight() - 36);
    panelBounds = juce::Rectangle<int>((getWidth() - panelWidth) / 2,
                                       (getHeight() - panelHeight) / 2,
                                       panelWidth, panelHeight);
    auto headerArea = panelBounds;
    closeButtonBounds = headerArea.removeFromTop(52).removeFromRight(48).reduced(12, 10);
}

void ShortcutOverlayComponent::mouseDown(const juce::MouseEvent& event)
{
    if (closeButtonBounds.contains(event.getPosition()) || ! panelBounds.contains(event.getPosition()))
        hideOverlay();
}

bool ShortcutOverlayComponent::keyPressed(const juce::KeyPress& key)
{
    if (key == juce::KeyPress::escapeKey || key.getTextCharacter() == '?')
    {
        hideOverlay();
        return true;
    }

    return false;
}

void ShortcutOverlayComponent::showOverlay()
{
    setVisible(true);
    toFront(true);
    grabKeyboardFocus();
    repaint();
}

void ShortcutOverlayComponent::hideOverlay()
{
    setVisible(false);
}

void ShortcutOverlayComponent::toggleOverlay()
{
    if (isVisible())
        hideOverlay();
    else
        showOverlay();
}
}
