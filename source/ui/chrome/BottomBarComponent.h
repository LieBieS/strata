#pragma once

#include "../../engine/WorkflowController.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace strata
{
class BottomBarComponent final : public juce::Component,
                                 private juce::Timer
{
public:
    explicit BottomBarComponent(WorkflowController& controllerToUse);

    void paint(juce::Graphics& graphics) override;
    void resized() override;
    void refresh();

    juce::ComboBox& modeControl() noexcept { return modeSelector; }
    juce::ComboBox& domainControl() noexcept { return domainSelector; }
    juce::Slider& inputGainControl() noexcept { return inputGainSlider; }
    juce::Slider& outputGainControl() noexcept { return outputGainSlider; }
    juce::Slider& dryWetControl() noexcept { return wetSlider; }
    juce::TextButton& analyserControl() noexcept { return analyserButton; }
    juce::TextButton& bypassControl() noexcept { return bypassButton; }
    juce::TextButton& gainMatchControl() noexcept { return gainMatchButton; }
    juce::Label& latencyControl() noexcept { return latencyLabel; }
    juce::Label& cpuControl() noexcept { return cpuLabel; }
    juce::Label& oversamplingControl() noexcept { return oversamplingLabel; }

    static constexpr int preferredHeight = 40;

private:
    void timerCallback() override;
    void updatePlaybackControls();
    void setupSlider(juce::Slider& slider, double minimum, double maximum,
                     const juce::String& suffix, const juce::String& tooltip);
    void setupButton(juce::TextButton& button, const juce::String& tooltip);

    WorkflowController& controller;

    juce::ComboBox modeSelector;
    juce::ComboBox domainSelector;
    juce::Label oversamplingLabel;
    juce::TextButton bypassButton { "BYP" };
    juce::TextButton gainMatchButton { "GM" };
    juce::TextButton analyserButton { "POST" };
    juce::Slider inputGainSlider;
    juce::Slider outputGainSlider;
    juce::Slider wetSlider;
    juce::Label latencyLabel;
    juce::Label cpuLabel;
    juce::Rectangle<int> dividerBounds;
    bool updatingControls = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(BottomBarComponent)
};
}
