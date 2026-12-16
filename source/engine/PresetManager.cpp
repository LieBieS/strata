#include "PresetManager.h"

#include <algorithm>

namespace strata
{
namespace
{
juce::File defaultPresetRoot()
{
    return juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
        .getChildFile("Strata")
        .getChildFile("Presets");
}

juce::String nameFromFile(const juce::File& file)
{
    return file.getFileNameWithoutExtension();
}
}

PresetManager::PresetManager(juce::File rootDirectoryToUse)
    : rootDirectory(std::move(rootDirectoryToUse))
{
    if (rootDirectory.getFullPathName().isEmpty())
        rootDirectory = defaultPresetRoot();
}

void PresetManager::setFactoryPresets(std::vector<FactoryPresetDefinition> definitions)
{
    factoryDefinitions = std::move(definitions);
}

juce::File PresetManager::getFactoryDirectory() const
{
    return rootDirectory.getChildFile("Factory");
}

juce::File PresetManager::getUserDirectory() const
{
    return rootDirectory.getChildFile("User");
}

juce::String PresetManager::sanitisePresetName(juce::String name)
{
    name = name.trim();

    for (const auto* character : { "/", "\\", ":", "*", "?", "\"", "<", ">", "|" })
        name = name.replace(character, "-");

    while (name.contains("  "))
        name = name.replace("  ", " ");

    if (name.isEmpty() || name == "." || name == "..")
        return {};

    if (name.length() > 96)
        name = name.substring(0, 96).trim();

    return name;
}

juce::ValueTree PresetManager::createPresetDocument(const juce::String& name, const juce::ValueTree& state)
{
    juce::ValueTree document("StrataPreset");
    document.setProperty("formatVersion", formatVersion, nullptr);
    document.setProperty("name", name, nullptr);
    document.appendChild(state.createCopy(), nullptr);
    return document;
}

juce::Result PresetManager::extractState(const juce::ValueTree& document,
                                         const juce::Identifier& expectedStateType,
                                         juce::ValueTree& state)
{
    if (! document.hasType("StrataPreset"))
        return juce::Result::fail("Not a Strata preset");

    const auto version = static_cast<int>(document.getProperty("formatVersion", 0));

    if (version < 1 || version > formatVersion)
        return juce::Result::fail("Unsupported preset format version");

    if (document.getProperty("name").toString().trim().isEmpty())
        return juce::Result::fail("Preset has no name");

    const auto child = document.getChildWithName(expectedStateType);

    if (! child.isValid())
        return juce::Result::fail("Preset does not contain parameter state");

    auto containsParameter = false;

    for (const auto& parameterNode : child)
        if (parameterNode.hasProperty("id") && parameterNode.hasProperty("value"))
        {
            containsParameter = true;
            break;
        }

    if (! containsParameter)
        return juce::Result::fail("Preset parameter state is empty");

    state = child.createCopy();
    return juce::Result::ok();
}

juce::Result PresetManager::writePresetFile(const juce::File& file,
                                            const juce::String& name,
                                            const juce::ValueTree& state) const
{
    if (! state.isValid())
        return juce::Result::fail("Cannot write an empty state");

    const auto parent = file.getParentDirectory();

    if (! parent.exists() && ! parent.createDirectory())
        return juce::Result::fail("Could not create preset directory");

    const auto document = createPresetDocument(name, state);
    const auto xml = document.createXml();

    if (xml == nullptr)
        return juce::Result::fail("Could not serialise preset");

    juce::TemporaryFile temporaryFile(file);

    if (! xml->writeTo(temporaryFile.getFile()))
        return juce::Result::fail("Could not write temporary preset file");

    if (! temporaryFile.overwriteTargetFileWithTemporary())
        return juce::Result::fail("Could not replace preset file");

    return juce::Result::ok();
}

void PresetManager::ensureFactoryPresets()
{
    for (const auto& definition : factoryDefinitions)
    {
        const auto name = sanitisePresetName(definition.name);

        if (name.isEmpty() || ! definition.state.isValid())
            continue;

        const auto file = getFactoryDirectory().getChildFile(name + presetExtension);

        if (! file.existsAsFile())
            writePresetFile(file, name, definition.state);
    }
}

void PresetManager::scanDirectory(const juce::File& directory, bool factory)
{
    if (! directory.isDirectory())
        return;

    auto files = directory.findChildFiles(juce::File::findFiles, false, "*" + juce::String(presetExtension));
    std::sort(files.begin(), files.end(), [](const juce::File& first, const juce::File& second)
    {
        return first.getFileName().compareNatural(second.getFileName()) < 0;
    });

    for (const auto& file : files)
    {
        juce::ValueTree state;
        juce::String name;
        const auto result = loadPreset(file, state, &name);

        if (result.wasOk())
            presets.push_back({ name, file, factory });
    }
}

void PresetManager::scanPresets()
{
    rootDirectory.createDirectory();
    getUserDirectory().createDirectory();
    ensureFactoryPresets();

    presets.clear();
    scanDirectory(getFactoryDirectory(), true);
    scanDirectory(getUserDirectory(), false);
}

juce::Result PresetManager::saveUserPreset(const juce::ValueTree& state, const juce::String& requestedName)
{
    const auto name = sanitisePresetName(requestedName);

    if (name.isEmpty())
        return juce::Result::fail("Preset name is empty or invalid");

    const auto file = getUserDirectory().getChildFile(name + presetExtension);
    const auto result = writePresetFile(file, name, state);

    if (result.failed())
        return result;

    scanPresets();
    return juce::Result::ok();
}

juce::Result PresetManager::loadPreset(const juce::File& file,
                                       juce::ValueTree& state,
                                       juce::String* presetName) const
{
    if (! file.existsAsFile())
        return juce::Result::fail("Preset file does not exist");

    const auto xml = juce::XmlDocument::parse(file);

    if (xml == nullptr)
        return juce::Result::fail("Preset file is not valid XML");

    const auto document = juce::ValueTree::fromXml(*xml);
    const auto result = extractState(document, "PARAMETERS", state);

    if (result.failed())
        return result;

    if (presetName != nullptr)
    {
        *presetName = sanitisePresetName(document.getProperty("name").toString());

        if (presetName->isEmpty())
            *presetName = nameFromFile(file);
    }

    return juce::Result::ok();
}
}
