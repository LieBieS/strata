#pragma once

#include <JuceHeader.h>

class StrataAudioProcessor;

class StrataAudioProcessorEditor final : public juce::AudioProcessorEditor
{
public:
    explicit StrataAudioProcessorEditor(StrataAudioProcessor&);
    ~StrataAudioProcessorEditor() override = default;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(StrataAudioProcessorEditor)
};
