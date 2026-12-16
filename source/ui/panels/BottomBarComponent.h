#pragma once

#include "../../engine/WorkflowController.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace strata
{
class BottomBarComponent final : public juce::Component
{
public:
    explicit BottomBarComponent(WorkflowController& controllerToUse);

    void paint(juce::Graphics& graphics) override;
    void resized() override;
    void refresh();

    juce::ComboBox& modeControl() noexcept { return modeSelector; }
    juce::Slider& inputGainControl() noexcept { return inputGainSlider; }
    juce::Slider& outputGainControl() noexcept { return outputGainSlider; }
    juce::Slider& dryWetControl() noexcept { return dryWetSlider; }
    juce::ComboBox& domainControl() noexcept { return domainSelector; }
    juce::TextButton& analyserControl() noexcept { return analyserButton; }
    juce::TextButton& bypassControl() noexcept { return bypassButton; }
    juce::TextButton& gainMatchControl() noexcept { return gainMatchButton; }
    juce::Label& latencyControl() noexcept { return latencyLabel; }
    juce::Label& cpuControl() noexcept { return cpuLabel; }
    juce::Label& oversamplingControl() noexcept { return oversamplingLabel; }

    static constexpr int preferredHeight = 48;

private:
    void setupGainSlider(juce::Slider& slider, const juce::String& suffix);
    void setupComboBox(juce::ComboBox& box);
    void setupButton(juce::TextButton& button);

    WorkflowController& controller;
    juce::ComboBox modeSelector;
    juce::Label oversamplingLabel;
    juce::Slider inputGainSlider;
    juce::Slider outputGainSlider;
    juce::Slider dryWetSlider;
    juce::ComboBox domainSelector;
    juce::TextButton analyserButton { "POST" };
    juce::TextButton bypassButton { "BYP" };
    juce::TextButton gainMatchButton { "GM" };
    juce::Label latencyLabel;
    juce::Label cpuLabel;
    bool updatingControls = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(BottomBarComponent)
};
}
