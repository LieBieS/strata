#pragma once

#include "../display/BandContextMenu.h"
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
    void mouseDown(const juce::MouseEvent& event) override;

    juce::Slider& frequencyControl() noexcept { return frequencySlider; }
    juce::Slider& gainControl() noexcept { return gainSlider; }
    juce::Slider& qControl() noexcept { return qSlider; }
    juce::Slider& slopeControl() noexcept { return slopeSlider; }
    juce::ComboBox& shapeControl() noexcept { return shapeSelector; }
    juce::Slider& thresholdControl() noexcept { return thresholdSlider; }
    juce::Slider& ratioControl() noexcept { return ratioSlider; }
    juce::Slider& attackControl() noexcept { return attackSlider; }
    juce::Slider& releaseControl() noexcept { return releaseSlider; }
    juce::Slider& kneeControl() noexcept { return kneeSlider; }
    juce::Slider& rangeControl() noexcept { return rangeSlider; }
    juce::TextButton& saturationModelButton(int index) { return saturationModelButtons[static_cast<std::size_t>(index)]; }
    juce::TextButton& routeControl(int index) { return routeButtons[static_cast<std::size_t>(index)]; }
    juce::Slider& driveControl() noexcept { return driveSlider; }
    juce::Slider& outputControl() noexcept { return outputSlider; }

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
    void setupPill(juce::TextButton& button);
    void captureGesture(AdjustmentKind kind, double controlStartValue);
    void endGesture();
    void applyAdjustment(AdjustmentKind kind, double value);
    void applyShape(int shapeIndex);
    void applySlope(double slopeDbPerOctave);
    void applyDynamicsControl(const char* control, double value);
    void applySaturationModel(int model);
    void applyRoute(int routing);
    void showDynamicsModeMenu();
    void setupDynamicsSlider(juce::Slider& slider, juce::Label& label, const juce::String& text,
                             double minimum, double maximum, double interval, double resetValue);
    int countSelectedBands() const;
    std::array<juce::Component*, 38> adjustableControls();
    void clearSelectionDisplay(const std::array<juce::Component*, 38>& controls);
    void refreshIdentityAndMode(const BandVisualState& band, int primary, int selectedCount);
    void configureFrequencyAndQControls(const BandVisualState& band);
    void updateControlValues(const BandVisualState& band);
    void updateControlVisibility(const BandVisualState& band);
    void updateLayoutForBand(const BandVisualState& band);
    bool gainIsRelevant(TPTShape shape) const;
    bool slopeIsRelevant(TPTShape shape) const;
    void setControlVisible(juce::Component& component, bool visible);
    void placeKnob(juce::Slider& slider, juce::Label& label, int centreX);
    float widthScale() const noexcept { return static_cast<float>(getWidth()) / 1180.0f; }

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
    juce::Label staticLabel;
    juce::Label saturationLabel;
    std::array<juce::TextButton, 3> saturationModelButtons {
        juce::TextButton("Tube"), juce::TextButton("Tape"), juce::TextButton("Clean")
    };
    juce::Slider driveSlider;
    juce::Slider outputSlider;
    juce::Label driveLabel;
    juce::Label outputLabel;
    juce::Label routeLabel;
    std::array<juce::TextButton, 3> routeButtons {
        juce::TextButton("Mid"), juce::TextButton("St"), juce::TextButton("Side")
    };
    juce::Rectangle<int> grMeterBounds;
    std::array<juce::Rectangle<int>, 4> separatorBounds {};
    int separatorCount = 0;
    juce::String modeDetailText;

    bool updatingControls = false;
    int layoutSignature = -1;
    AdjustmentKind gestureKind = AdjustmentKind::none;
    double gestureStartControlValue = 0.0;
    std::array<BandVisualState, 32> gestureStartStates {};
    std::uint32_t gestureBandMask = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ControlStripComponent)
};
}
