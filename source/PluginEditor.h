#pragma once

#include <JuceHeader.h>

#include "ui/display/SpectrumDisplayComponent.h"
#include "ui/panels/ControlStripComponent.h"
#include "ui/chrome/HeaderBarComponent.h"
#include "ui/chrome/BottomBarComponent.h"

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

    strata::HeaderBarComponent headerBar;
    strata::SpectrumDisplayComponent spectrumDisplay;
    strata::ControlStripComponent controlStrip;
    strata::BottomBarComponent bottomBar;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(StrataAudioProcessorEditor)
};
