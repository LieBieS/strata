#include "PluginEditor.h"
#include "PluginProcessor.h"

StrataAudioProcessorEditor::StrataAudioProcessorEditor(StrataAudioProcessor& audioProcessor)
    : AudioProcessorEditor(&audioProcessor),
      headerBar(audioProcessor),
      spectrumDisplay(audioProcessor.getSpectrumAnalyser(), audioProcessor, &audioProcessor),
      controlStrip(audioProcessor, audioProcessor),
      bottomBar(audioProcessor)
{
    addAndMakeVisible(headerBar);
    addAndMakeVisible(spectrumDisplay);
    addAndMakeVisible(controlStrip);
    addAndMakeVisible(bottomBar);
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
}

void StrataAudioProcessorEditor::timerCallback()
{
    if (auto* processor = dynamic_cast<StrataAudioProcessor*>(getAudioProcessor()))
        processor->getSpectrumAnalyser().processFifo();

    spectrumDisplay.repaint();
    controlStrip.refresh();
    headerBar.refresh();
    bottomBar.refresh();
}

void StrataAudioProcessorEditor::resized()
{
    auto area = getLocalBounds();
    headerBar.setBounds(area.removeFromTop(strata::HeaderBarComponent::preferredHeight));
    bottomBar.setBounds(area.removeFromBottom(strata::BottomBarComponent::preferredHeight));
    auto stripArea = area.removeFromBottom(strata::ControlStripComponent::preferredHeight);
    controlStrip.setBounds(stripArea.reduced(10, 4));
    spectrumDisplay.setBounds(area.reduced(10, 6));
}
