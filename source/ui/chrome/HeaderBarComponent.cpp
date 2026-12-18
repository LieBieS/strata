#include "HeaderBarComponent.h"
#include "../StrataLookAndFeel.h"

namespace strata
{
HeaderBarComponent::HeaderBarComponent(WorkflowController& controllerToUse)
    : controller(controllerToUse)
{
    setLookAndFeel(&sharedStrataLookAndFeel());
    setOpaque(false);

    for (auto* button : { &presetNameButton, &compareAButton, &compareBButton,
                          &undoButton, &redoButton, &presetsButton, &optionsButton })
        setupButton(*button);

    // The bundled font has no arrow/gear glyphs, so these buttons draw vector
    // icons via StrataLookAndFeel::drawButtonText instead of text.
    undoButton.setName("strata.icon.undo");
    undoButton.setButtonText(juce::String());
    redoButton.setName("strata.icon.redo");
    redoButton.setButtonText(juce::String());
    optionsButton.setName("strata.icon.gear");
    optionsButton.setButtonText(juce::String());

    compareAButton.setClickingTogglesState(true);
    compareAButton.setRadioGroupId(7201);
    compareBButton.setClickingTogglesState(true);
    compareBButton.setRadioGroupId(7201);
    compareAButton.setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xff1d4a44));
    compareBButton.setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xff1d4a44));
    compareAButton.setColour(juce::TextButton::textColourOnId, juce::Colour(0xff8ff5e4));
    compareBButton.setColour(juce::TextButton::textColourOnId, juce::Colour(0xff8ff5e4));

    presetNameButton.onClick = [this] { showPresetMenu(&presetNameButton); };
    presetsButton.onClick = [this] { showPresetMenu(&presetsButton); };
    optionsButton.onClick = [this] { showOptionsMenu(); };
    compareAButton.onClick = [this]
    {
        if (controller.getActiveCompareSlot() != 0)
            controller.toggleAB();
        refresh();
    };
    compareBButton.onClick = [this]
    {
        if (controller.getActiveCompareSlot() != 1)
            controller.toggleAB();
        refresh();
    };
    undoButton.onClick = [this]
    {
        controller.undo();
        refresh();
    };
    redoButton.onClick = [this]
    {
        controller.redo();
        refresh();
    };

    refresh();
}

void HeaderBarComponent::setupButton(juce::TextButton& button)
{
    button.setWantsKeyboardFocus(false);
    button.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff1f2733));
    button.setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xff1d4a44));
    button.setColour(juce::TextButton::textColourOffId, juce::Colour(0xff8593a5));
    button.setColour(juce::TextButton::textColourOnId, juce::Colour(0xff8ff5e4));
    addAndMakeVisible(button);
}

void HeaderBarComponent::paint(juce::Graphics& graphics)
{
    const auto width = static_cast<float>(getWidth());
    const auto height = static_cast<float>(getHeight());
    juce::Path header;
    header.startNewSubPath(8.0f, 0.0f);
    header.lineTo(width - 8.0f, 0.0f);
    header.cubicTo(width - 3.6f, 0.0f, width, 3.6f, width, 8.0f);
    header.lineTo(width, height);
    header.lineTo(0.0f, height);
    header.lineTo(0.0f, 8.0f);
    header.cubicTo(0.0f, 3.6f, 3.6f, 0.0f, 8.0f, 0.0f);
    header.closeSubPath();

    graphics.setColour(juce::Colour(0xff161c25));
    graphics.fillPath(header);
    graphics.setFont(juce::Font { juce::FontOptions(13.0f, juce::Font::bold) });
    const std::array<juce::String, 6> logoLetters { "S", "T", "R", "A", "T", "A" };
    const std::array<int, 6> logoX { 20, 34, 48, 62, 77, 91 };
    const std::array<juce::Colour, 6> logoColours {
        juce::Colour(0xffdde8f2), juce::Colour(0xffdde8f2), juce::Colour(0xffdde8f2),
        juce::Colour(0xffdde8f2), juce::Colour(0xff16f0d8), juce::Colour(0xff16f0d8)
    };

    for (std::size_t index = 0; index < logoLetters.size(); ++index)
    {
        graphics.setColour(logoColours[index]);
        graphics.drawText(logoLetters[index], logoX[index], 12, 12, 16,
                          juce::Justification::centred, false);
    }

    if (! dividerBounds.isEmpty())
    {
        graphics.setColour(juce::Colour(0xff3d4757));
        graphics.drawVerticalLine(dividerBounds.getX(), static_cast<float>(dividerBounds.getY()),
                                  static_cast<float>(dividerBounds.getBottom()));
    }
}

void HeaderBarComponent::resized()
{
    if (getWidth() >= 1100)
    {
        presetNameButton.setBounds(118, 9, 158, 24);
        compareAButton.setBounds(315, 9, 28, 24);
        compareBButton.setBounds(364, 9, 28, 24);
        undoButton.setBounds(417, 9, 30, 24);
        redoButton.setBounds(469, 9, 30, 24);
        presetsButton.setBounds(1060, 9, 72, 24);
        optionsButton.setBounds(1141, 9, 27, 24);
        dividerBounds = juce::Rectangle<int>(294, 14, 1, 16);
        return;
    }

    auto area = getLocalBounds().reduced(14, 0);
    area.removeFromLeft(110);
    area.removeFromLeft(12);

    presetNameButton.setBounds(area.removeFromLeft(110).reduced(0, 8));
    area.removeFromLeft(8);
    compareAButton.setBounds(area.removeFromLeft(28).reduced(0, 8));
    area.removeFromLeft(6);
    compareBButton.setBounds(area.removeFromLeft(28).reduced(0, 8));
    area.removeFromLeft(6);
    undoButton.setBounds(area.removeFromLeft(30).reduced(0, 8));
    area.removeFromLeft(6);
    redoButton.setBounds(area.removeFromLeft(30).reduced(0, 8));

    auto right = getLocalBounds().reduced(14, 0);
    optionsButton.setBounds(right.removeFromRight(27).reduced(0, 8));
    right.removeFromRight(8);
    presetsButton.setBounds(right.removeFromRight(72).reduced(0, 8));
    dividerBounds = {};
}

void HeaderBarComponent::refresh()
{
    const auto presetName = controller.getCurrentPresetName();
    presetNameButton.setButtonText(presetName.isNotEmpty() ? presetName : "Untitled");
    presetNameButton.setTooltip("Current preset. Click to browse presets.");

    const auto activeSlot = controller.getActiveCompareSlot();
    compareAButton.setToggleState(activeSlot == 0, juce::dontSendNotification);
    compareBButton.setToggleState(activeSlot == 1, juce::dontSendNotification);
    compareAButton.setTooltip("Compare slot A" + juce::String(activeSlot == 0 ? " (active)" : ""));
    compareBButton.setTooltip("Compare slot B" + juce::String(activeSlot == 1 ? " (active)" : ""));

    undoButton.setEnabled(controller.canUndo());
    redoButton.setEnabled(controller.canRedo());
    undoButton.setTooltip(controller.canUndo() ? "Undo " + controller.getUndoDescription()
                                               : "Nothing to undo");
    redoButton.setTooltip(controller.canRedo() ? "Redo " + controller.getRedoDescription()
                                               : "Nothing to redo");
    optionsButton.setTooltip(controller.getProcessingModeStatus());
}

void HeaderBarComponent::showPresetMenu(juce::Component* target)
{
    controller.scanPresets();
    const auto& presets = controller.getPresetList();
    std::vector<juce::File> files;
    juce::PopupMenu factoryMenu;
    juce::PopupMenu userMenu;

    for (const auto& preset : presets)
    {
        files.push_back(preset.file);
        const auto itemId = static_cast<int>(files.size());
        auto& menu = preset.factory ? factoryMenu : userMenu;
        menu.addItem(itemId, preset.name);
    }

    juce::PopupMenu menu;
    menu.addItem(900, juce::String(juce::CharPointer_UTF8("Save current as user preset\xE2\x80\xA6")));
    menu.addSeparator();
    factoryMenu.addSeparator();
    userMenu.addSeparator();
    menu.addSubMenu("Factory", factoryMenu);
    menu.addSubMenu("User", userMenu);

    juce::Component::SafePointer<HeaderBarComponent> safeThis(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(target),
                       [safeThis, files](int result)
                       {
                           if (safeThis == nullptr)
                               return;

                           if (result == 900)
                           {
                               safeThis->saveAutomaticallyNamedPreset();
                               return;
                           }

                           if (result <= 0 || result > static_cast<int>(files.size()))
                               return;

                           const auto loadResult = safeThis->controller.loadPreset(files[static_cast<std::size_t>(result - 1)]);

                           if (loadResult.failed())
                               safeThis->presetNameButton.setButtonText("Preset error");

                           safeThis->refresh();
                       });
}

void HeaderBarComponent::saveAutomaticallyNamedPreset()
{
    controller.scanPresets();
    auto userPresetCount = 0;

    for (const auto& preset : controller.getPresetList())
        if (! preset.factory)
            ++userPresetCount;

    auto name = "User Preset " + juce::String(userPresetCount + 1);
    auto suffix = userPresetCount + 1;
    auto nameInUse = true;

    while (nameInUse)
    {
        nameInUse = false;

        for (const auto& preset : controller.getPresetList())
            if (! preset.factory && preset.name == name)
                nameInUse = true;

        if (nameInUse)
            name = "User Preset " + juce::String(++suffix);
    }

    const auto result = controller.saveUserPreset(name);

    if (result.failed())
        presetNameButton.setButtonText("Save failed");

    refresh();
}

void HeaderBarComponent::showOptionsMenu()
{
    juce::PopupMenu menu;
    menu.addItem(1, "Bypass", true, controller.isBypassed());
    menu.addItem(2, "Gain-match bypass", true, controller.isGainMatchBypassEnabled());
    menu.addItem(3, "Emphasise post analyser", true, controller.isAnalyserPostEnabled());
    menu.addSeparator();
    menu.addItem(4, controller.getProcessingModeStatus(), false);

    juce::PopupMenu resolutionMenu;
    static constexpr std::array<const char*, 3> resolutionNames { "1025 taps", "2049 taps", "4097 taps" };
    const auto resolution = juce::jlimit(0, 2, controller.getLinearPhaseResolution());

    for (int index = 0; index < static_cast<int>(resolutionNames.size()); ++index)
        resolutionMenu.addItem(20 + index, resolutionNames[static_cast<std::size_t>(index)],
                               true, resolution == index);

    menu.addSubMenu("Linear Phase Resolution", resolutionMenu);
    menu.addItem(5, "CPU " + juce::String(controller.getCpuLoadPercentage(), 1) + "%", false);
    menu.addItem(6, "Latency " + juce::String(controller.getLatencySampleCount()) + " samples", false);
    menu.addItem(7, "Oversampling " + juce::String(controller.getOversamplingFactor()) + "x"
                      + juce::String("  (per-band, right-click a band)"), false);
    menu.addSeparator();
    menu.addItem(8, "Shortcuts and gestures");

    juce::Component::SafePointer<HeaderBarComponent> safeThis(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&optionsButton),
                       [safeThis](int result)
                       {
                           if (safeThis != nullptr)
                               safeThis->applyOptionsMenuAction(result);
                       });
}

void HeaderBarComponent::applyOptionsMenuAction(int result)
{
    if (result == 1)
        controller.setBypassed(! controller.isBypassed());
    else if (result == 2)
        controller.setGainMatchBypass(! controller.isGainMatchBypassEnabled());
    else if (result == 3)
        controller.setAnalyserPost(! controller.isAnalyserPostEnabled());
    else if (result == 8)
    {
        if (onShortcutListRequested != nullptr)
            onShortcutListRequested();
    }
    else if (result >= 20 && result <= 22)
        controller.setLinearPhaseResolution(result - 20);

    refresh();
}
}
