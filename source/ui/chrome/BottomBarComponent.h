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

    juce::TextButton& minPhaseControl() noexcept { return minPhaseButton; }
    juce::TextButton& linearPhaseControl() noexcept { return linearPhaseButton; }
    juce::TextButton& stereoDomainControl() noexcept { return stereoDomainButton; }
    juce::TextButton& midSideDomainControl() noexcept { return midSideDomainButton; }
    juce::Slider& inputGainControl() noexcept { return inputGainSlider; }
    juce::Slider& outputGainControl() noexcept { return outputGainSlider; }
    juce::Slider& dryWetControl() noexcept { return wetSlider; }
    juce::Label& latencyControl() noexcept { return latencyLabel; }
    juce::Label& cpuControl() noexcept { return latencyLabel; }

    static constexpr int preferredHeight = 40;

private:
    void timerCallback() override;
    void updatePlaybackControls();
    void setupPillSlider(juce::Slider& slider, double minimum, double maximum,
                         const juce::String& suffix, const juce::String& tooltip);
    void setupButton(juce::TextButton& button, const juce::String& text,
                     const juce::String& tooltip);

    WorkflowController& controller;

    juce::TextButton minPhaseButton { "Min Phase" };
    juce::TextButton linearPhaseButton { "Linear Phase" };
    juce::TextButton stereoDomainButton { "L/R" };
    juce::TextButton midSideDomainButton { "M/S" };
    juce::Label inputLabel;
    juce::Label outputLabel;
    juce::Slider inputGainSlider;
    juce::Slider outputGainSlider;
    juce::Slider wetSlider;
    juce::Label latencyLabel;
    juce::Rectangle<int> dividerBounds;
    bool updatingControls = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(BottomBarComponent)
};
}
