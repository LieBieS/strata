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
    addChildComponent(shortcutOverlay);

    headerBar.onShortcutListRequested = [this] { toggleShortcutOverlay(); };
    spectrumDisplay.onShortcutListRequested = [this] { toggleShortcutOverlay(); };

    setSize(1180, 730);
    startTimerHz(30);
}

StrataAudioProcessorEditor::~StrataAudioProcessorEditor()
{
    stopTimer();
}

void StrataAudioProcessorEditor::paint(juce::Graphics& g)
{
    g.fillAll(juce::Colour(0xff0f1217));

    juce::ColourGradient topBezel(juce::Colour(0xff0f1217), 0.0f, 0.0f,
                                  juce::Colour(0xff0d1014), 0.0f, 25.0f, false);
    g.setGradientFill(topBezel);
    g.fillRect(0, 0, getWidth(), 25);

    juce::ColourGradient bottomBezel(juce::Colour(0xff080a0c), 0.0f, 705.0f,
                                     juce::Colour(0xff0b0e11), 0.0f, 730.0f, false);
    g.setGradientFill(bottomBezel);
    g.fillRect(0, 705, getWidth(), 25);

    g.setColour(juce::Colour(0xff1d242e));
    g.drawHorizontalLine(67, 0.0f, static_cast<float>(getWidth()));
    g.drawHorizontalLine(543, 0.0f, static_cast<float>(getWidth()));
    g.drawHorizontalLine(664, 0.0f, static_cast<float>(getWidth()));
}

void StrataAudioProcessorEditor::toggleShortcutOverlay()
{
    shortcutOverlay.toggleOverlay();
}

void StrataAudioProcessorEditor::timerCallback()
{
    if (auto* audioProcessor = dynamic_cast<StrataAudioProcessor*>(getAudioProcessor()))
        audioProcessor->getSpectrumAnalyser().processFifo();

    spectrumDisplay.repaint();
    controlStrip.refresh();
    headerBar.refresh();
}

void StrataAudioProcessorEditor::resized()
{
    headerBar.setBounds(0, 25, getWidth(), 42);
    spectrumDisplay.setBounds(0, 67, getWidth(), 478);
    controlStrip.setBounds(0, 545, getWidth(), 120);
    bottomBar.setBounds(0, 665, getWidth(), 40);
    shortcutOverlay.setBounds(getLocalBounds());
}
