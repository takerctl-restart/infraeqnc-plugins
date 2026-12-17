#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

// Factory presets built into the plugin, and user presets as one XML file
// each in Documents\ClearDrive\Presets.
class PresetManager
{
public:
    explicit PresetManager(juce::AudioProcessorValueTreeState& state);

    static juce::File folder();

    int numFactory() const;
    juce::String factoryName(int index) const;
    // User presets on disk, sorted by name. Rescans the folder.
    juce::StringArray userNames() const;

    void loadFactory(int index);
    bool loadUser(const juce::String& name);
    bool saveUser(const juce::String& name);
    bool deleteUser(const juce::String& name);
    bool userExists(const juce::String& name) const;
    bool isFactoryName(const juce::String& name) const;

    // Name of the preset loaded last; stored with the plugin state.
    juce::String currentName() const;

private:
    void setParam(const juce::String& id, float value);
    void setCurrentName(const juce::String& name);
    juce::File fileFor(const juce::String& name) const;

    juce::AudioProcessorValueTreeState& state;
};
