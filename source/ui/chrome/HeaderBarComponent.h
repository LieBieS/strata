#pragma once

#include "../../engine/WorkflowController.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>

namespace strata
{
class HeaderBarComponent final : public juce::Component
{
public:
    explicit HeaderBarComponent(WorkflowController& controllerToUse);

    void paint(juce::Graphics& graphics) override;
    void resized() override;
    void refresh();
    void applyOptionsMenuAction(int result);

    std::function<void()> onShortcutListRequested;

    juce::TextButton& presetControl() noexcept { return presetNameButton; }
    juce::TextButton& savePresetControl() noexcept { return presetsButton; }
    juce::TextButton& compareControl() noexcept { return compareAButton; }
    juce::TextButton& undoControl() noexcept { return undoButton; }
    juce::TextButton& redoControl() noexcept { return redoButton; }

    static constexpr int preferredHeight = 42;

private:
    void setupButton(juce::TextButton& button);
    void showPresetMenu(juce::Component* target);
    void showOptionsMenu();
    void saveAutomaticallyNamedPreset();

    WorkflowController& controller;
    juce::TextButton presetNameButton { "Presets" };
    juce::TextButton compareAButton { "A" };
    juce::TextButton compareBButton { "B" };
    juce::TextButton undoButton { juce::String(juce::CharPointer_UTF8("\xE2\x86\xB6")) };
    juce::TextButton redoButton { juce::String(juce::CharPointer_UTF8("\xE2\x86\xB7")) };
    juce::TextButton presetsButton { "presets" };
    juce::TextButton optionsButton { juce::String(juce::CharPointer_UTF8("\xE2\x9A\x99")) };
    juce::Rectangle<int> dividerBounds;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(HeaderBarComponent)
};
}
