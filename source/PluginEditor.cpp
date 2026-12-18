#include "PluginEditor.h"
#include "PluginProcessor.h"

StrataAudioProcessorEditor::StrataAudioProcessorEditor(StrataAudioProcessor& audioProcessor)
    : AudioProcessorEditor(&audioProcessor),
      headerBar(audioProcessor),
      spectrumDisplay(audioProcessor.getPreSpectrumAnalyser(), audioProcessor.getPostSpectrumAnalyser(),
                      audioProcessor, &audioProcessor),
      bandControlPopup(audioProcessor, audioProcessor),
      bottomBar(audioProcessor)
{
    addAndMakeVisible(headerBar);
    addAndMakeVisible(spectrumDisplay);
    addChildComponent(bandControlPopup);
    addAndMakeVisible(bottomBar);
    addChildComponent(shortcutOverlay);

    headerBar.onShortcutListRequested = [this] { toggleShortcutOverlay(); };
    spectrumDisplay.onShortcutListRequested = [this] { toggleShortcutOverlay(); };
    spectrumDisplay.setPostEmphasisProvider([&audioProcessor] { return audioProcessor.isAnalyserPostEnabled(); });

    setSize(1180, 730);
    updateBandControlPopupVisibility();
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
    g.drawHorizontalLine(664, 0.0f, static_cast<float>(getWidth()));
}

void StrataAudioProcessorEditor::toggleShortcutOverlay()
{
    shortcutOverlay.toggleOverlay();
}

void StrataAudioProcessorEditor::timerCallback()
{
    if (auto* audioProcessor = dynamic_cast<StrataAudioProcessor*>(getAudioProcessor()))
    {
        audioProcessor->getPreSpectrumAnalyser().processFifo();
        audioProcessor->getPostSpectrumAnalyser().processFifo();
    }

    updateBandControlPopupVisibility();
    spectrumDisplay.repaint();
    bandControlPopup.refresh();
    headerBar.refresh();
}

void StrataAudioProcessorEditor::updateBandControlPopupVisibility()
{
    auto shouldShow = false;

    if (auto* audioProcessor = dynamic_cast<StrataAudioProcessor*>(getAudioProcessor()))
    {
        const auto selected = audioProcessor->getSelectedBand();
        shouldShow = selected >= 0 && audioProcessor->getVisualBandState(selected).active;
    }

    if (bandControlPopup.isVisible() != shouldShow)
        bandControlPopup.setVisible(shouldShow);
}

void StrataAudioProcessorEditor::resized()
{
    headerBar.setBounds(0, 25, getWidth(), 42);
    spectrumDisplay.setBounds(0, 67, getWidth(), 598);
    const auto popupWidth = juce::jmin(strata::BandControlPopupComponent::preferredWidth,
                                  juce::jmax(320, getWidth() - 96));
    const auto popupHeight = strata::BandControlPopupComponent::preferredHeight;
    const auto popupX = getWidth() >= 1100 ? 48 : 12;
    bandControlPopup.setBounds(popupX, spectrumDisplay.getBottom() - popupHeight - 12,
                               popupWidth, popupHeight);
    bottomBar.setBounds(0, 665, getWidth(), 40);
    shortcutOverlay.setBounds(getLocalBounds());
}
