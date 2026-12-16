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
    if (slider.getSliderStyle() == juce::Slider::LinearHorizontal
        && slider.getTextBoxPosition() == juce::Slider::NoTextBox)
    {
        juce::Slider::SliderLayout layout;
        layout.sliderBounds = slider.getLocalBounds();
        return layout;
    }

    if (slider.getSliderStyle() == juce::Slider::RotaryVerticalDrag
        && slider.getTextBoxPosition() == juce::Slider::TextBoxBelow)
    {
        juce::Slider::SliderLayout layout;
        auto local = slider.getLocalBounds();
        layout.sliderBounds = local.withY(18).withHeight(52);
        layout.textBoxBounds = local.withY(80).withHeight(13)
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

    const auto text = slider.textFromValueFunction != nullptr
                      ? slider.textFromValueFunction(slider.getValue())
                      : juce::String(slider.getValue(), 1);
    graphics.setColour(juce::Colour(0xff9fadc0).withAlpha(alpha));
    graphics.setFont(juce::Font { juce::FontOptions(11.0f) });
    graphics.drawText(text, bounds.toNearestInt(), juce::Justification::centred, false);
}

namespace
{
void fillArrowHead(juce::Graphics& graphics, juce::Point<float> tip,
                   juce::Point<float> direction, float size)
{
    const auto length = std::sqrt(direction.x * direction.x + direction.y * direction.y);
    const auto unit = length > 0.0001f ? direction / length : juce::Point<float>(1.0f, 0.0f);
    const auto perpendicular = juce::Point<float>(-unit.y, unit.x);
    juce::Path head;
    head.addTriangle(tip,
                     tip - unit * size + perpendicular * size * 0.62f,
                     tip - unit * size - perpendicular * size * 0.62f);
    graphics.fillPath(head);
}

void drawCurvedArrow(juce::Graphics& graphics, juce::Rectangle<float> bounds,
                     bool counterClockwise)
{
    const auto centre = bounds.getCentre();
    constexpr float radius = 6.0f;
    const auto degrees = [](float value) { return juce::degreesToRadians(value); };

    // Undo opens upper-right with the head at top pointing left; redo mirrors it.
    const float arcStart = degrees(counterClockwise ? 340.0f : 60.0f);
    const float arcSweep = degrees(320.0f);
    const float headAngle = degrees(counterClockwise ? 272.0f : 268.0f);

    juce::Path arc;
    const int segments = 28;

    for (int segment = 0; segment <= segments; ++segment)
    {
        const auto angle = arcStart + arcSweep * static_cast<float>(segment) / segments;
        const auto point = centre + juce::Point<float>(std::cos(angle) * radius,
                                                       std::sin(angle) * radius);

        if (segment == 0)
            arc.startNewSubPath(point);
        else
            arc.lineTo(point);
    }

    juce::PathStrokeType stroke(1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
    graphics.strokePath(arc, stroke);

    const auto tip = centre + juce::Point<float>(std::cos(headAngle) * radius,
                                                 std::sin(headAngle) * radius);
    const auto tangent = counterClockwise
                         ? juce::Point<float>(std::sin(headAngle), -std::cos(headAngle))
                         : juce::Point<float>(-std::sin(headAngle), std::cos(headAngle));
    fillArrowHead(graphics, tip + tangent * 0.4f, tangent, 4.6f);
}

void drawGearGlyph(juce::Graphics& graphics, juce::Rectangle<float> bounds)
{
    const auto centre = bounds.getCentre();
    constexpr float radius = 5.4f;

    juce::Path outline;
    outline.addEllipse(centre.x - radius, centre.y - radius, radius * 2.0f, radius * 2.0f);
    juce::PathStrokeType stroke(1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
    graphics.strokePath(outline, stroke);

    juce::Path teeth;

    for (int tooth = 0; tooth < 8; ++tooth)
    {
        const auto angle = juce::degreesToRadians(static_cast<float>(tooth) * 45.0f);
        const auto inner = centre + juce::Point<float>(std::cos(angle) * (radius - 0.6f),
                                                       std::sin(angle) * (radius - 0.6f));
        const auto outer = centre + juce::Point<float>(std::cos(angle) * (radius + 1.9f),
                                                       std::sin(angle) * (radius + 1.9f));
        teeth.startNewSubPath(inner);
        teeth.lineTo(outer);
    }

    graphics.strokePath(teeth, juce::PathStrokeType(1.3f, juce::PathStrokeType::mitered,
                                                  juce::PathStrokeType::rounded));

    juce::Path centreHole;
    centreHole.addEllipse(centre.x - 1.6f, centre.y - 1.6f, 3.2f, 3.2f);
    graphics.fillPath(centreHole);
}
}

void StrataLookAndFeel::drawButtonText(juce::Graphics& graphics,
                                       juce::TextButton& button,
                                       bool shouldDrawButtonAsHighlighted,
                                       bool shouldDrawButtonAsDown)
{
    const auto name = button.getName();

    if (name == "strata.icon.undo" || name == "strata.icon.redo"
        || name == "strata.icon.gear")
    {
        auto colour = button.findColour(button.isEnabled()
                                        ? (button.getToggleState() || shouldDrawButtonAsDown
                                               ? juce::TextButton::textColourOnId
                                               : juce::TextButton::textColourOffId)
                                        : juce::TextButton::textColourOffId);

        if (! button.isEnabled())
            colour = colour.withAlpha(0.35f);

        graphics.setColour(colour);
        const auto area = button.getLocalBounds().toFloat().reduced(5.0f);

        if (name == "strata.icon.undo")
            drawCurvedArrow(graphics, area, true);
        else if (name == "strata.icon.redo")
            drawCurvedArrow(graphics, area, false);
        else
            drawGearGlyph(graphics, area);

        return;
    }

    LookAndFeel_V4::drawButtonText(graphics, button, shouldDrawButtonAsHighlighted,
                                   shouldDrawButtonAsDown);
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
    const auto radius = juce::jmin(17.0f, juce::jmin(bounds.getWidth(), bounds.getHeight()) * 0.5f);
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
    label->setFont(juce::Font { juce::FontOptions(9.0f) });
    return label;
}

juce::Font StrataLookAndFeel::getTextButtonFont(juce::TextButton&, int buttonHeight)
{
    return juce::Font { juce::FontOptions(juce::jlimit(8.0f, 11.0f,
                                                     static_cast<float>(buttonHeight) * 0.55f)) };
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
