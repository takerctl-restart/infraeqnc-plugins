#pragma once

#include "PluginProcessor.h"
#include <juce_audio_utils/juce_audio_utils.h>
#include "infraeqnc/InfraeqncLookAndFeel.h"
#include "infraeqnc/ValueEntry.h"

// Preset list, previous / next, Save, Delete and a button that opens the folder.
class PresetBar : public juce::Component
{
public:
    explicit PresetBar(ClearDriveProcessor& p);
    void resized() override;
    void refresh();

private:
    void select(int itemId);
    void step(int delta);
    void save();
    void remove();

    ClearDriveProcessor& proc;
    juce::ComboBox list;
    juce::TextButton prev { "<" }, next { ">" }, saveButton { "Save" }, deleteButton { "Delete" },
        folderButton { "Folder" };
    juce::StringArray userNames;
};

class ClearDriveEditor : public juce::AudioProcessorEditor
{
public:
    explicit ClearDriveEditor(ClearDriveProcessor&);
    ~ClearDriveEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;

private:
    struct Knob
    {
        ix::Slider slider;
        juce::Label label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    };

    ClearDriveProcessor& proc;
    ix::LookAndFeel lnf;
    juce::TooltipWindow tooltips { this, 600 };
    ix::ValueEntry valueEntry;
    PresetBar presetBar;
    std::vector<std::unique_ptr<Knob>> knobs;
    juce::ToggleButton cabButton { "Cab" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> cabAttachment;
    juce::Rectangle<int> header;
    juce::Rectangle<int> sectionTitles[3];

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ClearDriveEditor)
};
