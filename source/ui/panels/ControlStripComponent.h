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
    void selectDynamicsMode(int mode);

    juce::Slider& frequencyControl() noexcept { return frequencySlider; }
    juce::Slider& gainControl() noexcept { return gainSlider; }
    juce::Slider& qControl() noexcept { return qSlider; }
    juce::Slider& slopeControl() noexcept { return slopeSlider; }
    juce::ComboBox& shapeControl() noexcept { return shapeSelector; }
    juce::TextButton& dynamicsModeButton(int index) { return dynamicsModeButtons[static_cast<std::size_t>(index)]; }
    int visibleDynamicsMode() const noexcept;
    juce::Slider& thresholdControl() noexcept { return thresholdSlider; }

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
    void applyDynamicsControl(const char* control, double value);
    void applySaturationModel(int model);
    void cycleOversamplingFactor();
    void applyLimiter(bool enabled);
    void setupDynamicsSlider(juce::Slider& slider, juce::Label& label, const juce::String& text,
                             double minimum, double maximum, double interval, double resetValue);
    int countSelectedBands() const;
    bool gainIsRelevant(TPTShape shape) const;
    bool slopeIsRelevant(TPTShape shape) const;
    void setControlVisible(juce::Component& component, bool visible);
    void setDynamicsModeVisual(int mode);

    const BandVisualStateProvider& bandProvider;
    BandInteractionController& interactionController;

    juce::Label identityLabel;
    juce::Label identityDetailLabel;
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
    std::array<juce::TextButton, 3> dynamicsModeButtons {
        juce::TextButton("OFF"), juce::TextButton("DYNEQ"), juce::TextButton("FULL")
    };
    juce::Label dynamicsModeLabel;
    juce::Slider thresholdSlider;
    juce::Slider ratioSlider;
    juce::Slider attackSlider;
    juce::Slider releaseSlider;
    juce::Slider kneeSlider;
    juce::Slider rangeSlider;
    juce::Label thresholdLabel;
    juce::Label ratioLabel;
    juce::Label attackLabel;
    juce::Label releaseLabel;
    juce::Label kneeLabel;
    juce::Label rangeLabel;
    juce::Label grLabel;
    juce::Label grValueLabel;
    juce::Label saturationLabel;
    std::array<juce::TextButton, 3> saturationModelButtons {
        juce::TextButton("Clean"), juce::TextButton("Tube"), juce::TextButton("Tape")
    };
    juce::Slider driveSlider;
    juce::Slider mixSlider;
    juce::Slider outputSlider;
    juce::Label driveLabel;
    juce::Label mixLabel;
    juce::Label outputLabel;
    juce::TextButton oversamplingButton { "2x" };
    juce::TextButton limiterButton { "LIM" };
    juce::ComboBox routingSelector;
    juce::ComboBox detectorSelector;
    juce::ComboBox lookaheadSelector;
    juce::Label routingLabel;
    juce::Label detectorLabel;
    juce::Label lookaheadLabel;
    juce::TextButton autoReleaseButton { "AUTO" };
    juce::Rectangle<int> grMeterBounds;
    std::array<juce::Rectangle<int>, 5> separatorBounds {};
    int separatorCount = 0;

    bool updatingControls = false;
    int layoutSignature = -1;
    AdjustmentKind gestureKind = AdjustmentKind::none;
    double gestureStartControlValue = 0.0;
    std::array<BandVisualState, 32> gestureStartStates {};
    std::uint32_t gestureBandMask = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ControlStripComponent)
};
}
