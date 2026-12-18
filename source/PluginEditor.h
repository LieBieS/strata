#pragma once

#include <JuceHeader.h>

#include "ui/display/SpectrumDisplayComponent.h"
#include "ui/panels/BandControlPopupComponent.h"
#include "ui/chrome/HeaderBarComponent.h"
#include "ui/chrome/BottomBarComponent.h"
#include "ui/chrome/ShortcutOverlayComponent.h"

class StrataAudioProcessor;

class StrataAudioProcessorEditor final : public juce::AudioProcessorEditor,
                                           private juce::Timer
{
public:
    explicit StrataAudioProcessorEditor(StrataAudioProcessor&);
    ~StrataAudioProcessorEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void updateBandControlPopupVisibility();
    void toggleShortcutOverlay();

    strata::HeaderBarComponent headerBar;
    strata::SpectrumDisplayComponent spectrumDisplay;
    strata::BandControlPopupComponent bandControlPopup;
    strata::BottomBarComponent bottomBar;
    strata::ShortcutOverlayComponent shortcutOverlay;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(StrataAudioProcessorEditor)
};
