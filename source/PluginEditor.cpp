#include "PluginEditor.h"
#include "PluginProcessor.h"

StrataAudioProcessorEditor::StrataAudioProcessorEditor(StrataAudioProcessor& audioProcessor)
    : AudioProcessorEditor(&audioProcessor)
{
    setSize(1180, 680);
}

void StrataAudioProcessorEditor::paint(juce::Graphics& g)
{
    g.fillAll(juce::Colour(0xff101418));
    g.setColour(juce::Colour(0xffd7dde5));
    g.setFont(24.0f);
    g.drawText("Strata", getLocalBounds().reduced(24), juce::Justification::topLeft);
}

void StrataAudioProcessorEditor::resized()
{
}
