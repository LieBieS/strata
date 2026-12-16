#include "BottomBarComponent.h"
#include "../StrataLookAndFeel.h"

namespace strata
{
namespace
{
juce::String decibelText(double value)
{
    if (std::abs(value) < 0.05)
        return "0.0 dB";

    auto text = juce::String(value, 1);

    if (text.endsWith(".0"))
        text = text.dropLastCharacters(2);

    return (value > 0.0 ? "+" : "") + text + " dB";
}

juce::String percentText(double value)
{
    if (std::abs(value - std::round(value)) < 0.05)
        return juce::String(static_cast<int>(std::round(value))) + "%";

    return juce::String(value, 1) + "%";
}
}

BottomBarComponent::BottomBarComponent(WorkflowController& controllerToUse)
    : controller(controllerToUse)
{
    setLookAndFeel(&sharedStrataLookAndFeel());
    setOpaque(false);
    startTimerHz(15);

    for (auto* button : { &minPhaseButton, &linearPhaseButton })
    {
        button->setClickingTogglesState(true);
        button->setRadioGroupId(7301);
        button->setWantsKeyboardFocus(false);
    }

    minPhaseButton.setTooltip("Minimum phase processing");
    linearPhaseButton.setTooltip("Linear phase processing");
    linearPhaseButton.onClick = [this]
    {
        if (! updatingControls && linearPhaseButton.getToggleState())
            controller.setProcessingMode(1);
        refresh();
    };
    minPhaseButton.onClick = [this]
    {
        if (! updatingControls && minPhaseButton.getToggleState())
            controller.setProcessingMode(0);
        refresh();
    };

    for (auto* button : { &stereoDomainButton, &midSideDomainButton })
    {
        button->setClickingTogglesState(true);
        button->setRadioGroupId(7302);
        button->setWantsKeyboardFocus(false);
    }

    stereoDomainButton.setTooltip("Stereo L/R processing domain");
    midSideDomainButton.setTooltip("Mid/side processing domain");
    stereoDomainButton.onClick = [this]
    {
        if (! updatingControls && stereoDomainButton.getToggleState())
            controller.setMidSideEncode(false);
        refresh();
    };
    midSideDomainButton.onClick = [this]
    {
        if (! updatingControls && midSideDomainButton.getToggleState())
            controller.setMidSideEncode(true);
        refresh();
    };

    setupButton(minPhaseButton, "Min Phase", "Minimum phase processing");
    setupButton(linearPhaseButton, "Linear Phase", "Linear phase processing");
    setupButton(stereoDomainButton, "L/R", "Stereo L/R processing domain");
    setupButton(midSideDomainButton, "M/S", "Mid/side processing domain");

    for (auto* label : { &inputLabel, &outputLabel })
    {
        label->setJustificationType(juce::Justification::centredRight);
        label->setColour(juce::Label::textColourId, juce::Colour(0xff718093));
        label->setFont(juce::Font { juce::FontOptions(11.0f) });
        addAndMakeVisible(*label);
    }

    inputLabel.setText("in", juce::dontSendNotification);
    outputLabel.setText("out", juce::dontSendNotification);
    inputLabel.setTooltip("Input gain");
    outputLabel.setTooltip("Output gain");

    setupPillSlider(inputGainSlider, -24.0, 24.0, " dB", "Input gain");
    setupPillSlider(outputGainSlider, -24.0, 24.0, " dB", "Output gain");
    setupPillSlider(wetSlider, 0.0, 100.0, " %", "Dry/wet mix");
    wetSlider.textFromValueFunction = [this](double)
    {
        return "dry/wet " + percentText(controller.getDryWetPercent());
    };

    latencyLabel.setJustificationType(juce::Justification::centredRight);
    latencyLabel.setColour(juce::Label::textColourId, juce::Colour(0xff4d5a6b));
    latencyLabel.setFont(juce::Font { juce::FontOptions(10.0f) });
    latencyLabel.setTooltip("Reported plugin latency and per-instance audio callback load");
    addAndMakeVisible(latencyLabel);

    refresh();
}

void BottomBarComponent::setupPillSlider(juce::Slider& slider, double minimum, double maximum,
                                         const juce::String& suffix, const juce::String& tooltip)
{
    slider.setSliderStyle(juce::Slider::LinearHorizontal);
    slider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    slider.setRange(minimum, maximum, 0.01);
    slider.setDoubleClickReturnValue(true, suffix == " %" ? 100.0 : 0.0);
    slider.setWantsKeyboardFocus(true);
    slider.setTooltip(tooltip);
    slider.textFromValueFunction = [suffix](double value)
    {
        if (suffix == " %")
            return percentText(value);

        return decibelText(value);
    };
    slider.valueFromTextFunction = [](const juce::String& value)
    {
        return value.retainCharacters("0123456789+-.%").getDoubleValue();
    };
    slider.onDragStart = [this] { controller.beginGlobalGesture(); };
    slider.onDragEnd = [this] { controller.endGlobalGesture(); };
    addAndMakeVisible(slider);
}

void BottomBarComponent::setupButton(juce::TextButton& button, const juce::String& text,
                                     const juce::String& tooltip)
{
    button.setButtonText(text);
    button.setWantsKeyboardFocus(false);
    button.setTooltip(tooltip);
    button.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff1a212c));
    button.setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xff1d4a44));
    button.setColour(juce::TextButton::textColourOffId, juce::Colour(0xff9fadc0));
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

    const auto mode = controller.getProcessingMode();
    minPhaseButton.setToggleState(mode == 0, juce::dontSendNotification);
    linearPhaseButton.setToggleState(mode == 1, juce::dontSendNotification);
    minPhaseButton.setTooltip(mode == 2 ? "Dynamic Phase: " + controller.getProcessingModeStatus()
                                      : "Minimum phase processing");
    linearPhaseButton.setEnabled(mode != 2);

    const auto midSide = controller.isMidSideEncodeEnabled();
    stereoDomainButton.setToggleState(! midSide, juce::dontSendNotification);
    midSideDomainButton.setToggleState(midSide, juce::dontSendNotification);

    const auto latencySamples = controller.getLatencySampleCount();
    latencyLabel.setText("latency " + juce::String(latencySamples) + " smp "
                         + juce::String(juce::CharPointer_UTF8("\xC2\xB7")) + " CPU "
                         + juce::String(juce::roundToInt(controller.getCpuLoadPercentage())) + "%",
                         juce::dontSendNotification);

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
        graphics.setFont(juce::Font { juce::FontOptions(11.0f) });
        graphics.drawText("|", dividerBounds.expanded(0, -2),
                          juce::Justification::centred, false);
    }
}

void BottomBarComponent::resized()
{
    const auto widthScale = static_cast<float>(getWidth()) / 1180.0f;
    const auto sx = [widthScale](float x) { return juce::roundToInt(x * widthScale); };
    const auto sw = [widthScale](float w) { return juce::roundToInt(w * widthScale); };

    const auto pillY = 10;
    const auto pillH = 21;

    minPhaseButton.setBounds(sx(16), pillY, sw(76), pillH);
    linearPhaseButton.setBounds(sx(102), pillY, sw(88), pillH);
    dividerBounds = juce::Rectangle<int>(sx(198), pillY, sw(10), pillH);
    stereoDomainButton.setBounds(sx(212), pillY, sw(42), pillH);
    midSideDomainButton.setBounds(sx(264), pillY, sw(43), pillH);

    latencyLabel.setBounds(getLocalBounds().removeFromRight(sw(150)).reduced(0, 14));

    inputLabel.setBounds(sx(536), pillY + 4, sw(24), 13);
    inputGainSlider.setBounds(sx(562), pillY, sw(56), pillH);
    outputLabel.setBounds(sx(632), pillY + 4, sw(26), 13);
    outputGainSlider.setBounds(sx(654), pillY, sw(61), pillH);
    wetSlider.setBounds(sx(725), pillY, sw(93), pillH);
}
}
