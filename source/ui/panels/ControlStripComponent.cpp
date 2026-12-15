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

void ControlStripComponent::paint(juce::Graphics& graphics)
{
    graphics.fillAll(juce::Colour(0xff0b1117));
    graphics.setColour(juce::Colour(0xff111d25));
    graphics.fillRoundedRectangle(getLocalBounds().toFloat(), 6.0f);
    graphics.setColour(juce::Colour(0x22ffffff));
    graphics.drawRoundedRectangle(getLocalBounds().toFloat().reduced(0.5f), 6.0f, 1.0f);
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
                                 static_cast<juce::Component*>(&slopeSlider) })
            component->setEnabled(false);

        updatingControls = false;
        return;
    }

    const auto band = bandProvider.getVisualBandState(primary);
    const auto identity = selectedCount == 1
                          ? "BAND " + juce::String(primary + 1) + " / " + shapeName(band.shape).toUpperCase()
                          : juce::String(selectedCount) + " BANDS SELECTED";
    identityLabel.setText(identity, juce::dontSendNotification);
    shapeSelector.setSelectedItemIndex(static_cast<int>(band.shape), juce::dontSendNotification);

    if (! frequencySlider.isMouseButtonDown())
        frequencySlider.setValue(band.frequencyHz, juce::dontSendNotification);

    if (! gainSlider.isMouseButtonDown())
        gainSlider.setValue(band.gainDb, juce::dontSendNotification);

    if (! qSlider.isMouseButtonDown())
        qSlider.setValue(band.q, juce::dontSendNotification);

    if (! slopeSlider.isMouseButtonDown())
        slopeSlider.setValue(band.slopeDbPerOctave, juce::dontSendNotification);

    shapeSelector.setEnabled(true);
    frequencySlider.setEnabled(true);
    gainSlider.setEnabled(gainIsRelevant(band.shape));
    qSlider.setEnabled(true);
    slopeSlider.setEnabled(slopeIsRelevant(band.shape));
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
            startValue = primaryState.frequencyHz;
        else if (kind == AdjustmentKind::gain)
            startValue = primaryState.gainDb;
        else if (kind == AdjustmentKind::q)
            startValue = primaryState.q;

        captureGesture(kind, startValue);
    }

    if (countSelectedBands() == 1)
    {
        if (kind == AdjustmentKind::frequency)
            interactionController.setBandFrequency(primary, static_cast<float>(value));
        else if (kind == AdjustmentKind::gain)
            interactionController.setBandGain(primary, static_cast<float>(value));
        else if (kind == AdjustmentKind::q)
            interactionController.setBandQ(primary, static_cast<float>(value));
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
}
