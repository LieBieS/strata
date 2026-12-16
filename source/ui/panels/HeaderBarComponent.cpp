#include "HeaderBarComponent.h"

namespace strata
{
namespace
{
const auto controlColour = juce::Colour(0xff14232c);
const auto outlineColour = juce::Colour(0xff2b3f4a);
const auto textColour = juce::Colour(0xffc4d2da);
const auto accentColour = juce::Colour(0xff16f0d8);
}

HeaderBarComponent::HeaderBarComponent(WorkflowController& controllerToUse)
    : controller(controllerToUse)
{
    titleLabel.setText("STRATA", juce::dontSendNotification);
    titleLabel.setColour(juce::Label::textColourId, accentColour);
    titleLabel.setFont(juce::Font { juce::FontOptions(15.0f, juce::Font::bold) });
    addAndMakeVisible(titleLabel);

    for (auto* button : { &presetButton, &savePresetButton, &compareButton, &undoButton, &redoButton })
        setupButton(*button);

    presetButton.onClick = [this] { showPresetMenu(); };
    savePresetButton.onClick = [this] { saveAutomaticallyNamedPreset(); };
    compareButton.onClick = [this]
    {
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
    button.setColour(juce::TextButton::buttonColourId, controlColour);
    button.setColour(juce::TextButton::buttonOnColourId, accentColour.withAlpha(0.32f));
    button.setColour(juce::TextButton::textColourOffId, textColour);
    button.setColour(juce::TextButton::textColourOnId, juce::Colours::white);
    addAndMakeVisible(button);
}

void HeaderBarComponent::paint(juce::Graphics& graphics)
{
    graphics.fillAll(juce::Colour(0xff0b1117));
    graphics.setColour(outlineColour.withAlpha(0.7f));
    graphics.drawHorizontalLine(getHeight() - 1, 0.0f, static_cast<float>(getWidth()));
}

void HeaderBarComponent::resized()
{
    auto area = getLocalBounds().reduced(14, 12);
    titleLabel.setBounds(area.removeFromLeft(92));
    area.removeFromLeft(12);
    presetButton.setBounds(area.removeFromLeft(180));
    savePresetButton.setBounds(area.removeFromLeft(64).withTrimmedLeft(6));
    area.removeFromLeft(18);
    compareButton.setBounds(area.removeFromLeft(44));
    undoButton.setBounds(area.removeFromLeft(64).withTrimmedLeft(6));
    redoButton.setBounds(area.removeFromLeft(64).withTrimmedLeft(6));
}

void HeaderBarComponent::refresh()
{
    const auto presetName = controller.getCurrentPresetName();
    presetButton.setButtonText(presetName.isNotEmpty() ? presetName : "Presets");
    compareButton.setButtonText(controller.getActiveCompareSlot() == 0 ? "A" : "B");
    undoButton.setEnabled(controller.canUndo());
    redoButton.setEnabled(controller.canRedo());
    undoButton.setTooltip(controller.canUndo() ? "Undo " + controller.getUndoDescription() : "Nothing to undo");
    redoButton.setTooltip(controller.canRedo() ? "Redo " + controller.getRedoDescription() : "Nothing to redo");
}

void HeaderBarComponent::showPresetMenu()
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
    factoryMenu.addSeparator();
    userMenu.addSeparator();
    menu.addSubMenu("Factory", factoryMenu);
    menu.addSubMenu("User", userMenu);

    juce::Component::SafePointer<HeaderBarComponent> safeThis(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&presetButton),
                       [safeThis, files](int result)
                       {
                           if (safeThis == nullptr || result <= 0 || result > static_cast<int>(files.size()))
                               return;

                           const auto loadResult = safeThis->controller.loadPreset(files[static_cast<std::size_t>(result - 1)]);

                           if (loadResult.failed())
                               safeThis->presetButton.setButtonText("Preset error");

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
        presetButton.setButtonText("Save failed");

    refresh();
}
}
