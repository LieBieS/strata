#pragma once

#include "../display/BandInteractionController.h"
#include "../display/BandVisualState.h"
#include "../display/SpectrumDisplayComponent.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>

namespace strata
{
class ControlStripComponent final : public juce::Component
{
public:
    ControlStripComponent(const BandVisualStateProvider& bandProviderToUse,
                          BandInteractionController& interactionControllerToUse);

    void paint(juce::Graphics& graphics) override;
    void resized() override;
    void refresh();

    juce::Slider& frequencyControl() noexcept { return frequencySlider; }
    juce::Slider& gainControl() noexcept { return gainSlider; }
    juce::Slider& qControl() noexcept { return qSlider; }
    juce::Slider& slopeControl() noexcept { return slopeSlider; }
    juce::ComboBox& shapeControl() noexcept { return shapeSelector; }

    static constexpr int preferredHeight = 120;

private:
    enum class AdjustmentKind
    {
        none,
        frequency,
        gain,
        q
    };

    void setupSlider(juce::Slider& slider, juce::Label& label, const juce::String& text);
    void captureGesture(AdjustmentKind kind, double controlStartValue);
    void endGesture();
    void applyAdjustment(AdjustmentKind kind, double value);
    void applyShape(int shapeIndex);
    void applySlope(double slopeDbPerOctave);
    int countSelectedBands() const;
    bool gainIsRelevant(TPTShape shape) const;
    bool slopeIsRelevant(TPTShape shape) const;

    const BandVisualStateProvider& bandProvider;
    BandInteractionController& interactionController;

    juce::Label identityLabel;
    juce::ComboBox shapeSelector;
    juce::Label shapeLabel;
    juce::Slider frequencySlider;
    juce::Slider gainSlider;
    juce::Slider qSlider;
    juce::Slider slopeSlider;
    juce::Label frequencyLabel;
    juce::Label gainLabel;
    juce::Label qLabel;
    juce::Label slopeLabel;

    bool updatingControls = false;
    AdjustmentKind gestureKind = AdjustmentKind::none;
    double gestureStartControlValue = 0.0;
    std::array<BandVisualState, 32> gestureStartStates {};
    std::uint32_t gestureBandMask = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ControlStripComponent)
};
}
