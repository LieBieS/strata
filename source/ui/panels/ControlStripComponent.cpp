#include "ControlStripComponent.h"
#include "../StrataLookAndFeel.h"

namespace strata
{
namespace
{
constexpr std::array<const char*, 8> shapeNames {
    "Bell", "Low Shelf", "High Shelf", "Low Cut", "High Cut", "Notch", "Tilt", "Band Pass"
};

// Saturation pills are ordered Tube, Tape, Clean in the Concept F strip; the
// underlying model indices are Clean=0, Tube=1, Tape=2.
constexpr std::array<int, 3> saturationModelForButton { 1, 2, 0 };
// Route pills map Mid->1, St(Stereo)->0, Side->2.
constexpr std::array<int, 3> routingForButton { 1, 0, 2 };

juce::String shapeName(TPTShape shape)
{
    const auto index = std::clamp(static_cast<int>(shape), 0, static_cast<int>(shapeNames.size()) - 1);
    return shapeNames[static_cast<std::size_t>(index)];
}

juce::String compactNumber(double value, int decimals)
{
    auto text = juce::String(value, decimals);

    while (text.contains(".") && text.endsWith("0"))
        text = text.dropLastCharacters(1);

    if (text.endsWith("."))
        text = text.dropLastCharacters(1);

    return text;
}

juce::String frequencyText(double value)
{
    if (value >= 1000.0)
        return compactNumber(value / 1000.0, 2) + " kHz";

    return compactNumber(value, 1) + " Hz";
}

juce::String utf8(const char* text)
{
    return juce::String(juce::CharPointer_UTF8(text));
}

juce::String decibelText(double value)
{
    if (std::abs(value) < 0.05)
        return "0.0 dB";

    auto text = juce::String(value, 1);

    if (text.endsWith(".0"))
        text = text.dropLastCharacters(2);

    return (value > 0.0 ? "+" : "") + text + " dB";
}

juce::String modeDetailName(int dynamicsMode)
{
    if (dynamicsMode == 2)
        return "full dyn";

    if (dynamicsMode == 1)
        return "dyneq";

    return "static";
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
    identityLabel.setColour(juce::Label::textColourId, juce::Colour(0xff4d5a6b));
    identityLabel.setFont(juce::Font { juce::FontOptions(9.0f) });
    identityDetailLabel.setColour(juce::Label::textColourId, juce::Colour(0xff5d6b7d));
    identityDetailLabel.setFont(juce::Font { juce::FontOptions(9.0f) });
    identityDetailLabel.setTooltip("Dynamics mode. Click the mode name to change it.");
    identityDetailLabel.addMouseListener(this, false);

    addAndMakeVisible(shapeSelector);
    addAndMakeVisible(shapeLabel);
    shapeLabel.setText("SHAPE", juce::dontSendNotification);

    for (std::size_t index = 0; index < shapeNames.size(); ++index)
        shapeSelector.addItem(shapeNames[index], static_cast<int>(index) + 1);

    shapeSelector.setColour(juce::ComboBox::backgroundColourId, juce::Colour(0xff1a212c));
    shapeSelector.setColour(juce::ComboBox::textColourId, juce::Colour(0xffc4d2da));
    shapeSelector.setColour(juce::ComboBox::outlineColourId, juce::Colour(0xff2b3f4a));
    shapeSelector.setColour(juce::ComboBox::buttonColourId, juce::Colour(0xff1a212c));
    shapeSelector.setColour(juce::ComboBox::arrowColourId, juce::Colour(0xff8fa5af));
    shapeLabel.setJustificationType(juce::Justification::centred);
    shapeLabel.setColour(juce::Label::textColourId, juce::Colour(0xff5d6b7d));
    shapeLabel.setFont(juce::Font { juce::FontOptions(9.0f) });
    shapeSelector.onChange = [this] { applyShape(shapeSelector.getSelectedItemIndex()); };
    shapeSelector.setTitle("Band shape");

    setupSlider(frequencySlider, frequencyLabel, "FREQ");
    setupSlider(gainSlider, gainLabel, "GAIN");
    setupSlider(qSlider, qLabel, "Q");
    setupSlider(slopeSlider, slopeLabel, "SLOPE");

    setupDynamicsSlider(thresholdSlider, thresholdLabel, "THRESH", -60.0, 0.0, 0.1, -24.0);
    setupDynamicsSlider(ratioSlider, ratioLabel, "RATIO", 0.25, 20.0, 0.01, 4.0);
    setupDynamicsSlider(attackSlider, attackLabel, "ATTACK", 0.1, 100.0, 0.1, 10.0);
    setupDynamicsSlider(releaseSlider, releaseLabel, "RELEASE", 10.0, 2000.0, 1.0, 100.0);
    setupDynamicsSlider(kneeSlider, kneeLabel, "KNEE", 0.0, 24.0, 0.1, 6.0);
    setupDynamicsSlider(rangeSlider, rangeLabel, "RANGE", 0.0, 60.0, 0.1, 60.0);

    thresholdSlider.textFromValueFunction = [](double value) { return compactNumber(value, 1) + " dB"; };
    kneeSlider.textFromValueFunction = [](double value) { return compactNumber(value, 1) + " dB"; };
    rangeSlider.textFromValueFunction = [](double value) { return juce::String(value, 1) + " dB"; };
    ratioSlider.textFromValueFunction = [](double value) { return compactNumber(value, 2) + ":1"; };
    attackSlider.textFromValueFunction = [](double value) { return juce::String(value, value < 10.0 ? 1 : 0) + " ms"; };
    releaseSlider.textFromValueFunction = [this](double value)
    {
        const auto selected = interactionController.getSelectedBand();
        const auto autoRelease = selected >= 0 && bandProvider.getVisualBandState(selected).autoRelease;

        if (autoRelease)
            return juce::String("auto");

        return juce::String(value, value < 100.0 ? 1 : 0) + " ms";
    };

    addAndMakeVisible(grValueLabel);
    grValueLabel.setJustificationType(juce::Justification::centredLeft);
    grValueLabel.setColour(juce::Label::textColourId, juce::Colour(0xff5d6b7d));
    grValueLabel.setFont(juce::Font { juce::FontOptions(10.0f) });

    auto setupSectionLabel = [this](juce::Label& label, const juce::String& text)
    {
        addAndMakeVisible(label);
        label.setText(text, juce::dontSendNotification);
        label.setJustificationType(juce::Justification::centredLeft);
        label.setColour(juce::Label::textColourId, juce::Colour(0xff4d5a6b));
        label.setFont(juce::Font { juce::FontOptions(9.0f) });
    };

    setupSectionLabel(staticLabel, "STATIC");
    setupSectionLabel(saturationLabel, "SATURATE");
    setupSectionLabel(routeLabel, "ROUTE");

    for (int buttonIndex = 0; buttonIndex < static_cast<int>(saturationModelButtons.size()); ++buttonIndex)
    {
        auto& button = saturationModelButtons[static_cast<std::size_t>(buttonIndex)];
        setupPill(button);
        button.setTooltip(button.getButtonText() + " saturation model");
        button.onClick = [this, buttonIndex]
        {
            if (! updatingControls)
                applySaturationModel(saturationModelForButton[static_cast<std::size_t>(buttonIndex)]);
        };
    }

    for (int buttonIndex = 0; buttonIndex < static_cast<int>(routeButtons.size()); ++buttonIndex)
    {
        auto& button = routeButtons[static_cast<std::size_t>(buttonIndex)];
        setupPill(button);
        button.setTooltip("Route dynamics to " + button.getButtonText());
        button.onClick = [this, buttonIndex]
        {
            if (! updatingControls)
                applyRoute(routingForButton[static_cast<std::size_t>(buttonIndex)]);
        };
    }

    setupDynamicsSlider(driveSlider, driveLabel, "DRIVE", 0.0, 24.0, 0.1, 0.0);
    setupDynamicsSlider(outputSlider, outputLabel, "OUT", -24.0, 24.0, 0.01, 0.0);
    driveSlider.textFromValueFunction = [](double value)
    {
        return juce::String(juce::roundToInt(value / 24.0 * 100.0)) + "%";
    };
    driveSlider.valueFromTextFunction = [](const juce::String& text)
    {
        return text.retainCharacters("0123456789+-.%").getDoubleValue() * 0.24;
    };
    outputSlider.textFromValueFunction = decibelText;
    driveSlider.onValueChange = [this] { applyDynamicsControl("SaturationDrive", driveSlider.getValue()); };
    outputSlider.onValueChange = [this] { applyDynamicsControl("OutputGain", outputSlider.getValue()); };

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

    for (auto* slider : { &frequencySlider, &gainSlider, &qSlider, &slopeSlider,
                          &thresholdSlider, &ratioSlider, &attackSlider, &releaseSlider,
                          &kneeSlider, &rangeSlider, &driveSlider, &outputSlider })
        slider->updateText();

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
    label.setColour(juce::Label::textColourId, juce::Colour(0xff5d6b7d));
    label.setFont(juce::Font { juce::FontOptions(9.0f) });

    slider.setSliderStyle(juce::Slider::RotaryVerticalDrag);
    slider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 58, 13);
    slider.setTitle(text + " control");
    slider.setDescription(text + " value. Drag to adjust or type an exact value in the text box.");
    slider.setWantsKeyboardFocus(true);
    slider.setColour(juce::Slider::textBoxTextColourId, juce::Colour(0xffc2d0de));
    slider.setColour(juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    slider.setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    slider.setColour(juce::Slider::rotarySliderOutlineColourId, juce::Colour(0xff263842));
    slider.setColour(juce::Slider::rotarySliderFillColourId, juce::Colour(0xff35d6c1));
    slider.setColour(juce::Slider::thumbColourId, juce::Colour(0xffe9f4f4));
}

void ControlStripComponent::setupPill(juce::TextButton& button)
{
    button.setClickingTogglesState(true);
    button.setWantsKeyboardFocus(false);
    button.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff1f2733));
    button.setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xff1d4a44));
    button.setColour(juce::TextButton::textColourOffId, juce::Colour(0xffa3b2c4));
    button.setColour(juce::TextButton::textColourOnId, juce::Colour(0xff8ff5e4));
    addAndMakeVisible(button);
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

void ControlStripComponent::mouseDown(const juce::MouseEvent& event)
{
    if (event.originalComponent == &identityDetailLabel)
    {
        const auto band = bandProvider.getVisualBandState(interactionController.getSelectedBand());

        if (band.isRegion && ! modeDetailText.isEmpty())
        {
            const auto font = identityDetailLabel.getFont();
            const auto fullWidth = juce::GlyphArrangement::getStringWidth(font, identityDetailLabel.getText());
            const auto modeWidth = juce::GlyphArrangement::getStringWidth(font, modeDetailText);
            const auto localX = static_cast<float>(event.getEventRelativeTo(&identityDetailLabel).x);

            if (localX >= fullWidth - modeWidth - 6.0f)
            {
                showDynamicsModeMenu();
                return;
            }
        }
    }

    if (event.mods.isRightButtonDown())
    {
        const auto selected = interactionController.getSelectedBand();

        if (selected >= 0)
        {
            if (! interactionController.isBandSelected(selected))
            {
                interactionController.selectBand(selected);
                interactionController.toggleBandSelection(selected);
            }

            showBandContextMenu(bandProvider, &interactionController, selected,
                                event.getScreenPosition());
        }
    }
}

void ControlStripComponent::showDynamicsModeMenu()
{
    static constexpr std::array<const char*, 3> modeNames { "Off", "DynEQ", "Full Dynamics" };

    const auto selected = interactionController.getSelectedBand();
    const auto current = selected >= 0 ? bandProvider.getVisualBandState(selected).dynamicsMode : 0;

    juce::PopupMenu menu;

    for (int mode = 0; mode < static_cast<int>(modeNames.size()); ++mode)
        menu.addItem(mode + 1, modeNames[static_cast<std::size_t>(mode)], true, current == mode);

    juce::Component::SafePointer<ControlStripComponent> safeThis(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&identityDetailLabel),
                       [safeThis](int result)
                       {
                           if (safeThis != nullptr && result > 0)
                               safeThis->selectDynamicsMode(result - 1);
                       });
}

void ControlStripComponent::setControlVisible(juce::Component& component, bool visible)
{
    component.setVisible(visible);
    component.setEnabled(visible);
}

void ControlStripComponent::placeKnob(juce::Slider& slider, juce::Label& label, int centreX)
{
    const auto centre = juce::roundToInt(static_cast<float>(centreX) * widthScale());
    slider.setBounds(centre - juce::roundToInt(30 * widthScale()), 0,
                     juce::roundToInt(60 * widthScale()), 94);
    label.setBounds(centre - juce::roundToInt(36 * widthScale()), 64,
                    juce::roundToInt(72 * widthScale()), 11);
}

void ControlStripComponent::paint(juce::Graphics& graphics)
{
    graphics.fillAll(juce::Colour(0xff161c25));

    for (int index = 0; index < separatorCount; ++index)
    {
        const auto separator = separatorBounds[static_cast<std::size_t>(index)];
        graphics.setColour(juce::Colour(0xff1f2733));
        graphics.drawVerticalLine(separator.getX(), static_cast<float>(separator.getY()),
                                  static_cast<float>(separator.getBottom()));
    }

    if (grMeterBounds.getWidth() > 0)
    {
        const auto selected = interactionController.getSelectedBand();
        const auto gr = selected >= 0 ? bandProvider.getVisualBandState(selected).gainReductionDb : 0.0f;
        auto track = grMeterBounds.toFloat();
        const auto amount = std::clamp(-gr / 10.0f, 0.0f, 1.0f);

        graphics.setColour(juce::Colour(0xff1a212c));
        graphics.fillRoundedRectangle(track, 2.0f);

        if (amount > 0.001f)
        {
            const auto fill = track.withHeight(track.getHeight() * amount);
            juce::ColourGradient gradient(juce::Colour(0xff5cf0db), fill.getX(), fill.getY(),
                                          juce::Colour(0xff38e0c8), fill.getX(), fill.getBottom(), false);
            graphics.setGradientFill(gradient);
            graphics.fillRoundedRectangle(fill, 2.0f);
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
    const auto sx = [this](float x) { return juce::roundToInt(x * widthScale()); };

    for (const float x : { 426.0f, 525.0f, 755.0f })
    {
        if (separatorCount < static_cast<int>(separatorBounds.size()))
            separatorBounds[static_cast<std::size_t>(separatorCount++)] =
                juce::Rectangle<int>(sx(x), 25, 1, 70);
    }

    identityLabel.setBounds(sx(14), 40, sx(140), 12);
    identityDetailLabel.setBounds(sx(14), 55, sx(210), 12);

    if (dynamicsVisible)
    {
        placeKnob(thresholdSlider, thresholdLabel, 144);

        if (fullVisible)
        {
            placeKnob(ratioSlider, ratioLabel, 196);
            placeKnob(attackSlider, attackLabel, 240);
            placeKnob(releaseSlider, releaseLabel, 292);
            placeKnob(kneeSlider, kneeLabel, 344);
        }
        else
        {
            placeKnob(rangeSlider, rangeLabel, 240);
        }

        grMeterBounds = juce::Rectangle<int>(sx(366), 24, sx(10), 72);
        grValueLabel.setBounds(sx(384), 34, sx(56), 22);
    }
    else if (band.isRegion)
    {
        placeKnob(frequencySlider, frequencyLabel, 144);
        placeKnob(qSlider, qLabel, 240);
        placeKnob(slopeSlider, slopeLabel, 344);
    }
    else
    {
        placeKnob(frequencySlider, frequencyLabel, 144);
        placeKnob(gainSlider, gainLabel, 196);
        placeKnob(qSlider, qLabel, 240);

        if (slopeIsRelevant(band.shape))
            placeKnob(slopeSlider, slopeLabel, 292);
    }

    if (band.isRegion)
    {
        staticLabel.setBounds(sx(438), 56, sx(56), 12);
        placeKnob(gainSlider, gainLabel, 498);
    }
    else
    {
        shapeLabel.setBounds(sx(438), 56, sx(56), 12);
        shapeSelector.setBounds(sx(470), 51, sx(84), 20);
    }

    saturationLabel.setBounds(sx(540), 56, sx(64), 12);
    saturationModelButtons[0].setBounds(sx(594), 52, sx(34), 18);
    saturationModelButtons[1].setBounds(sx(631), 52, sx(34), 18);
    saturationModelButtons[2].setBounds(sx(668), 52, sx(37), 18);

    placeKnob(driveSlider, driveLabel, 730);

    if (band.isRegion)
    {
        routeLabel.setBounds(sx(768), 56, sx(40), 12);
        routeButtons[0].setBounds(sx(803), 52, sx(31), 18);
        routeButtons[1].setBounds(sx(837), 52, sx(25), 18);
        routeButtons[2].setBounds(sx(865), 52, sx(36), 18);
    }

    placeKnob(outputSlider, outputLabel, 920);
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

std::array<juce::Component*, 38> ControlStripComponent::adjustableControls()
{
    return {
        &shapeSelector, &shapeLabel,
        &frequencySlider, &frequencyLabel,
        &gainSlider, &gainLabel,
        &qSlider, &qLabel,
        &slopeSlider, &slopeLabel,
        &thresholdSlider, &thresholdLabel,
        &ratioSlider, &ratioLabel,
        &attackSlider, &attackLabel,
        &releaseSlider, &releaseLabel,
        &kneeSlider, &kneeLabel,
        &rangeSlider, &rangeLabel,
        &grValueLabel,
        &staticLabel,
        &saturationLabel, &saturationModelButtons[0], &saturationModelButtons[1],
        &saturationModelButtons[2], &driveSlider, &driveLabel,
        &routeLabel, &routeButtons[0], &routeButtons[1], &routeButtons[2],
        &outputSlider, &outputLabel
    };
}

void ControlStripComponent::clearSelectionDisplay(const std::array<juce::Component*, 38>& controls)
{
    identityLabel.setText("NO BAND SELECTED", juce::dontSendNotification);
    identityDetailLabel.setText("", juce::dontSendNotification);
    modeDetailText = {};
    shapeSelector.setSelectedItemIndex(-1, juce::dontSendNotification);

    for (auto* component : controls)
        setControlVisible(*component, false);

    if (layoutSignature != 0)
    {
        layoutSignature = 0;
        resized();
    }
}

void ControlStripComponent::refreshIdentityAndMode(const BandVisualState& band,
                                                   int primary,
                                                   int selectedCount)
{
    const auto typeName = band.isRegion ? "REGION" : shapeName(band.shape).toUpperCase();
    modeDetailText = band.isRegion ? modeDetailName(band.dynamicsMode) : juce::String();

    if (selectedCount == 1)
    {
        identityLabel.setText("BAND " + juce::String(primary + 1) + " " + utf8("\xC2\xB7") + " " + typeName,
                              juce::dontSendNotification);
        identityDetailLabel.setText(band.isRegion
                                        ? frequencyText(band.lowFrequencyHz) + " - "
                                              + frequencyText(band.highFrequencyHz)
                                              + " " + utf8("\xC2\xB7") + " " + modeDetailText
                                        : frequencyText(band.frequencyHz) + " / "
                                              + juce::String(band.gainDb, 1) + " dB",
                                    juce::dontSendNotification);
    }
    else
    {
        identityLabel.setText(juce::String(selectedCount) + " BANDS SELECTED",
                              juce::dontSendNotification);
        identityDetailLabel.setText("RELATIVE / EXACT", juce::dontSendNotification);
        modeDetailText = {};
    }

    shapeSelector.setSelectedItemIndex(static_cast<int>(band.shape), juce::dontSendNotification);
    frequencyLabel.setText(band.isRegion ? "LOW" : "FREQ", juce::dontSendNotification);
    qLabel.setText(band.isRegion ? "HIGH" : "Q", juce::dontSendNotification);
}

void ControlStripComponent::configureFrequencyAndQControls(const BandVisualState& band)
{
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
}

void ControlStripComponent::updateControlValues(const BandVisualState& band)
{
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

    grValueLabel.setText(decibelText(band.gainReductionDb) + "\nGR",
                         juce::dontSendNotification);

    for (int buttonIndex = 0; buttonIndex < static_cast<int>(saturationModelButtons.size()); ++buttonIndex)
    {
        const auto model = saturationModelForButton[static_cast<std::size_t>(buttonIndex)];
        saturationModelButtons[static_cast<std::size_t>(buttonIndex)].setToggleState(
            band.saturationEnabled && band.saturationModel == model, juce::dontSendNotification);
        saturationModelButtons[static_cast<std::size_t>(buttonIndex)].setColour(
            juce::TextButton::buttonOnColourId,
            band.saturationEnabled && band.saturationModel == model
                ? juce::Colour(0xff1d4a44) : juce::Colour(0xff1f2733));
    }

    for (int buttonIndex = 0; buttonIndex < static_cast<int>(routeButtons.size()); ++buttonIndex)
        routeButtons[static_cast<std::size_t>(buttonIndex)].setToggleState(
            band.routing == routingForButton[static_cast<std::size_t>(buttonIndex)],
            juce::dontSendNotification);

    if (! driveSlider.isMouseButtonDown())
        driveSlider.setValue(band.saturationDriveDb, juce::dontSendNotification);
    if (! outputSlider.isMouseButtonDown())
        outputSlider.setValue(band.outputGainDb, juce::dontSendNotification);
}

void ControlStripComponent::updateControlVisibility(const BandVisualState& band)
{
    const auto dynamicsVisible = band.isRegion && band.dynamicsMode != 0;
    const auto fullVisible = band.isRegion && band.dynamicsMode == 2;
    const auto regionStatic = band.isRegion && band.dynamicsMode == 0;

    setControlVisible(shapeSelector, ! band.isRegion);
    setControlVisible(shapeLabel, ! band.isRegion);
    setControlVisible(frequencySlider, ! band.isRegion || regionStatic);
    setControlVisible(frequencyLabel, ! band.isRegion || regionStatic);
    setControlVisible(gainSlider, ! band.isRegion || regionStatic || gainIsRelevant(band.shape));
    setControlVisible(gainLabel, ! band.isRegion || regionStatic || gainIsRelevant(band.shape));
    setControlVisible(qSlider, ! band.isRegion || regionStatic);
    setControlVisible(qLabel, ! band.isRegion || regionStatic);
    setControlVisible(slopeSlider, band.isRegion ? regionStatic : slopeIsRelevant(band.shape));
    setControlVisible(slopeLabel, band.isRegion ? regionStatic : slopeIsRelevant(band.shape));

    setControlVisible(thresholdSlider, dynamicsVisible);
    setControlVisible(thresholdLabel, dynamicsVisible);
    setControlVisible(rangeSlider, dynamicsVisible && ! fullVisible);
    setControlVisible(rangeLabel, dynamicsVisible && ! fullVisible);
    setControlVisible(ratioSlider, fullVisible);
    setControlVisible(ratioLabel, fullVisible);
    setControlVisible(attackSlider, fullVisible);
    setControlVisible(attackLabel, fullVisible);
    setControlVisible(releaseSlider, fullVisible);
    setControlVisible(releaseLabel, fullVisible);
    setControlVisible(kneeSlider, fullVisible);
    setControlVisible(kneeLabel, fullVisible);
    setControlVisible(grValueLabel, dynamicsVisible);
    setControlVisible(staticLabel, band.isRegion);
    setControlVisible(saturationLabel, true);
    setControlVisible(driveSlider, true);
    setControlVisible(driveLabel, true);
    for (auto& button : saturationModelButtons)
        setControlVisible(button, true);
    setControlVisible(routeLabel, band.isRegion);
    for (auto& button : routeButtons)
        setControlVisible(button, band.isRegion);
    setControlVisible(outputSlider, true);
    setControlVisible(outputLabel, true);
}

void ControlStripComponent::updateLayoutForBand(const BandVisualState& band)
{
    const auto signature = 1
                           | (band.isRegion ? 2 : 0)
                           | (band.dynamicsMode << 2)
                           | (static_cast<int>(band.shape) << 4);

    if (layoutSignature != signature)
    {
        layoutSignature = signature;
        resized();
    }
}

void ControlStripComponent::refresh()
{
    const auto primary = interactionController.getSelectedBand();
    const auto selectedCount = countSelectedBands();
    const auto hasSelection = primary >= 0 && selectedCount > 0;
    const auto controls = adjustableControls();

    updatingControls = true;

    if (! hasSelection)
    {
        clearSelectionDisplay(controls);
        updatingControls = false;
        repaint();
        return;
    }

    const auto band = bandProvider.getVisualBandState(primary);
    refreshIdentityAndMode(band, primary, selectedCount);
    configureFrequencyAndQControls(band);
    updateControlValues(band);
    updateControlVisibility(band);
    updateLayoutForBand(band);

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

void ControlStripComponent::applyRoute(int routing)
{
    if (updatingControls)
        return;

    applyDynamicsControl("Routing", static_cast<double>(routing));
}
}
