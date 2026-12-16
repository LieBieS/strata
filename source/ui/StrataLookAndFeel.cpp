#include "StrataLookAndFeel.h"

namespace strata
{
namespace
{
const juce::Colour canvasBackground { 0xff131820 };
const juce::Colour panelBackground { 0xff161c25 };
const juce::Colour controlBackground { 0xff1f2733 };
const juce::Colour controlBorder { 0xff2c3849 };
const juce::Colour accent { 0xff16f0d8 };
const juce::Colour activeFill { 0xff1d4a44 };
const juce::Colour textMuted { 0xff8593a5 };
const juce::Colour textStrong { 0xffdde8f2 };
}

StrataLookAndFeel::StrataLookAndFeel()
{
    setColour(juce::Slider::rotarySliderOutlineColourId, juce::Colour(0xff1a212c));
    setColour(juce::Slider::rotarySliderFillColourId, accent);
    setColour(juce::Slider::thumbColourId, accent);
    setColour(juce::Slider::textBoxTextColourId, textStrong);
    setColour(juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour(juce::ComboBox::backgroundColourId, controlBackground);
    setColour(juce::ComboBox::textColourId, textStrong);
    setColour(juce::ComboBox::outlineColourId, controlBorder);
    setColour(juce::ComboBox::arrowColourId, textMuted);
    setColour(juce::PopupMenu::backgroundColourId, panelBackground);
    setColour(juce::PopupMenu::textColourId, textStrong);
    setColour(juce::PopupMenu::highlightedBackgroundColourId, activeFill);
    setColour(juce::PopupMenu::highlightedTextColourId, juce::Colour(0xff8ff5e4));
}



juce::Slider::SliderLayout StrataLookAndFeel::getSliderLayout(juce::Slider& slider)
{
    if (slider.getSliderStyle() == juce::Slider::RotaryVerticalDrag
        && slider.getTextBoxPosition() == juce::Slider::TextBoxBelow)
    {
        juce::Slider::SliderLayout layout;
        auto local = slider.getLocalBounds();
        layout.sliderBounds = local.withY(12).withHeight(52);
        layout.textBoxBounds = local.withY(65).withHeight(13)
                                    .withSizeKeepingCentre(juce::jmin(58, local.getWidth()), 13);
        return layout;
    }

    return LookAndFeel_V4::getSliderLayout(slider);
}

void StrataLookAndFeel::drawLinearSlider(juce::Graphics& graphics,
                                         int x, int y, int width, int height,
                                         float sliderPos,
                                         float minSliderPos,
                                         float maxSliderPos,
                                         juce::Slider::SliderStyle style,
                                         juce::Slider& slider)
{
    juce::ignoreUnused(sliderPos, minSliderPos, maxSliderPos, style);

    const auto bounds = juce::Rectangle<float>(static_cast<float>(x), static_cast<float>(y),
                                               static_cast<float>(width), static_cast<float>(height));
    const auto alpha = slider.isEnabled() ? 1.0f : 0.42f;
    graphics.setColour(juce::Colour(0xff1a212c).withAlpha(alpha));
    graphics.fillRoundedRectangle(bounds, bounds.getHeight() * 0.5f);
    graphics.setColour(juce::Colour(0xff273241).withAlpha(alpha));
    graphics.drawRoundedRectangle(bounds.reduced(0.5f), bounds.getHeight() * 0.5f, 1.0f);

    const auto text = slider.textFromValueFunction != nullptr
                      ? slider.textFromValueFunction(slider.getValue())
                      : juce::String(slider.getValue(), 1);
    graphics.setColour(juce::Colour(0xffd7e2ec).withAlpha(alpha));
    graphics.setFont(juce::Font { juce::FontOptions(9.0f, juce::Font::bold) });
    graphics.drawText(text, bounds.toNearestInt(), juce::Justification::centred, false);
}

void StrataLookAndFeel::drawRotarySlider(juce::Graphics& graphics,
                                         int x, int y, int width, int height,
                                         float sliderPosProportional,
                                         float rotaryStartAngle,
                                         float rotaryEndAngle,
                                         juce::Slider& slider)
{
    auto bounds = juce::Rectangle<float>(static_cast<float>(x), static_cast<float>(y),
                                         static_cast<float>(width), static_cast<float>(height));
    const auto centre = bounds.getCentre();
    const auto radius = juce::jmin(16.0f, juce::jmin(bounds.getWidth(), bounds.getHeight()) * 0.5f);
    const auto angle = rotaryStartAngle
                       + sliderPosProportional * (rotaryEndAngle - rotaryStartAngle);
    const auto alpha = slider.isEnabled() ? 1.0f : 0.38f;

    graphics.setColour(juce::Colour(0xff0b1117).withAlpha(0.72f * alpha));
    graphics.fillEllipse(centre.x - radius - 1.0f, centre.y - radius - 1.0f,
                         radius * 2.0f + 2.0f, radius * 2.0f + 2.0f);
    juce::ColourGradient knobFace(juce::Colour(0xff242e3c).withAlpha(alpha), centre.x, centre.y - radius,
                                  juce::Colour(0xff1d2632).withAlpha(alpha), centre.x, centre.y + radius, false);
    graphics.setGradientFill(knobFace);
    graphics.fillEllipse(centre.x - radius, centre.y - radius, radius * 2.0f, radius * 2.0f);
    graphics.setColour(juce::Colour(0xff304050).withAlpha(alpha));
    graphics.drawEllipse(centre.x - radius, centre.y - radius, radius * 2.0f, radius * 2.0f, 1.0f);
    graphics.setColour(juce::Colour(0xff0f151c).withAlpha(0.8f * alpha));
    graphics.drawEllipse(centre.x - radius + 1.0f, centre.y - radius + 1.0f,
                         radius * 2.0f - 2.0f, radius * 2.0f - 2.0f, 1.0f);

    if (slider.isEnabled())
    {
        const auto needleLength = radius - 4.0f;
        const auto tip = juce::Point<float>(centre.x + needleLength * std::cos(angle - juce::MathConstants<float>::halfPi),
                                            centre.y + needleLength * std::sin(angle - juce::MathConstants<float>::halfPi));

        juce::Path needle;
        needle.startNewSubPath(centre.x, centre.y);
        needle.lineTo(tip.x, tip.y);
        graphics.setColour(accent.withAlpha(alpha));
        graphics.strokePath(needle, juce::PathStrokeType(1.8f, juce::PathStrokeType::curved,
                                                        juce::PathStrokeType::rounded));
        graphics.setColour(juce::Colour(0xffd9fffb).withAlpha(0.8f * alpha));
        graphics.fillEllipse(centre.x - 1.4f, centre.y - 1.4f, 2.8f, 2.8f);
    }
}

void StrataLookAndFeel::drawPill(juce::Graphics& graphics,
                                 juce::Rectangle<float> bounds,
                                 const juce::Colour& fill,
                                 bool active,
                                 bool enabled) const
{
    graphics.setColour(enabled ? fill : juce::Colour(0xff1a212c));
    graphics.fillRoundedRectangle(bounds, bounds.getHeight() * 0.5f);

    if (active)
    {
        graphics.setColour(enabled ? juce::Colour(0x6638e0c8) : juce::Colour(0x221f2733));
        graphics.drawRoundedRectangle(bounds.reduced(0.5f), bounds.getHeight() * 0.5f, 1.0f);
    }
}

void StrataLookAndFeel::drawButtonBackground(juce::Graphics& graphics,
                                             juce::Button& button,
                                             const juce::Colour& backgroundColour,
                                             bool shouldDrawButtonAsHighlighted,
                                             bool shouldDrawButtonAsDown)
{
    const auto bounds = button.getLocalBounds().toFloat().reduced(0.5f);
    const auto active = button.getToggleState() || shouldDrawButtonAsDown;
    auto fill = active ? button.findColour(juce::TextButton::buttonOnColourId)
                       : backgroundColour.withAlpha(button.isEnabled() ? 1.0f : 0.55f);

    if (shouldDrawButtonAsHighlighted && ! active)
        fill = fill.brighter(0.08f);

    drawPill(graphics, bounds, fill, active, button.isEnabled());
}

void StrataLookAndFeel::drawToggleButton(juce::Graphics& graphics,
                                         juce::ToggleButton& button,
                                         bool shouldDrawButtonAsHighlighted,
                                         bool shouldDrawButtonAsDown)
{
    const auto bounds = button.getLocalBounds().toFloat().reduced(0.5f);
    const auto active = button.getToggleState() || shouldDrawButtonAsDown;
    auto fill = active ? button.findColour(juce::TextButton::buttonOnColourId)
                       : button.findColour(juce::TextButton::buttonColourId);

    if (shouldDrawButtonAsHighlighted && ! active)
        fill = fill.brighter(0.08f);

    drawPill(graphics, bounds, fill.withAlpha(button.isEnabled() ? 1.0f : 0.55f), active, button.isEnabled());
}

void StrataLookAndFeel::drawComboBox(juce::Graphics& graphics,
                                     int width, int height, bool isButtonDown,
                                     int buttonX, int buttonY, int buttonW, int buttonH,
                                     juce::ComboBox& box)
{
    auto bounds = juce::Rectangle<float>(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height));
    auto fill = box.findColour(juce::ComboBox::backgroundColourId);

    if (isButtonDown)
        fill = fill.brighter(0.10f);

    drawPill(graphics, bounds.reduced(0.5f), fill.withAlpha(box.isEnabled() ? 1.0f : 0.55f), false, box.isEnabled());

    const auto arrowX = static_cast<float>(buttonX + buttonW) - 11.0f;
    const auto arrowY = static_cast<float>(buttonY + buttonH) * 0.5f;
    juce::Path arrow;
    arrow.addTriangle(arrowX, arrowY - 3.0f, arrowX + 5.0f, arrowY - 3.0f, arrowX + 2.5f, arrowY + 2.0f);
    arrow.closeSubPath();
    graphics.setColour(box.findColour(juce::ComboBox::arrowColourId));
    graphics.fillPath(arrow);
}


juce::Label* StrataLookAndFeel::createSliderTextBox(juce::Slider& slider)
{
    auto* label = LookAndFeel_V4::createSliderTextBox(slider);
    label->setFont(juce::Font { juce::FontOptions(8.4f, juce::Font::bold) });
    return label;
}

juce::Font StrataLookAndFeel::getTextButtonFont(juce::TextButton&, int)
{
    return juce::Font { juce::FontOptions(9.2f, juce::Font::bold) };
}

juce::Font StrataLookAndFeel::getComboBoxFont(juce::ComboBox&)
{
    return juce::Font { juce::FontOptions(9.0f) };
}

juce::Font StrataLookAndFeel::getPopupMenuFont()
{
    return juce::Font { juce::FontOptions(10.0f) };
}

StrataLookAndFeel& sharedStrataLookAndFeel() noexcept
{
    static StrataLookAndFeel lookAndFeel;
    return lookAndFeel;
}
}
