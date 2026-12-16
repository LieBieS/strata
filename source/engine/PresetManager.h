#pragma once

#include <juce_core/juce_core.h>
#include <juce_data_structures/juce_data_structures.h>

#include <vector>

namespace strata
{
struct FactoryPresetDefinition
{
    juce::String name;
    juce::ValueTree state;
};

struct PresetInfo
{
    juce::String name;
    juce::File file;
    bool factory = false;
};

class PresetManager final
{
public:
    static constexpr int formatVersion = 1;
    static constexpr const char* presetExtension = ".strapreset";

    explicit PresetManager(juce::File rootDirectoryToUse = {});

    void setFactoryPresets(std::vector<FactoryPresetDefinition> definitions);
    void scanPresets();

    const std::vector<PresetInfo>& getPresets() const noexcept { return presets; }
    juce::File getRootDirectory() const { return rootDirectory; }
    juce::File getFactoryDirectory() const;
    juce::File getUserDirectory() const;

    juce::Result saveUserPreset(const juce::ValueTree& state, const juce::String& requestedName);
    juce::Result loadPreset(const juce::File& file, juce::ValueTree& state, juce::String* presetName = nullptr) const;

    static juce::String sanitisePresetName(juce::String name);
    static juce::ValueTree createPresetDocument(const juce::String& name, const juce::ValueTree& state);
    static juce::Result extractState(const juce::ValueTree& document,
                                     const juce::Identifier& expectedStateType,
                                     juce::ValueTree& state);

private:
    juce::Result writePresetFile(const juce::File& file,
                                 const juce::String& name,
                                 const juce::ValueTree& state) const;
    void ensureFactoryPresets();
    void scanDirectory(const juce::File& directory, bool factory);

    juce::File rootDirectory;
    std::vector<FactoryPresetDefinition> factoryDefinitions;
    std::vector<PresetInfo> presets;
};
}
