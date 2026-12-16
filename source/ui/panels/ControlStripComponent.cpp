#include "ControlStripComponent.h"
#include "../StrataLookAndFeel.h"

namespace strata
{
namespace
{
constexpr std::array<const char*, 8> shapeNames {
    "Bell", "Low Shelf", "High Shelf", "Low Cut", "High Cut", "Notch", "Tilt", "Band Pass"
};

juce::String shapeName(TPTShape shape)
{
    const auto index = std::clamp(static_cast<int>(shape), 0, static_cast<int>(shapeNames.size()) - 1);
    return shapeNames[static_cast<std::size_t>(index)];
}

juce::String frequencyText(double value)
{
    if (value >= 1000.0)
        return juce::String(value / 1000.0, 2) + " kHz";

    return juce::String(value, 1) + " Hz";
}

juce::String decibelText(double value)
{
    return juce::String(value, 1) + " dB";
}
}

ControlStripComponent::ControlStripComponent(const BandVisualStateProvider& bandProviderToUse,
                                             BandInteractionController& interactionControllerToUse)
    : bandProvider(bandProviderToUse),
      interactionController(interactionControllerToUse)
{
    setLookAndFeel(&sharedStrataLookAndFeel());
    addAndMakeVisible(identityLabel);
    addAndMakeVisible(identityDetailLabel);
    identityLabel.setColour(juce::Label::textColourId, juce::Colour(0xffdde8f2));
    identityLabel.setFont(juce::Font { juce::FontOptions(10.5f, juce::Font::bold) });
    identityDetailLabel.setColour(juce::Label::textColourId, juce::Colour(0xff5d6b7d));
    identityDetailLabel.setFont(juce::Font { juce::FontOptions(8.5f) });

    addAndMakeVisible(shapeSelector);
    addAndMakeVisible(shapeLabel);
    shapeLabel.setText("SHAPE", juce::dontSendNotification);

    for (std::size_t index = 0; index < shapeNames.size(); ++index)
        shapeSelector.addItem(shapeNames[index], static_cast<int>(index) + 1);

    shapeSelector.setColour(juce::ComboBox::backgroundColourId, juce::Colour(0xff14232c));
    shapeSelector.setColour(juce::ComboBox::textColourId, juce::Colour(0xffc4d2da));
    shapeSelector.setColour(juce::ComboBox::outlineColourId, juce::Colour(0xff2b3f4a));
    shapeSelector.setColour(juce::ComboBox::buttonColourId, juce::Colour(0xff14232c));
    shapeSelector.setColour(juce::ComboBox::arrowColourId, juce::Colour(0xff8fa5af));
    shapeLabel.setJustificationType(juce::Justification::centred);
    shapeLabel.setColour(juce::Label::textColourId, juce::Colour(0xff687b85));
    shapeLabel.setFont(juce::Font { juce::FontOptions(8.5f, juce::Font::bold) });
    shapeSelector.onChange = [this] { applyShape(shapeSelector.getSelectedItemIndex()); };
    shapeSelector.setTitle("Band shape");


    setupSlider(frequencySlider, frequencyLabel, "FREQ");
    setupSlider(gainSlider, gainLabel, "GAIN");
    setupSlider(qSlider, qLabel, "Q");
    setupSlider(slopeSlider, slopeLabel, "SLOPE");
    addAndMakeVisible(dynamicsModeLabel);
    dynamicsModeLabel.setText("MODE", juce::dontSendNotification);
    dynamicsModeLabel.setJustificationType(juce::Justification::centred);
    dynamicsModeLabel.setColour(juce::Label::textColourId, juce::Colour(0xff687b85));
    dynamicsModeLabel.setFont(juce::Font { juce::FontOptions(8.5f, juce::Font::bold) });

    for (int mode = 0; mode < static_cast<int>(dynamicsModeButtons.size()); ++mode)
    {
        auto& button = dynamicsModeButtons[static_cast<std::size_t>(mode)];
        addAndMakeVisible(button);
        button.setClickingTogglesState(true);
        button.setRadioGroupId(4301);
        button.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff1f2733));
        button.setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xff1d4a44));
        button.setColour(juce::TextButton::textColourOffId, juce::Colour(0xff9fadc0));
        button.setColour(juce::TextButton::textColourOnId, juce::Colour(0xff8ff5e4));
        button.setTitle(button.getButtonText() + " dynamics mode");
        button.onClick = [this, mode]
        {
            if (dynamicsModeButtons[static_cast<std::size_t>(mode)].getToggleState())
                selectDynamicsMode(mode);
        };
    }
    for (auto* combo : { &routingSelector, &detectorSelector, &lookaheadSelector })
    {
        addAndMakeVisible(*combo);
        combo->setColour(juce::ComboBox::backgroundColourId, juce::Colour(0xff14232c));
        combo->setColour(juce::ComboBox::textColourId, juce::Colour(0xffc4d2da));
        combo->setColour(juce::ComboBox::outlineColourId, juce::Colour(0xff2b3f4a));
    }

    for (auto* label : { &routingLabel, &detectorLabel, &lookaheadLabel })
    {
        addAndMakeVisible(*label);
        label->setJustificationType(juce::Justification::centred);
        label->setColour(juce::Label::textColourId, juce::Colour(0xff687b85));
        label->setFont(juce::Font { juce::FontOptions(8.5f, juce::Font::bold) });
    }

    routingLabel.setText("ROUTE", juce::dontSendNotification);
    detectorLabel.setText("DETECT", juce::dontSendNotification);
    lookaheadLabel.setText("LOOKAHEAD", juce::dontSendNotification);
    routingSelector.setTitle("Band routing");
    detectorSelector.setTitle("Dynamics detector");
    lookaheadSelector.setTitle("Dynamics lookahead");

    routingSelector.addItemList({ "Stereo", "Mid", "Side", "Left", "Right" }, 1);
    detectorSelector.addItemList({ "Peak", "RMS" }, 1);
    lookaheadSelector.addItemList({ "0 ms", "1 ms", "5 ms", "10 ms", "20 ms" }, 1);
    routingSelector.onChange = [this] { applyDynamicsControl("Routing", routingSelector.getSelectedItemIndex()); };
    detectorSelector.onChange = [this] { applyDynamicsControl("Detector", detectorSelector.getSelectedItemIndex()); };
    lookaheadSelector.onChange = [this] { applyDynamicsControl("Lookahead", lookaheadSelector.getSelectedItemIndex()); };
    addAndMakeVisible(autoReleaseButton);
    autoReleaseButton.setClickingTogglesState(true);
    autoReleaseButton.onClick = [this] { applyDynamicsControl("AutoRelease", autoReleaseButton.getToggleState() ? 1.0 : 0.0); };
    autoReleaseButton.setTitle("Automatic release");
    setupDynamicsSlider(thresholdSlider, thresholdLabel, "THRESH", -60.0, 0.0, 0.1, -24.0);
    setupDynamicsSlider(ratioSlider, ratioLabel, "RATIO", 0.25, 20.0, 0.01, 4.0);
    setupDynamicsSlider(attackSlider, attackLabel, "ATTACK", 0.1, 100.0, 0.1, 10.0);
    setupDynamicsSlider(releaseSlider, releaseLabel, "RELEASE", 10.0, 2000.0, 1.0, 100.0);
    setupDynamicsSlider(kneeSlider, kneeLabel, "KNEE", 0.0, 24.0, 0.1, 6.0);
    setupDynamicsSlider(rangeSlider, rangeLabel, "RANGE", 0.0, 60.0, 0.1, 60.0);

    thresholdSlider.textFromValueFunction = [](double value) { return juce::String(value, 1) + " dB"; };
    kneeSlider.textFromValueFunction = [](double value) { return juce::String(value, 1) + " dB"; };
    rangeSlider.textFromValueFunction = [](double value) { return juce::String(value, 1) + " dB"; };
    ratioSlider.textFromValueFunction = [](double value) { return juce::String(value, 2) + ":1"; };
    attackSlider.textFromValueFunction = [](double value) { return juce::String(value, value < 10.0 ? 1 : 0) + " ms"; };
    releaseSlider.textFromValueFunction = [](double value) { return juce::String(value, value < 100.0 ? 1 : 0) + " ms"; };

    addAndMakeVisible(grLabel);
    grLabel.setText("GR", juce::dontSendNotification);
    grLabel.setJustificationType(juce::Justification::centred);
    grLabel.setColour(juce::Label::textColourId, juce::Colour(0xff687b85));
    grLabel.setFont(juce::Font { juce::FontOptions(8.5f, juce::Font::bold) });
    addAndMakeVisible(grValueLabel);
    grValueLabel.setJustificationType(juce::Justification::centred);
    grValueLabel.setColour(juce::Label::textColourId, juce::Colour(0xff8ff5e4));
    grValueLabel.setFont(juce::Font { juce::FontOptions(8.0f, juce::Font::bold) });

    addAndMakeVisible(saturationLabel);
    saturationLabel.setText("SATURATE", juce::dontSendNotification);
    saturationLabel.setJustificationType(juce::Justification::centredLeft);
    saturationLabel.setColour(juce::Label::textColourId, juce::Colour(0xff687b85));
    saturationLabel.setFont(juce::Font { juce::FontOptions(8.5f, juce::Font::bold) });

    for (int model = 0; model < static_cast<int>(saturationModelButtons.size()); ++model)
    {
        auto& button = saturationModelButtons[static_cast<std::size_t>(model)];
        addAndMakeVisible(button);
        button.setClickingTogglesState(true);
        button.setRadioGroupId(4302);
        button.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff1f2733));
        button.setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xff1d4a44));
        button.setColour(juce::TextButton::textColourOffId, juce::Colour(0xff9fadc0));
        button.setColour(juce::TextButton::textColourOnId, juce::Colour(0xff8ff5e4));
        button.setTitle(button.getButtonText() + " saturation model");
        button.onClick = [this, model]
        {
            if (! updatingControls)
                applySaturationModel(model);
        };
    }

    setupDynamicsSlider(driveSlider, driveLabel, "DRIVE", 0.0, 24.0, 0.1, 0.0);
    setupDynamicsSlider(mixSlider, mixLabel, "MIX", 0.0, 100.0, 0.1, 100.0);
    setupDynamicsSlider(outputSlider, outputLabel, "OUT", -24.0, 24.0, 0.01, 0.0);
    driveSlider.textFromValueFunction = [](double value) { return juce::String(value, 1) + " dB"; };
    mixSlider.textFromValueFunction = [](double value) { return juce::String(value, 0) + "%"; };
    outputSlider.textFromValueFunction = decibelText;
    driveSlider.onValueChange = [this] { applyDynamicsControl("SaturationDrive", driveSlider.getValue()); };
    mixSlider.onValueChange = [this] { applyDynamicsControl("SaturationMix", mixSlider.getValue()); };
    outputSlider.onValueChange = [this] { applyDynamicsControl("OutputGain", outputSlider.getValue()); };

    addAndMakeVisible(oversamplingButton);
    oversamplingButton.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff1f2733));
    oversamplingButton.setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xff1d4a44));
    oversamplingButton.setColour(juce::TextButton::textColourOffId, juce::Colour(0xff9fadc0));
    oversamplingButton.setColour(juce::TextButton::textColourOnId, juce::Colour(0xff8ff5e4));
    oversamplingButton.setTitle("Saturation oversampling factor. Click to cycle 2x/4x/8x.");
    oversamplingButton.onClick = [this] { if (! updatingControls) cycleOversamplingFactor(); };

    addAndMakeVisible(limiterButton);
    limiterButton.setClickingTogglesState(true);
    limiterButton.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff1f2733));
    limiterButton.setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xff1d4a44));
    limiterButton.setColour(juce::TextButton::textColourOffId, juce::Colour(0xff9fadc0));
    limiterButton.setColour(juce::TextButton::textColourOnId, juce::Colour(0xff8ff5e4));
    limiterButton.setTitle("Output limiter");
    limiterButton.onClick = [this] { if (! updatingControls) applyLimiter(limiterButton.getToggleState()); };

    auto frequencyRange = juce::NormalisableRange<double>(20.0, 20000.0);
    frequencyRange.setSkewForCentre(1000.0);
    frequencySlider.setNormalisableRange(frequencyRange);
    frequencySlider.setDoubleClickReturnValue(true, 1000.0);
    frequencySlider.textFromValueFunction = frequencyText;
    frequencySlider.valueFromTextFunction = [](const juce::String& text)
    {
        const auto multiplier = text.endsWithIgnoreCase("k") || text.endsWithIgnoreCase("khz") ? 1000.0 : 1.0;
        return text.retainCharacters("0123456789.-").getDoubleValue() * multiplier;
    };

    gainSlider.setRange(-24.0, 24.0, 0.01);
    gainSlider.setDoubleClickReturnValue(true, 0.0);
    gainSlider.textFromValueFunction = decibelText;
    gainSlider.valueFromTextFunction = [](const juce::String& text)
    {
        return text.retainCharacters("0123456789.-").getDoubleValue();
    };

    auto qRange = juce::NormalisableRange<double>(0.1, 18.0);
    qRange.setSkewForCentre(1.0);
    qSlider.setNormalisableRange(qRange);
    qSlider.setDoubleClickReturnValue(true, 1.0);
    qSlider.textFromValueFunction = [](double value) { return juce::String(value, 2); };
    qSlider.valueFromTextFunction = [](const juce::String& text)
    {
        return text.retainCharacters("0123456789.-").getDoubleValue();
    };

    slopeSlider.setRange(6.0, 48.0, 6.0);
    slopeSlider.setDoubleClickReturnValue(true, 12.0);
    slopeSlider.textFromValueFunction = [](double value) { return juce::String(static_cast<int>(value)); };
    slopeSlider.valueFromTextFunction = [](const juce::String& text)
    {
        return text.retainCharacters("0123456789.-").getDoubleValue();
    };

    frequencySlider.onValueChange = [this] { applyAdjustment(AdjustmentKind::frequency, frequencySlider.getValue()); };
    gainSlider.onValueChange = [this] { applyAdjustment(AdjustmentKind::gain, gainSlider.getValue()); };
    qSlider.onValueChange = [this] { applyAdjustment(AdjustmentKind::q, qSlider.getValue()); };
    slopeSlider.onValueChange = [this] { applySlope(slopeSlider.getValue()); };
    thresholdSlider.onValueChange = [this] { applyDynamicsControl("Threshold", thresholdSlider.getValue()); };
    ratioSlider.onValueChange = [this] { applyDynamicsControl("Ratio", ratioSlider.getValue()); };
    attackSlider.onValueChange = [this] { applyDynamicsControl("Attack", attackSlider.getValue()); };
    releaseSlider.onValueChange = [this] { applyDynamicsControl("Release", releaseSlider.getValue()); };
    kneeSlider.onValueChange = [this] { applyDynamicsControl("Knee", kneeSlider.getValue()); };
    rangeSlider.onValueChange = [this]
    {
        const auto selected = interactionController.getSelectedBand();
        const auto isDynEq = selected >= 0 && bandProvider.getVisualBandState(selected).dynamicsMode == 1;
        applyDynamicsControl(isDynEq ? "DynamicRange" : "Range", rangeSlider.getValue());
    };

    for (auto* slider : { &frequencySlider, &gainSlider, &qSlider })
    {
        slider->onDragStart = [this, slider]
        {
            auto kind = AdjustmentKind::none;

            if (slider == &frequencySlider)
                kind = AdjustmentKind::frequency;
            else if (slider == &gainSlider)
                kind = AdjustmentKind::gain;
            else if (slider == &qSlider)
                kind = AdjustmentKind::q;

            captureGesture(kind, slider->getValue());
        };
        slider->onDragEnd = [this] { endGesture(); };
    }

    refresh();
}

void ControlStripComponent::setupSlider(juce::Slider& slider, juce::Label& label, const juce::String& text)
{
    addAndMakeVisible(slider);
    addAndMakeVisible(label);
    label.setText(text, juce::dontSendNotification);
    label.setJustificationType(juce::Justification::centred);
    label.setColour(juce::Label::textColourId, juce::Colour(0xff687b85));
    label.setFont(juce::Font { juce::FontOptions(7.2f, juce::Font::bold) });

    slider.setSliderStyle(juce::Slider::RotaryVerticalDrag);
    slider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 58, 13);
    slider.setTitle(text + " control");
    slider.setDescription(text + " value. Drag to adjust or type an exact value in the text box.");
    slider.setWantsKeyboardFocus(true);
    slider.setColour(juce::Slider::textBoxTextColourId, juce::Colour(0xffb8c7cf));
    slider.setColour(juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    slider.setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    slider.setColour(juce::Slider::rotarySliderOutlineColourId, juce::Colour(0xff263842));
    slider.setColour(juce::Slider::rotarySliderFillColourId, juce::Colour(0xff35d6c1));
    slider.setColour(juce::Slider::thumbColourId, juce::Colour(0xffe9f4f4));
}

void ControlStripComponent::setupDynamicsSlider(juce::Slider& slider, juce::Label& label,
                                                const juce::String& text,
                                                double minimum, double maximum, double interval,
                                                double resetValue)
{
    setupSlider(slider, label, text);
    slider.setRange(minimum, maximum, interval);
    slider.setDoubleClickReturnValue(true, resetValue);
    slider.textFromValueFunction = [](double value) { return juce::String(value, value < 10.0 ? 1 : 0); };
    slider.valueFromTextFunction = [](const juce::String& textValue)
    {
        return textValue.retainCharacters("0123456789.-").getDoubleValue();
    };
}



void ControlStripComponent::selectDynamicsMode(int mode)
{
    if (mode < 0 || mode > 2)
        return;

    applyDynamicsControl("DynamicsMode", static_cast<double>(mode));
}

void ControlStripComponent::setControlVisible(juce::Component& component, bool visible)
{
    component.setVisible(visible);
    component.setEnabled(visible);
}

void ControlStripComponent::setDynamicsModeVisual(int mode)
{
    for (int index = 0; index < static_cast<int>(dynamicsModeButtons.size()); ++index)
        dynamicsModeButtons[static_cast<std::size_t>(index)].setToggleState(index == mode, juce::dontSendNotification);
}

int ControlStripComponent::visibleDynamicsMode() const noexcept
{
    for (int index = 0; index < static_cast<int>(dynamicsModeButtons.size()); ++index)
        if (dynamicsModeButtons[static_cast<std::size_t>(index)].getToggleState())
            return index;

    return -1;
}

void ControlStripComponent::paint(juce::Graphics& graphics)
{
    graphics.fillAll(juce::Colour(0xff161c25));

    for (int index = 0; index < separatorCount; ++index)
    {
        const auto separator = separatorBounds[static_cast<std::size_t>(index)];
        graphics.setColour(juce::Colour(0xff1f2733));
        graphics.drawVerticalLine(separator.getX(), static_cast<float>(separator.getY()), static_cast<float>(separator.getBottom()));
    }

    if (grMeterBounds.getWidth() > 0 && grLabel.isVisible())
    {
        const auto selected = interactionController.getSelectedBand();
        const auto gr = selected >= 0 ? bandProvider.getVisualBandState(selected).gainReductionDb : 0.0f;
        auto track = grMeterBounds.toFloat();
        const auto amount = std::clamp(-gr / 12.0f, 0.0f, 1.0f);
        constexpr int segmentCount = 6;
        const auto segmentHeight = 5.0f;
        const auto segmentGap = 2.0f;

        for (int segment = 0; segment < segmentCount; ++segment)
        {
            auto segmentBounds = juce::Rectangle<float>(track.getX(),
                                                        track.getBottom() - static_cast<float>(segment + 1) * segmentHeight - static_cast<float>(segment) * segmentGap,
                                                        track.getWidth(), segmentHeight);
            const auto lit = static_cast<float>(segment + 1) <= amount * segmentCount + 0.35f;
            graphics.setColour(lit ? juce::Colour(0xff16f0d8) : juce::Colour(0xff1a212c));
            graphics.fillRoundedRectangle(segmentBounds, 1.2f);
        }
    }
}


void ControlStripComponent::resized()
{
    separatorCount = 0;
    grMeterBounds = {};

    const auto primary = interactionController.getSelectedBand();
    const auto hasSelection = primary >= 0 && countSelectedBands() > 0;

    if (! hasSelection)
        return;

    const auto band = bandProvider.getVisualBandState(primary);
    const auto dynamicsVisible = band.isRegion && band.dynamicsMode != 0;
    const auto fullVisible = band.isRegion && band.dynamicsMode == 2;
    const auto widthScale = static_cast<float>(getWidth()) / 1180.0f;
    const auto scaledX = [widthScale](int x)
    {
        return juce::roundToInt(static_cast<float>(x) * widthScale);
    };
    const auto scaledWidth = [widthScale](int width)
    {
        return juce::jmax(18, juce::roundToInt(static_cast<float>(width) * widthScale));
    };

    for (const int x : { 548, 752, 968 })
    {
        if (separatorCount < static_cast<int>(separatorBounds.size()))
            separatorBounds[static_cast<std::size_t>(separatorCount++)] =
                juce::Rectangle<int>(scaledX(x), 24, 1, 72);
    }

    identityLabel.setBounds(scaledX(17), 43, scaledWidth(126), 15);
    identityDetailLabel.setBounds(scaledX(17), 59, scaledWidth(126), 12);

    if (! band.isRegion)
    {
        shapeLabel.setBounds(scaledX(17), 76, scaledWidth(40), 9);
        shapeSelector.setBounds(scaledX(55), 73, scaledWidth(82), 20);
    }
    else
    {
        dynamicsModeLabel.setBounds(scaledX(17), 93, scaledWidth(32), 9);
        auto pillX = scaledX(48);
        const std::array<int, 3> widths { 29, 43, 29 };

        for (int mode = 0; mode < static_cast<int>(dynamicsModeButtons.size()); ++mode)
        {
            dynamicsModeButtons[static_cast<std::size_t>(mode)].setBounds(
                pillX, 90, scaledWidth(widths[static_cast<std::size_t>(mode)]), 17);
            pillX += scaledWidth(widths[static_cast<std::size_t>(mode)]) + 2;
        }
    }

    auto placeKnob = [&scaledX, &scaledWidth](juce::Slider& slider, juce::Label& label, int centreX)
    {
        const auto centre = scaledX(centreX);
        slider.setBounds(centre - scaledWidth(30), 0, scaledWidth(60), 84);
        label.setBounds(centre - scaledWidth(34), 53, scaledWidth(68), 10);
    };

    if (dynamicsVisible)
    {
        placeKnob(thresholdSlider, thresholdLabel, 143);

        if (fullVisible)
        {
            placeKnob(ratioSlider, ratioLabel, 196);
            placeKnob(attackSlider, attackLabel, 240);
            placeKnob(releaseSlider, releaseLabel, 292);
            placeKnob(kneeSlider, kneeLabel, 342);
        }
        else
        {
            placeKnob(rangeSlider, rangeLabel, 196);
        }

        grLabel.setBounds(scaledX(357), 51, scaledWidth(30), 10);
        grMeterBounds = juce::Rectangle<int>(scaledX(367), 24, scaledWidth(11), 38);
        grValueLabel.setBounds(scaledX(384), 26, scaledWidth(58), 11);
    }

    if (! band.isRegion)
    {
        placeKnob(frequencySlider, frequencyLabel, 143);
        placeKnob(gainSlider, gainLabel, 196);
        placeKnob(qSlider, qLabel, 240);
        placeKnob(slopeSlider, slopeLabel, 292);
    }
    else if (fullVisible)
    {
        placeKnob(gainSlider, gainLabel, 499);
    }
    else
    {
        placeKnob(frequencySlider, frequencyLabel, 455);
        placeKnob(gainSlider, gainLabel, 510);
        placeKnob(qSlider, qLabel, 565);

        if (slopeIsRelevant(band.shape))
            placeKnob(slopeSlider, slopeLabel, 620);
    }

    saturationLabel.setBounds(scaledX(564), 76, scaledWidth(64), 10);
    auto saturationPillX = scaledX(572);
    const std::array<int, 3> saturationWidths { 32, 32, 32 };

    for (int model = 0; model < static_cast<int>(saturationModelButtons.size()); ++model)
    {
        saturationModelButtons[static_cast<std::size_t>(model)].setBounds(
            saturationPillX, 89, scaledWidth(saturationWidths[static_cast<std::size_t>(model)]), 16);
        saturationPillX += scaledWidth(saturationWidths[static_cast<std::size_t>(model)]) + 4;
    }

    placeKnob(driveSlider, driveLabel, 712);

    if (band.isRegion)
    {
        routingLabel.setBounds(scaledX(764), 55, scaledWidth(42), 10);
        routingSelector.setBounds(scaledX(764), 50, scaledWidth(76), 22);

        if (fullVisible && getWidth() > 1240)
        {
            detectorLabel.setBounds(scaledX(930), 51, scaledWidth(54), 10);
            detectorSelector.setBounds(scaledX(930), 62, scaledWidth(64), 20);
            lookaheadLabel.setBounds(scaledX(1002), 51, scaledWidth(72), 10);
            lookaheadSelector.setBounds(scaledX(1002), 62, scaledWidth(70), 20);
            autoReleaseButton.setBounds(scaledX(1084), 49, scaledWidth(52), 20);
        }
    }

    placeKnob(outputSlider, outputLabel, 898);
    placeKnob(mixSlider, mixLabel, 1030);
    oversamplingButton.setBounds(scaledX(1076), 89, scaledWidth(40), 16);
    limiterButton.setBounds(scaledX(1122), 89, scaledWidth(36), 16);
}

int ControlStripComponent::countSelectedBands() const
{
    auto count = 0;

    for (int index = 0; index < bandProvider.getNumVisualBands(); ++index)
        if (interactionController.isBandSelected(index))
            ++count;

    return count;
}

bool ControlStripComponent::gainIsRelevant(TPTShape shape) const
{
    return shape != TPTShape::lowCut
           && shape != TPTShape::highCut
           && shape != TPTShape::notch
           && shape != TPTShape::bandPass;
}

bool ControlStripComponent::slopeIsRelevant(TPTShape shape) const
{
    return shape == TPTShape::lowCut || shape == TPTShape::highCut;
}

void ControlStripComponent::refresh()
{
    const auto primary = interactionController.getSelectedBand();
    const auto selectedCount = countSelectedBands();
    const auto hasSelection = primary >= 0 && selectedCount > 0;

    updatingControls = true;

    const std::array<juce::Component*, 44> controls {
        &shapeSelector, &shapeLabel,
        &frequencySlider, &frequencyLabel,
        &gainSlider, &gainLabel,
        &qSlider, &qLabel,
        &slopeSlider, &slopeLabel,
        &dynamicsModeButtons[0], &dynamicsModeButtons[1], &dynamicsModeButtons[2], &dynamicsModeLabel,
        &thresholdSlider, &thresholdLabel,
        &ratioSlider, &ratioLabel,
        &attackSlider, &attackLabel,
        &releaseSlider, &releaseLabel,
        &kneeSlider, &kneeLabel,
        &rangeSlider, &rangeLabel,
        &grLabel, &grValueLabel,
        &saturationLabel, &saturationModelButtons[0], &saturationModelButtons[1],
        &saturationModelButtons[2], &driveSlider, &driveLabel, &mixSlider, &mixLabel,
        &outputSlider, &outputLabel, &oversamplingButton, &limiterButton,
        &routingSelector, &detectorSelector, &lookaheadSelector,
        &autoReleaseButton
    };

    if (! hasSelection)
    {
        identityLabel.setText("NO BAND SELECTED", juce::dontSendNotification);
        identityDetailLabel.setText("", juce::dontSendNotification);
        shapeSelector.setSelectedItemIndex(-1, juce::dontSendNotification);
        setDynamicsModeVisual(-1);

        for (auto* component : controls)
            setControlVisible(*component, false);

        for (auto* label : { &routingLabel, &detectorLabel, &lookaheadLabel })
            setControlVisible(*label, false);

        if (layoutSignature != 0)
        {
            layoutSignature = 0;
            resized();
        }

        updatingControls = false;
        repaint();
        return;
    }

    const auto band = bandProvider.getVisualBandState(primary);
    const auto typeName = band.isRegion ? "REGION" : shapeName(band.shape).toUpperCase();
    if (selectedCount == 1)
    {
        identityLabel.setText("BAND " + juce::String(primary + 1) + " / " + typeName,
                              juce::dontSendNotification);
        identityDetailLabel.setText(band.isRegion
                                        ? frequencyText(band.lowFrequencyHz) + " - "
                                              + frequencyText(band.highFrequencyHz)
                                              + (band.dynamicsMode == 2 ? " / FULL DYN"
                                                 : band.dynamicsMode == 1 ? " / DYNEQ" : " / STATIC")
                                        : frequencyText(band.frequencyHz) + " / "
                                              + juce::String(band.gainDb, 1) + " dB",
                                    juce::dontSendNotification);
    }
    else
    {
        identityLabel.setText(juce::String(selectedCount) + " BANDS SELECTED",
                              juce::dontSendNotification);
        identityDetailLabel.setText("RELATIVE / EXACT", juce::dontSendNotification);
    }
    shapeSelector.setSelectedItemIndex(static_cast<int>(band.shape), juce::dontSendNotification);

    frequencyLabel.setText(band.isRegion ? "LOW" : "FREQ", juce::dontSendNotification);
    qLabel.setText(band.isRegion ? "HIGH" : "Q", juce::dontSendNotification);

    if (band.isRegion && qSlider.getMaximum() < 100.0)
    {
        auto edgeRange = juce::NormalisableRange<double>(20.0, 20000.0);
        edgeRange.setSkewForCentre(1000.0);
        qSlider.setNormalisableRange(edgeRange);
        qSlider.setDoubleClickReturnValue(true, 1000.0);
        qSlider.textFromValueFunction = frequencyText;
        qSlider.valueFromTextFunction = [](const juce::String& text)
        {
            const auto multiplier = text.endsWithIgnoreCase("k") || text.endsWithIgnoreCase("khz") ? 1000.0 : 1.0;
            return text.retainCharacters("0123456789.-").getDoubleValue() * multiplier;
        };
    }
    else if (! band.isRegion && qSlider.getMaximum() > 100.0)
    {
        auto qRange = juce::NormalisableRange<double>(0.1, 18.0);
        qRange.setSkewForCentre(1.0);
        qSlider.setNormalisableRange(qRange);
        qSlider.setDoubleClickReturnValue(true, 1.0);
        qSlider.textFromValueFunction = [](double value) { return juce::String(value, 2); };
        qSlider.valueFromTextFunction = [](const juce::String& text)
        {
            return text.retainCharacters("0123456789.-").getDoubleValue();
        };
    }

    if (! frequencySlider.isMouseButtonDown())
        frequencySlider.setValue(band.isRegion ? band.lowFrequencyHz : band.frequencyHz,
                                 juce::dontSendNotification);

    if (! gainSlider.isMouseButtonDown())
        gainSlider.setValue(band.gainDb, juce::dontSendNotification);

    if (! qSlider.isMouseButtonDown())
        qSlider.setValue(band.isRegion ? band.highFrequencyHz : band.q,
                         juce::dontSendNotification);

    if (! slopeSlider.isMouseButtonDown())
        slopeSlider.setValue(band.slopeDbPerOctave, juce::dontSendNotification);

    setDynamicsModeVisual(band.dynamicsMode);

    if (! thresholdSlider.isMouseButtonDown())
        thresholdSlider.setValue(band.thresholdDb, juce::dontSendNotification);
    if (! ratioSlider.isMouseButtonDown())
        ratioSlider.setValue(band.ratio, juce::dontSendNotification);
    if (! attackSlider.isMouseButtonDown())
        attackSlider.setValue(band.attackMs, juce::dontSendNotification);
    if (! releaseSlider.isMouseButtonDown())
        releaseSlider.setValue(band.releaseMs, juce::dontSendNotification);
    if (! kneeSlider.isMouseButtonDown())
        kneeSlider.setValue(band.kneeDb, juce::dontSendNotification);

    const auto dynEqVisible = band.isRegion && band.dynamicsMode == 1;
    rangeLabel.setText(dynEqVisible ? "DYNEQ" : "RANGE", juce::dontSendNotification);
    const auto rangeMinimum = dynEqVisible ? -18.0 : 0.0;
    const auto rangeMaximum = dynEqVisible ? 18.0 : 60.0;

    if (std::abs(rangeSlider.getMinimum() - rangeMinimum) > 0.001
        || std::abs(rangeSlider.getMaximum() - rangeMaximum) > 0.001)
        rangeSlider.setRange(rangeMinimum, rangeMaximum, 0.1);

    if (! rangeSlider.isMouseButtonDown())
        rangeSlider.setValue(dynEqVisible ? band.dynamicRangeDb : band.rangeDb, juce::dontSendNotification);

    routingSelector.setSelectedItemIndex(band.routing, juce::dontSendNotification);
    detectorSelector.setSelectedItemIndex(band.detector, juce::dontSendNotification);
    lookaheadSelector.setSelectedItemIndex(band.lookahead, juce::dontSendNotification);

    autoReleaseButton.setToggleState(band.autoRelease, juce::dontSendNotification);
    grValueLabel.setText(juce::String(band.gainReductionDb, 1) + " dB",
                         juce::dontSendNotification);

    const auto saturationEnabled = band.saturationEnabled;
    for (int model = 0; model < static_cast<int>(saturationModelButtons.size()); ++model)
        saturationModelButtons[static_cast<std::size_t>(model)].setToggleState(
            saturationEnabled && band.saturationModel == model, juce::dontSendNotification);
    saturationModelButtons[static_cast<std::size_t>(juce::jlimit(0, 2, band.saturationModel))]
        .setColour(juce::TextButton::buttonOnColourId,
                   saturationEnabled ? juce::Colour(0xff1d4a44) : juce::Colour(0xff1a212c));

    if (! driveSlider.isMouseButtonDown())
        driveSlider.setValue(band.saturationDriveDb, juce::dontSendNotification);
    if (! mixSlider.isMouseButtonDown())
        mixSlider.setValue(band.saturationMixPercent, juce::dontSendNotification);
    if (! outputSlider.isMouseButtonDown())
        outputSlider.setValue(band.outputGainDb, juce::dontSendNotification);

    static constexpr std::array<const char*, 3> oversamplingNames { "2x", "4x", "8x" };
    const auto oversamplingIndex = juce::jlimit(0, 2,
        band.saturationOversamplingFactor >= 8 ? 2 : band.saturationOversamplingFactor >= 4 ? 1 : 0);
    oversamplingButton.setButtonText(oversamplingNames[static_cast<std::size_t>(oversamplingIndex)]);
    oversamplingButton.setToggleState(saturationEnabled, juce::dontSendNotification);
    limiterButton.setToggleState(band.limiter, juce::dontSendNotification);

    const auto dynamicsVisible = band.isRegion && band.dynamicsMode != 0;
    const auto fullVisible = band.isRegion && band.dynamicsMode == 2;

    setControlVisible(shapeSelector, ! band.isRegion);
    setControlVisible(shapeLabel, ! band.isRegion);
    const auto conceptFullRegion = band.isRegion && band.dynamicsMode == 2;
    setControlVisible(frequencySlider, ! conceptFullRegion);
    setControlVisible(frequencyLabel, ! conceptFullRegion);
    setControlVisible(gainSlider, ! band.isRegion || gainIsRelevant(band.shape));
    setControlVisible(gainLabel, ! band.isRegion || gainIsRelevant(band.shape));
    setControlVisible(qSlider, ! conceptFullRegion);
    setControlVisible(qLabel, ! conceptFullRegion);
    setControlVisible(slopeSlider, ! conceptFullRegion && (band.isRegion || slopeIsRelevant(band.shape)));
    setControlVisible(slopeLabel, ! conceptFullRegion && (band.isRegion || slopeIsRelevant(band.shape)));

    for (auto& button : dynamicsModeButtons)
        setControlVisible(button, band.isRegion);
    setControlVisible(dynamicsModeLabel, band.isRegion);

    setControlVisible(thresholdSlider, dynamicsVisible);
    setControlVisible(thresholdLabel, dynamicsVisible);
    setControlVisible(rangeSlider, dynamicsVisible && ! fullVisible);
    setControlVisible(rangeLabel, dynamicsVisible && ! fullVisible);
    setControlVisible(grLabel, dynamicsVisible);
    setControlVisible(grValueLabel, dynamicsVisible);
    setControlVisible(ratioSlider, fullVisible);
    setControlVisible(ratioLabel, fullVisible);
    setControlVisible(attackSlider, fullVisible);
    setControlVisible(attackLabel, fullVisible);
    setControlVisible(releaseSlider, fullVisible);
    setControlVisible(releaseLabel, fullVisible);
    setControlVisible(kneeSlider, fullVisible);
    setControlVisible(kneeLabel, fullVisible);
    setControlVisible(routingSelector, band.isRegion);
    setControlVisible(routingLabel, band.isRegion);
    setControlVisible(saturationLabel, true);
    setControlVisible(driveSlider, true);
    setControlVisible(driveLabel, true);
    setControlVisible(mixSlider, true);
    setControlVisible(mixLabel, true);
    setControlVisible(outputSlider, true);
    setControlVisible(outputLabel, true);
    setControlVisible(oversamplingButton, true);
    setControlVisible(limiterButton, true);
    for (auto& button : saturationModelButtons)
        setControlVisible(button, true);
    setControlVisible(detectorSelector, false);
    setControlVisible(detectorLabel, false);
    setControlVisible(lookaheadSelector, false);
    setControlVisible(lookaheadLabel, false);
    setControlVisible(autoReleaseButton, false);

    const auto signature = 1
                           | (band.isRegion ? 2 : 0)
                           | (band.dynamicsMode << 2)
                           | (static_cast<int>(band.shape) << 4);

    if (layoutSignature != signature)
    {
        layoutSignature = signature;
        resized();
    }

    updatingControls = false;
    repaint();
}

void ControlStripComponent::captureGesture(AdjustmentKind kind, double controlStartValue)
{
    gestureKind = kind;
    gestureStartControlValue = controlStartValue;
    gestureBandMask = 0;

    for (int index = 0; index < bandProvider.getNumVisualBands() && index < static_cast<int>(gestureStartStates.size()); ++index)
    {
        if (! interactionController.isBandSelected(index))
            continue;

        gestureStartStates[static_cast<std::size_t>(index)] = bandProvider.getVisualBandState(index);
        gestureBandMask |= static_cast<std::uint32_t>(1) << index;
        interactionController.beginBandGesture(index);
    }
}

void ControlStripComponent::endGesture()
{
    for (int index = 0; index < static_cast<int>(gestureStartStates.size()); ++index)
        if ((gestureBandMask & (static_cast<std::uint32_t>(1) << index)) != 0)
            interactionController.endBandGesture(index);

    gestureKind = AdjustmentKind::none;
    gestureBandMask = 0;
}

void ControlStripComponent::applyAdjustment(AdjustmentKind kind, double value)
{
    if (updatingControls || kind == AdjustmentKind::none)
        return;

    const auto primary = interactionController.getSelectedBand();

    if (primary < 0)
        return;

    const auto primaryState = bandProvider.getVisualBandState(primary);
    const auto mouseDriven = (kind == AdjustmentKind::frequency && frequencySlider.isMouseButtonDown())
                             || (kind == AdjustmentKind::gain && gainSlider.isMouseButtonDown())
                             || (kind == AdjustmentKind::q && qSlider.isMouseButtonDown());

    if (gestureKind != kind)
    {
        auto startValue = value;

        if (kind == AdjustmentKind::frequency)
            startValue = primaryState.isRegion ? primaryState.lowFrequencyHz : primaryState.frequencyHz;
        else if (kind == AdjustmentKind::gain)
            startValue = primaryState.gainDb;
        else if (kind == AdjustmentKind::q)
            startValue = primaryState.isRegion ? primaryState.highFrequencyHz : primaryState.q;

        captureGesture(kind, startValue);
    }

    if (countSelectedBands() == 1)
    {
        if (kind == AdjustmentKind::frequency)
        {
            if (primaryState.isRegion)
                interactionController.setBandRegionFrequencies(primary, static_cast<float>(value), primaryState.highFrequencyHz);
            else
                interactionController.setBandFrequency(primary, static_cast<float>(value));
        }
        else if (kind == AdjustmentKind::gain)
        {
            interactionController.setBandGain(primary, static_cast<float>(value));
        }
        else if (kind == AdjustmentKind::q)
        {
            if (primaryState.isRegion)
                interactionController.setBandRegionFrequencies(primary, primaryState.lowFrequencyHz, static_cast<float>(value));
            else
                interactionController.setBandQ(primary, static_cast<float>(value));
        }
    }
    else
    {
        for (int index = 0; index < static_cast<int>(gestureStartStates.size()); ++index)
        {
            if ((gestureBandMask & (static_cast<std::uint32_t>(1) << index)) == 0)
                continue;

            const auto& start = gestureStartStates[static_cast<std::size_t>(index)];

            if (kind == AdjustmentKind::frequency)
            {
                const auto ratio = gestureStartControlValue > 0.0 ? value / gestureStartControlValue : 1.0;

                if (start.isRegion)
                    interactionController.setBandRegionFrequencies(index,
                                                                   static_cast<float>(start.lowFrequencyHz * ratio),
                                                                   start.highFrequencyHz);
                else
                    interactionController.setBandFrequency(index, static_cast<float>(start.frequencyHz * ratio));
            }
            else if (kind == AdjustmentKind::gain)
            {
                const auto delta = value - gestureStartControlValue;
                interactionController.setBandGain(index, static_cast<float>(start.gainDb + delta));
            }
            else if (kind == AdjustmentKind::q)
            {
                const auto ratio = gestureStartControlValue > 0.0 ? value / gestureStartControlValue : 1.0;

                if (start.isRegion)
                    interactionController.setBandRegionFrequencies(index,
                                                                   start.lowFrequencyHz,
                                                                   static_cast<float>(start.highFrequencyHz * ratio));
                else
                    interactionController.setBandQ(index, static_cast<float>(start.q * ratio));
            }
        }
    }

    if (! mouseDriven)
        endGesture();
}

void ControlStripComponent::applyShape(int shapeIndex)
{
    if (updatingControls || shapeIndex < 0)
        return;

    for (int index = 0; index < bandProvider.getNumVisualBands(); ++index)
        if (interactionController.isBandSelected(index))
            interactionController.setBandShape(index, static_cast<TPTShape>(shapeIndex));

    refresh();
}

void ControlStripComponent::applySlope(double slopeDbPerOctave)
{
    if (updatingControls)
        return;

    for (int index = 0; index < bandProvider.getNumVisualBands(); ++index)
        if (interactionController.isBandSelected(index))
            interactionController.setBandSlope(index, static_cast<int>(slopeDbPerOctave));
}

void ControlStripComponent::applyDynamicsControl(const char* control, double value)
{
    if (updatingControls)
        return;

    for (int index = 0; index < bandProvider.getNumVisualBands(); ++index)
        if (interactionController.isBandSelected(index))
            interactionController.setBandDynamicsControl(index, control, static_cast<float>(value));
}

void ControlStripComponent::applySaturationModel(int model)
{
    if (updatingControls)
        return;

    const auto primary = interactionController.getSelectedBand();
    const auto current = primary >= 0 ? bandProvider.getVisualBandState(primary) : BandVisualState {};

    if (current.saturationEnabled && current.saturationModel == model)
    {
        applyDynamicsControl("SaturationEnabled", 0.0);
        return;
    }

    applyDynamicsControl("SaturationEnabled", 1.0);
    applyDynamicsControl("SaturationModel", static_cast<double>(model));
}

void ControlStripComponent::cycleOversamplingFactor()
{
    const auto primary = interactionController.getSelectedBand();
    const auto current = primary >= 0 ? bandProvider.getVisualBandState(primary).saturationOversamplingFactor : 2;
    const auto next = current >= 8 ? 0 : current >= 4 ? 1 : 2;
    applyDynamicsControl("SaturationOversampling", static_cast<double>(next));
}

void ControlStripComponent::applyLimiter(bool enabled)
{
    if (! updatingControls)
        applyDynamicsControl("Limiter", enabled ? 1.0 : 0.0);
}
}
