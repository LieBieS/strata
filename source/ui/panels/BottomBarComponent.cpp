#include "BottomBarComponent.h"

namespace strata
{
namespace
{
const auto backgroundColour = juce::Colour(0xff0b1117);
const auto controlColour = juce::Colour(0xff14232c);
const auto outlineColour = juce::Colour(0xff2b3f4a);
const auto textColour = juce::Colour(0xffc4d2da);
const auto dimTextColour = juce::Colour(0xff687b85);
const auto accentColour = juce::Colour(0xff16f0d8);
}

BottomBarComponent::BottomBarComponent(WorkflowController& controllerToUse)
    : controller(controllerToUse)
{
    setupComboBox(modeSelector);
    modeSelector.addItem("Minimum Phase", 1);
    modeSelector.addItem("Linear Phase", 2);
    modeSelector.addItem("Dynamic Phase", 3);
    modeSelector.setItemEnabled(2, false);
    modeSelector.setTooltip("Dynamic Phase is not implemented in this build");
    modeSelector.onChange = [this]
    {
        if (! updatingControls && modeSelector.getSelectedItemIndex() >= 0)
            controller.setProcessingMode(modeSelector.getSelectedItemIndex());
    };

    oversamplingLabel.setText("OS 1x", juce::dontSendNotification);
    oversamplingLabel.setTooltip("Highest active per-band saturation oversampling factor");
    oversamplingLabel.setJustificationType(juce::Justification::centred);
    oversamplingLabel.setColour(juce::Label::textColourId, dimTextColour);
    oversamplingLabel.setFont(juce::Font { juce::FontOptions(10.0f, juce::Font::bold) });
    addAndMakeVisible(oversamplingLabel);

    setupGainSlider(inputGainSlider, " dB");
    setupGainSlider(outputGainSlider, " dB");
    setupGainSlider(dryWetSlider, " %");
    inputGainSlider.setRange(-24.0, 24.0, 0.1);
    outputGainSlider.setRange(-24.0, 24.0, 0.1);
    dryWetSlider.setRange(0.0, 100.0, 0.1);
    inputGainSlider.setDoubleClickReturnValue(true, 0.0);
    outputGainSlider.setDoubleClickReturnValue(true, 0.0);
    dryWetSlider.setDoubleClickReturnValue(true, 100.0);
    inputGainSlider.setTooltip("Input gain");
    outputGainSlider.setTooltip("Output gain");
    dryWetSlider.setTooltip("Dry/wet mix");

    inputGainSlider.onValueChange = [this]
    {
        if (! updatingControls)
            controller.setInputGainDb(static_cast<float>(inputGainSlider.getValue()));
    };
    outputGainSlider.onValueChange = [this]
    {
        if (! updatingControls)
            controller.setOutputGainDb(static_cast<float>(outputGainSlider.getValue()));
    };
    dryWetSlider.onValueChange = [this]
    {
        if (! updatingControls)
            controller.setDryWetPercent(static_cast<float>(dryWetSlider.getValue()));
    };

    for (auto* slider : { &inputGainSlider, &outputGainSlider, &dryWetSlider })
    {
        slider->onDragStart = [this] { controller.beginGlobalGesture(); };
        slider->onDragEnd = [this] { controller.endGlobalGesture(); };
    }

    setupComboBox(domainSelector);
    domainSelector.addItem("L/R", 1);
    domainSelector.addItem("M/S", 2);
    domainSelector.setTooltip("Processing domain");
    domainSelector.onChange = [this]
    {
        if (! updatingControls)
            controller.setMidSideEncode(domainSelector.getSelectedItemIndex() == 1);
    };

    setupButton(analyserButton);
    analyserButton.setTooltip("Spectrum analyser pre/post processing");
    analyserButton.onClick = [this]
    {
        controller.setAnalyserPost(! controller.isAnalyserPostEnabled());
        refresh();
    };

    setupButton(bypassButton);
    bypassButton.setTooltip("Internal bypass");
    bypassButton.onClick = [this]
    {
        controller.setBypassed(! controller.isBypassed());
        refresh();
    };

    setupButton(gainMatchButton);
    gainMatchButton.setTooltip("Match bypass loudness to the processed signal");
    gainMatchButton.onClick = [this]
    {
        controller.setGainMatchBypass(! controller.isGainMatchBypassEnabled());
        refresh();
    };

    for (auto* label : { &latencyLabel, &cpuLabel })
    {
        label->setJustificationType(juce::Justification::centred);
        label->setColour(juce::Label::textColourId, dimTextColour);
        label->setFont(juce::Font { juce::FontOptions(10.0f) });
        addAndMakeVisible(*label);
    }

    latencyLabel.setTooltip("Reported plugin latency");
    cpuLabel.setTooltip("Per-instance audio callback load");
    refresh();
}

void BottomBarComponent::setupGainSlider(juce::Slider& slider, const juce::String& suffix)
{
    slider.setSliderStyle(juce::Slider::LinearHorizontal);
    slider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 34, 18);
    slider.setTextValueSuffix(suffix);
    slider.setColour(juce::Slider::backgroundColourId, controlColour);
    slider.setColour(juce::Slider::trackColourId, accentColour.withAlpha(0.55f));
    slider.setColour(juce::Slider::thumbColourId, accentColour);
    slider.setColour(juce::Slider::textBoxTextColourId, textColour);
    slider.setColour(juce::Slider::textBoxBackgroundColourId, controlColour);
    slider.setColour(juce::Slider::textBoxOutlineColourId, outlineColour);
    addAndMakeVisible(slider);
}

void BottomBarComponent::setupComboBox(juce::ComboBox& box)
{
    box.setColour(juce::ComboBox::backgroundColourId, controlColour);
    box.setColour(juce::ComboBox::textColourId, textColour);
    box.setColour(juce::ComboBox::outlineColourId, outlineColour);
    box.setColour(juce::ComboBox::buttonColourId, controlColour);
    box.setColour(juce::ComboBox::arrowColourId, dimTextColour);
    addAndMakeVisible(box);
}

void BottomBarComponent::setupButton(juce::TextButton& button)
{
    button.setColour(juce::TextButton::buttonColourId, controlColour);
    button.setColour(juce::TextButton::buttonOnColourId, accentColour.withAlpha(0.35f));
    button.setColour(juce::TextButton::textColourOffId, textColour);
    button.setColour(juce::TextButton::textColourOnId, juce::Colours::white);
    addAndMakeVisible(button);
}

void BottomBarComponent::paint(juce::Graphics& graphics)
{
    graphics.fillAll(backgroundColour);
    graphics.setColour(outlineColour.withAlpha(0.65f));
    graphics.drawHorizontalLine(0, 0.0f, static_cast<float>(getWidth()));
    graphics.setColour(dimTextColour.withAlpha(0.7f));
    graphics.setFont(juce::Font { juce::FontOptions(8.0f, juce::Font::bold) });
    graphics.drawText("MODE", 8, 1, 96, 10, juce::Justification::centredLeft);
    graphics.drawText("IN", 182, 1, 80, 10, juce::Justification::centredLeft);
    graphics.drawText("OUT", 318, 1, 80, 10, juce::Justification::centredLeft);
    graphics.drawText("DRY/WET", 454, 1, 90, 10, juce::Justification::centredLeft);
}

void BottomBarComponent::resized()
{
    auto area = getLocalBounds().reduced(8, 0);
    area.removeFromTop(11);
    auto row = area.removeFromTop(30);

    modeSelector.setBounds(row.removeFromLeft(112).reduced(2));
    oversamplingLabel.setBounds(row.removeFromLeft(58).reduced(2));
    inputGainSlider.setBounds(row.removeFromLeft(128).reduced(2));
    outputGainSlider.setBounds(row.removeFromLeft(128).reduced(2));
    dryWetSlider.setBounds(row.removeFromLeft(110).reduced(2));
    domainSelector.setBounds(row.removeFromLeft(66).reduced(2));
    analyserButton.setBounds(row.removeFromLeft(62).reduced(2));
    bypassButton.setBounds(row.removeFromLeft(44).reduced(2));
    gainMatchButton.setBounds(row.removeFromLeft(42).reduced(2));
    latencyLabel.setBounds(row.removeFromLeft(126).reduced(2));
    cpuLabel.setBounds(row.removeFromLeft(62).reduced(2));
}

void BottomBarComponent::refresh()
{
    updatingControls = true;

    if (! inputGainSlider.isMouseButtonDown())
        inputGainSlider.setValue(controller.getInputGainDb(), juce::dontSendNotification);

    if (! outputGainSlider.isMouseButtonDown())
        outputGainSlider.setValue(controller.getOutputGainDb(), juce::dontSendNotification);

    if (! dryWetSlider.isMouseButtonDown())
        dryWetSlider.setValue(controller.getDryWetPercent(), juce::dontSendNotification);

    modeSelector.setSelectedItemIndex(juce::jlimit(0, 2, controller.getProcessingMode()), juce::dontSendNotification);
    domainSelector.setSelectedItemIndex(controller.isMidSideEncodeEnabled() ? 1 : 0, juce::dontSendNotification);
    analyserButton.setButtonText(controller.isAnalyserPostEnabled() ? "POST" : "PRE");
    analyserButton.setToggleState(controller.isAnalyserPostEnabled(), juce::dontSendNotification);
    bypassButton.setToggleState(controller.isBypassed(), juce::dontSendNotification);
    gainMatchButton.setToggleState(controller.isGainMatchBypassEnabled(), juce::dontSendNotification);
    oversamplingLabel.setText("OS " + juce::String(controller.getOversamplingFactor()) + "x", juce::dontSendNotification);

    const auto latencySamples = controller.getLatencySampleCount();
    const auto sampleRate = controller.getSampleRateForReadouts();
    const auto latencyMs = sampleRate > 0.0 ? 1000.0 * static_cast<double>(latencySamples) / sampleRate : 0.0;
    latencyLabel.setText(juce::String(latencySamples) + " smp / " + juce::String(latencyMs, 1) + " ms",
                         juce::dontSendNotification);
    cpuLabel.setText("CPU " + juce::String(controller.getCpuLoadPercentage(), 1) + "%",
                     juce::dontSendNotification);

    modeSelector.setItemEnabled(1, true);
    modeSelector.setItemEnabled(2, false);
    modeSelector.setTooltip(controller.getProcessingModeStatus()
                            + ": Dynamic Phase is not implemented in this build");
    updatingControls = false;
}
}
