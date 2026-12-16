#include "ControlStripComponent.h"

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
        return juce::String(value / 1000.0, 2) + "k";

    return juce::String(value, 1);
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
    addAndMakeVisible(identityLabel);
    identityLabel.setColour(juce::Label::textColourId, juce::Colour(0xff9fb1bb));
    identityLabel.setFont(juce::Font { juce::FontOptions(11.0f, juce::Font::bold) });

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

    setupSlider(frequencySlider, frequencyLabel, "FREQ");
    setupSlider(gainSlider, gainLabel, "GAIN");
    setupSlider(qSlider, qLabel, "Q");
    setupSlider(slopeSlider, slopeLabel, "SLOPE");
    addAndMakeVisible(dynamicsModeSelector);
    addAndMakeVisible(dynamicsModeLabel);
    dynamicsModeLabel.setText("MODE", juce::dontSendNotification);
    dynamicsModeLabel.setJustificationType(juce::Justification::centred);
    dynamicsModeLabel.setColour(juce::Label::textColourId, juce::Colour(0xff687b85));
    dynamicsModeLabel.setFont(juce::Font { juce::FontOptions(8.5f, juce::Font::bold) });
    dynamicsModeSelector.addItemList({ "Off", "DynEQ", "Full" }, 1);
    dynamicsModeSelector.setColour(juce::ComboBox::backgroundColourId, juce::Colour(0xff14232c));
    dynamicsModeSelector.setColour(juce::ComboBox::textColourId, juce::Colour(0xffc4d2da));
    dynamicsModeSelector.onChange = [this] { applyDynamicsControl("DynamicsMode", dynamicsModeSelector.getSelectedItemIndex()); };
    for (auto* combo : { &routingSelector, &detectorSelector, &lookaheadSelector })
    {
        addAndMakeVisible(*combo);
        combo->setColour(juce::ComboBox::backgroundColourId, juce::Colour(0xff14232c));
        combo->setColour(juce::ComboBox::textColourId, juce::Colour(0xffc4d2da));
    }

    routingSelector.addItemList({ "Stereo", "Mid", "Side", "Left", "Right" }, 1);
    detectorSelector.addItemList({ "Peak", "RMS" }, 1);
    lookaheadSelector.addItemList({ "0 ms", "1 ms", "5 ms", "10 ms", "20 ms" }, 1);
    routingSelector.onChange = [this] { applyDynamicsControl("Routing", routingSelector.getSelectedItemIndex()); };
    detectorSelector.onChange = [this] { applyDynamicsControl("Detector", detectorSelector.getSelectedItemIndex()); };
    lookaheadSelector.onChange = [this] { applyDynamicsControl("Lookahead", lookaheadSelector.getSelectedItemIndex()); };
    addAndMakeVisible(autoReleaseButton);
    autoReleaseButton.setClickingTogglesState(true);
    autoReleaseButton.onClick = [this] { applyDynamicsControl("AutoRelease", autoReleaseButton.getToggleState() ? 1.0 : 0.0); };
    setupDynamicsSlider(thresholdSlider, thresholdLabel, "THRESH", -60.0, 0.0, 0.1, -24.0);
    setupDynamicsSlider(ratioSlider, ratioLabel, "RATIO", 0.25, 20.0, 0.01, 4.0);
    setupDynamicsSlider(attackSlider, attackLabel, "ATTACK", 0.1, 100.0, 0.1, 10.0);
    setupDynamicsSlider(releaseSlider, releaseLabel, "RELEASE", 10.0, 2000.0, 1.0, 100.0);
    setupDynamicsSlider(kneeSlider, kneeLabel, "KNEE", 0.0, 24.0, 0.1, 6.0);
    setupDynamicsSlider(rangeSlider, rangeLabel, "RANGE", 0.0, 60.0, 0.1, 60.0);
    addAndMakeVisible(grLabel);
    grLabel.setText("GR", juce::dontSendNotification);
    grLabel.setJustificationType(juce::Justification::centred);
    grLabel.setColour(juce::Label::textColourId, juce::Colour(0xff687b85));
    grLabel.setFont(juce::Font { juce::FontOptions(8.5f, juce::Font::bold) });

    auto frequencyRange = juce::NormalisableRange<double>(20.0, 20000.0);
    frequencyRange.setSkewForCentre(1000.0);
    frequencySlider.setNormalisableRange(frequencyRange);
    frequencySlider.setDoubleClickReturnValue(true, 1000.0);
    frequencySlider.textFromValueFunction = frequencyText;
    frequencySlider.valueFromTextFunction = [](const juce::String& text)
    {
        const auto multiplier = text.endsWithIgnoreCase("k") ? 1000.0 : 1.0;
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
    label.setFont(juce::Font { juce::FontOptions(8.5f, juce::Font::bold) });

    slider.setSliderStyle(juce::Slider::RotaryVerticalDrag);
    slider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 58, 16);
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

void ControlStripComponent::paint(juce::Graphics& graphics)
{
    graphics.fillAll(juce::Colour(0xff0b1117));
    graphics.setColour(juce::Colour(0xff111d25));
    graphics.fillRoundedRectangle(getLocalBounds().toFloat(), 6.0f);
    graphics.setColour(juce::Colour(0x22ffffff));
    graphics.drawRoundedRectangle(getLocalBounds().toFloat().reduced(0.5f), 6.0f, 1.0f);

    if (grMeterBounds.getWidth() > 0 && grLabel.isVisible())
    {
        const auto selected = interactionController.getSelectedBand();
        const auto gr = selected >= 0 ? bandProvider.getVisualBandState(selected).gainReductionDb : 0.0f;
        auto track = grMeterBounds.toFloat();
        graphics.setColour(juce::Colour(0xff172832));
        graphics.fillRoundedRectangle(track, 3.0f);
        const auto amount = std::clamp(-gr / 30.0f, 0.0f, 1.0f);
        auto fill = track.reduced(2.0f);
        fill.setTop(fill.getBottom() - fill.getHeight() * amount);
        graphics.setColour(juce::Colour(0xff16f0d8));
        graphics.fillRoundedRectangle(fill, 2.0f);
    }
}

void ControlStripComponent::resized()
{
    auto area = getLocalBounds().reduced(12, 7);
    auto identityArea = area.removeFromLeft(142);
    identityLabel.setBounds(identityArea.removeFromTop(32));

    auto shapeArea = area.removeFromLeft(104).reduced(3, 0);
    shapeLabel.setBounds(shapeArea.removeFromTop(12));
    shapeSelector.setBounds(shapeArea.removeFromTop(24));
    area.removeFromLeft(8);

    auto placeKnob = [&area](juce::Slider& slider, juce::Label& label)
    {
        auto knobArea = area.removeFromLeft(74).reduced(2, 0);
        label.setBounds(knobArea.removeFromTop(11));
        slider.setBounds(knobArea);
        area.removeFromLeft(4);
    };

    placeKnob(frequencySlider, frequencyLabel);
    placeKnob(gainSlider, gainLabel);
    placeKnob(qSlider, qLabel);
    placeKnob(slopeSlider, slopeLabel);

    area.removeFromLeft(8);
    auto modeArea = area.removeFromLeft(78).reduced(2, 0);
    dynamicsModeLabel.setBounds(modeArea.removeFromTop(11));
    dynamicsModeSelector.setBounds(modeArea.removeFromTop(24));
    area.removeFromLeft(4);

    auto placeDynamicsKnob = [&area](juce::Slider& slider, juce::Label& label)
    {
        auto knobArea = area.removeFromLeft(58).reduced(1, 0);
        label.setBounds(knobArea.removeFromTop(11));
        slider.setBounds(knobArea);
        area.removeFromLeft(2);
    };

    placeDynamicsKnob(thresholdSlider, thresholdLabel);
    placeDynamicsKnob(ratioSlider, ratioLabel);
    placeDynamicsKnob(attackSlider, attackLabel);
    placeDynamicsKnob(releaseSlider, releaseLabel);
    placeDynamicsKnob(kneeSlider, kneeLabel);
    placeDynamicsKnob(rangeSlider, rangeLabel);

    auto meterArea = area.removeFromLeft(34).reduced(3, 0);
    grLabel.setBounds(meterArea.removeFromTop(11));
    grMeterBounds = meterArea.removeFromTop(82).withSizeKeepingCentre(12, 82);

    auto bottomRow = getLocalBounds().reduced(12, 0);
    bottomRow.removeFromTop(116);
    bottomRow = bottomRow.removeFromTop(22);
    bottomRow.removeFromLeft(560);
    routingSelector.setBounds(bottomRow.removeFromLeft(86).reduced(2, 0));
    detectorSelector.setBounds(bottomRow.removeFromLeft(72).reduced(2, 0));
    lookaheadSelector.setBounds(bottomRow.removeFromLeft(78).reduced(2, 0));
    autoReleaseButton.setBounds(bottomRow.removeFromLeft(72).reduced(2, 0));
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

    if (! hasSelection)
    {
        identityLabel.setText("NO BAND SELECTED", juce::dontSendNotification);
        shapeSelector.setSelectedItemIndex(-1, juce::dontSendNotification);
        for (auto* component : { static_cast<juce::Component*>(&shapeSelector),
                                 static_cast<juce::Component*>(&frequencySlider),
                                 static_cast<juce::Component*>(&gainSlider),
                                 static_cast<juce::Component*>(&qSlider),
                                 static_cast<juce::Component*>(&slopeSlider),
                                 static_cast<juce::Component*>(&dynamicsModeSelector),
                                 static_cast<juce::Component*>(&thresholdSlider),
                                 static_cast<juce::Component*>(&ratioSlider),
                                 static_cast<juce::Component*>(&attackSlider),
                                 static_cast<juce::Component*>(&releaseSlider),
                                 static_cast<juce::Component*>(&kneeSlider),
                                 static_cast<juce::Component*>(&rangeSlider) })
            component->setEnabled(false);

        grLabel.setVisible(false);
        updatingControls = false;
        return;
    }

    const auto band = bandProvider.getVisualBandState(primary);
    const auto identity = selectedCount == 1
                          ? "BAND " + juce::String(primary + 1) + " / " + shapeName(band.shape).toUpperCase()
                          : juce::String(selectedCount) + " BANDS SELECTED";
    identityLabel.setText(identity, juce::dontSendNotification);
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
            const auto multiplier = text.endsWithIgnoreCase("k") ? 1000.0 : 1.0;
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

    dynamicsModeSelector.setSelectedItemIndex(band.dynamicsMode, juce::dontSendNotification);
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

    const auto dynamicsVisible = band.isRegion && band.dynamicsMode != 0;
    const auto fullVisible = band.isRegion && band.dynamicsMode == 2;
    dynamicsModeSelector.setVisible(band.isRegion);
    dynamicsModeLabel.setVisible(band.isRegion);
    thresholdSlider.setVisible(dynamicsVisible);
    thresholdLabel.setVisible(dynamicsVisible);
    rangeSlider.setVisible(dynamicsVisible);
    rangeLabel.setVisible(dynamicsVisible);
    grLabel.setVisible(dynamicsVisible);
    ratioSlider.setVisible(fullVisible);
    ratioLabel.setVisible(fullVisible);
    attackSlider.setVisible(fullVisible);
    attackLabel.setVisible(fullVisible);
    releaseSlider.setVisible(fullVisible);
    releaseLabel.setVisible(fullVisible);
    kneeSlider.setVisible(fullVisible);
    kneeLabel.setVisible(fullVisible);
    routingSelector.setVisible(dynamicsVisible);
    detectorSelector.setVisible(fullVisible);
    lookaheadSelector.setVisible(fullVisible);
    autoReleaseButton.setVisible(fullVisible);

    shapeSelector.setVisible(! band.isRegion);
    shapeLabel.setVisible(! band.isRegion);
    shapeSelector.setEnabled(! band.isRegion);
    frequencySlider.setEnabled(true);
    gainSlider.setEnabled(! band.isRegion || gainIsRelevant(band.shape));
    qSlider.setEnabled(true);
    slopeSlider.setEnabled(band.isRegion || slopeIsRelevant(band.shape));
    dynamicsModeSelector.setEnabled(band.isRegion);
    thresholdSlider.setEnabled(dynamicsVisible);
    ratioSlider.setEnabled(fullVisible);
    attackSlider.setEnabled(fullVisible);
    releaseSlider.setEnabled(fullVisible);
    kneeSlider.setEnabled(fullVisible);
    rangeSlider.setEnabled(dynamicsVisible);
    routingSelector.setEnabled(dynamicsVisible);
    detectorSelector.setEnabled(fullVisible);
    lookaheadSelector.setEnabled(fullVisible);
    autoReleaseButton.setEnabled(fullVisible);
    updatingControls = false;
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
}
