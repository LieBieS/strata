#pragma once

#include <JuceHeader.h>

#include "ui/display/SpectrumDisplayComponent.h"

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

    strata::SpectrumDisplayComponent spectrumDisplay;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(StrataAudioProcessorEditor)
};
