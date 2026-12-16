#include "BottomBarComponent.h"
#include "../StrataLookAndFeel.h"

namespace strata
{
BottomBarComponent::BottomBarComponent(WorkflowController& controllerToUse)
    : controller(controllerToUse)
{
    setLookAndFeel(&sharedStrataLookAndFeel());
    setOpaque(false);
    startTimerHz(15);

    modeSelector.addItem("Minimum Phase", 1);
    modeSelector.addItem("Linear Phase", 3);
    modeSelector.addItem("Dynamic Phase", 2);
    modeSelector.setItemEnabled(2, false);
    modeSelector.setTooltip("Dynamic Phase is not implemented in this build");
    modeSelector.setWantsKeyboardFocus(false);
    modeSelector.onChange = [this]
    {
        if (! updatingControls && modeSelector.getSelectedItemIndex() >= 0)
            controller.setProcessingMode(modeSelector.getSelectedItemIndex());
        refresh();
    };
    addAndMakeVisible(modeSelector);

    domainSelector.addItem("L/R", 1);
    domainSelector.addItem("M/S", 2);
    domainSelector.setTooltip("Processing domain");
    domainSelector.setWantsKeyboardFocus(false);
    domainSelector.onChange = [this]
    {
        if (! updatingControls)
            controller.setMidSideEncode(domainSelector.getSelectedItemIndex() == 1);
        refresh();
    };
    addAndMakeVisible(domainSelector);

    oversamplingLabel.setJustificationType(juce::Justification::centred);
    oversamplingLabel.setColour(juce::Label::textColourId, juce::Colour(0xff4d5a6b));
    oversamplingLabel.setFont(juce::Font { juce::FontOptions(9.0f, juce::Font::bold) });
    oversamplingLabel.setTooltip("Highest active per-band saturation oversampling factor");
    addAndMakeVisible(oversamplingLabel);

    setupSlider(inputGainSlider, -24.0, 24.0, " dB", "Input gain");
    setupSlider(outputGainSlider, -24.0, 24.0, " dB", "Output gain");
    setupSlider(wetSlider, 0.0, 100.0, " %", "Dry/wet mix");

    setupButton(analyserButton, "Spectrum analyser pre/post processing");
    setupButton(bypassButton, "Internal bypass");
    setupButton(gainMatchButton, "Match bypass loudness to the processed signal");

    analyserButton.onClick = [this]
    {
        controller.setAnalyserPost(! controller.isAnalyserPostEnabled());
        refresh();
    };
    bypassButton.onClick = [this]
    {
        controller.setBypassed(! controller.isBypassed());
        refresh();
    };
    gainMatchButton.onClick = [this]
    {
        controller.setGainMatchBypass(! controller.isGainMatchBypassEnabled());
        refresh();
    };

    for (auto* label : { &latencyLabel, &cpuLabel })
    {
        label->setJustificationType(juce::Justification::centredRight);
        label->setColour(juce::Label::textColourId, juce::Colour(0xff4d5a6b));
        label->setFont(juce::Font { juce::FontOptions(9.0f) });
        addAndMakeVisible(*label);
    }

    latencyLabel.setTooltip("Reported plugin latency");
    cpuLabel.setTooltip("Per-instance audio callback load");

    refresh();
}

void BottomBarComponent::setupSlider(juce::Slider& slider, double minimum, double maximum,
                                     const juce::String& suffix, const juce::String& tooltip)
{
    slider.setSliderStyle(juce::Slider::LinearHorizontal);
    slider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 36, 18);
    slider.setTextValueSuffix(suffix);
    slider.setRange(minimum, maximum, 0.01);
    slider.setDoubleClickReturnValue(true, suffix == " %" ? 100.0 : 0.0);
    slider.setWantsKeyboardFocus(true);
    slider.setTooltip(tooltip);
    slider.textFromValueFunction = [suffix](double value)
    {
        return juce::String(value, suffix == " %" ? 0 : 1);
    };
    slider.valueFromTextFunction = [](const juce::String& value)
    {
        return value.retainCharacters("0123456789+-.%").getDoubleValue();
    };
    slider.onDragStart = [this] { controller.beginGlobalGesture(); };
    slider.onDragEnd = [this] { controller.endGlobalGesture(); };
    addAndMakeVisible(slider);
}

void BottomBarComponent::setupButton(juce::TextButton& button, const juce::String& tooltip)
{
    button.setWantsKeyboardFocus(false);
    button.setTooltip(tooltip);
    button.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff1f2733));
    button.setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xff1d4a44));
    button.setColour(juce::TextButton::textColourOffId, juce::Colour(0xff8593a5));
    button.setColour(juce::TextButton::textColourOnId, juce::Colour(0xff8ff5e4));
    addAndMakeVisible(button);
}

void BottomBarComponent::timerCallback()
{
    updatePlaybackControls();
}

void BottomBarComponent::updatePlaybackControls()
{
    refresh();
}

void BottomBarComponent::refresh()
{
    updatingControls = true;

    if (! inputGainSlider.isMouseButtonDown())
        inputGainSlider.setValue(controller.getInputGainDb(), juce::dontSendNotification);
    if (! outputGainSlider.isMouseButtonDown())
        outputGainSlider.setValue(controller.getOutputGainDb(), juce::dontSendNotification);
    if (! wetSlider.isMouseButtonDown())
        wetSlider.setValue(controller.getDryWetPercent(), juce::dontSendNotification);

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
    wetSlider.onValueChange = [this]
    {
        if (! updatingControls)
            controller.setDryWetPercent(static_cast<float>(wetSlider.getValue()));
    };

    modeSelector.setSelectedItemIndex(juce::jlimit(0, 2, controller.getProcessingMode()),
                                      juce::dontSendNotification);
    domainSelector.setSelectedItemIndex(controller.isMidSideEncodeEnabled() ? 1 : 0,
                                        juce::dontSendNotification);

    analyserButton.setButtonText(controller.isAnalyserPostEnabled() ? "POST" : "PRE");
    analyserButton.setToggleState(controller.isAnalyserPostEnabled(), juce::dontSendNotification);
    bypassButton.setToggleState(controller.isBypassed(), juce::dontSendNotification);
    gainMatchButton.setToggleState(controller.isGainMatchBypassEnabled(), juce::dontSendNotification);

    oversamplingLabel.setText("OS " + juce::String(controller.getOversamplingFactor()) + "x",
                              juce::dontSendNotification);

    const auto latencySamples = controller.getLatencySampleCount();
    const auto sampleRate = controller.getSampleRateForReadouts();
    const auto latencyMs = sampleRate > 0.0 ? 1000.0 * static_cast<double>(latencySamples) / sampleRate : 0.0;
    latencyLabel.setText(juce::String(latencySamples) + " smp / "
                         + juce::String(latencyMs, 1) + " ms",
                         juce::dontSendNotification);
    cpuLabel.setText("CPU " + juce::String(controller.getCpuLoadPercentage(), 1) + "%",
                     juce::dontSendNotification);

    modeSelector.setItemEnabled(2, false);
    modeSelector.setTooltip(controller.getProcessingModeStatus()
                            + ": Dynamic Phase is not implemented in this build");

    updatingControls = false;
}

void BottomBarComponent::paint(juce::Graphics& graphics)
{
    const auto width = static_cast<float>(getWidth());
    const auto height = static_cast<float>(getHeight());
    juce::Path bottom;
    bottom.startNewSubPath(0.0f, 0.0f);
    bottom.lineTo(width, 0.0f);
    bottom.lineTo(width, height - 8.0f);
    bottom.cubicTo(width, height - 3.6f, width - 3.6f, height, width - 8.0f, height);
    bottom.lineTo(8.0f, height);
    bottom.cubicTo(3.6f, height, 0.0f, height - 3.6f, 0.0f, height - 8.0f);
    bottom.closeSubPath();

    graphics.setColour(juce::Colour(0xff11161d));
    graphics.fillPath(bottom);

    if (! dividerBounds.isEmpty())
    {
        graphics.setColour(juce::Colour(0xff3d4757));
        graphics.drawVerticalLine(dividerBounds.getX(),
                                  static_cast<float>(dividerBounds.getY()),
                                  static_cast<float>(dividerBounds.getBottom()));
    }
}

void BottomBarComponent::resized()
{
    auto row = getLocalBounds().reduced(8, 0).withY(8).withHeight(24);

    modeSelector.setBounds(row.removeFromLeft(150).reduced(1));
    oversamplingLabel.setBounds(row.removeFromLeft(46).reduced(1));
    inputGainSlider.setBounds(row.removeFromLeft(104).reduced(1));
    outputGainSlider.setBounds(row.removeFromLeft(104).reduced(1));
    wetSlider.setBounds(row.removeFromLeft(86).reduced(1));
    domainSelector.setBounds(row.removeFromLeft(70).reduced(1));
    analyserButton.setBounds(row.removeFromLeft(54).reduced(1));
    bypassButton.setBounds(row.removeFromLeft(44).reduced(1));
    gainMatchButton.setBounds(row.removeFromLeft(42).reduced(1));

    auto right = getLocalBounds().reduced(8, 0).withY(9).withHeight(22);
    cpuLabel.setBounds(right.removeFromRight(72));
    latencyLabel.setBounds(right.removeFromRight(126));
    dividerBounds = juce::Rectangle<int>(getWidth() / 2, 10, 1, 20);
}
}
