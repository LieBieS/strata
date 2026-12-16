#pragma once

#include "../../engine/WorkflowController.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace strata
{
class HeaderBarComponent final : public juce::Component
{
public:
    explicit HeaderBarComponent(WorkflowController& controllerToUse);

    void paint(juce::Graphics& graphics) override;
    void resized() override;
    void refresh();

    juce::TextButton& presetControl() noexcept { return presetButton; }
    juce::TextButton& savePresetControl() noexcept { return savePresetButton; }
    juce::TextButton& compareControl() noexcept { return compareButton; }
    juce::TextButton& undoControl() noexcept { return undoButton; }
    juce::TextButton& redoControl() noexcept { return redoButton; }

    static constexpr int preferredHeight = 54;

private:
    void setupButton(juce::TextButton& button);
    void showPresetMenu();
    void saveAutomaticallyNamedPreset();

    WorkflowController& controller;
    juce::Label titleLabel;
    juce::TextButton presetButton { "Presets" };
    juce::TextButton savePresetButton { "Save" };
    juce::TextButton compareButton { "A" };
    juce::TextButton undoButton { "Undo" };
    juce::TextButton redoButton { "Redo" };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(HeaderBarComponent)
};
}
