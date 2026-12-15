#include "PluginEditor.h"
#include "PluginProcessor.h"

StrataAudioProcessorEditor::StrataAudioProcessorEditor(StrataAudioProcessor& audioProcessor)
    : AudioProcessorEditor(&audioProcessor),
      spectrumDisplay(audioProcessor.getSpectrumAnalyser(), audioProcessor, &audioProcessor),
      controlStrip(audioProcessor, audioProcessor)
{
    addAndMakeVisible(spectrumDisplay);
    addAndMakeVisible(controlStrip);
    setSize(1180, 680);
    startTimerHz(30);
}

StrataAudioProcessorEditor::~StrataAudioProcessorEditor()
{
    stopTimer();
}

void StrataAudioProcessorEditor::paint(juce::Graphics& g)
{
    g.fillAll(juce::Colour(0xff0b1117));

    auto area = getLocalBounds();
    auto header = area.removeFromTop(54);
    area.removeFromBottom(170);

    g.setColour(juce::Colour(0xff16f0d8));
    g.setFont(juce::Font { juce::FontOptions(15.0f, juce::Font::bold) });
    g.drawText("STRATA", header.reduced(18, 0), juce::Justification::centredLeft);

    g.setColour(juce::Colour(0xff72838d));
    g.setFont(11.0f);
    g.drawText("presets", header.reduced(18, 0), juce::Justification::centredRight);

    g.setColour(juce::Colour(0xff53636d));
    g.drawText("Min Phase", getLocalBounds().removeFromBottom(34).reduced(18, 0),
               juce::Justification::centredLeft);
    g.drawText("latency 0 smp", getLocalBounds().removeFromBottom(34).reduced(18, 0),
               juce::Justification::centredRight);
}

void StrataAudioProcessorEditor::timerCallback()
{
    if (auto* processor = dynamic_cast<StrataAudioProcessor*>(getAudioProcessor()))
        processor->getSpectrumAnalyser().processFifo();

    spectrumDisplay.repaint();
    controlStrip.refresh();
}

void StrataAudioProcessorEditor::resized()
{
    auto area = getLocalBounds();
    area.removeFromTop(54);
    area.removeFromBottom(34);
    auto stripArea = area.removeFromBottom(strata::ControlStripComponent::preferredHeight);
    controlStrip.setBounds(stripArea.reduced(10, 4));
    spectrumDisplay.setBounds(area.reduced(10, 6));
}
