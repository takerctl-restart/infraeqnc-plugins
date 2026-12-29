#pragma once

#include "DelayView.h"
#include "PluginProcessor.h"
#include "infraeqnc/InfraeqncLookAndFeel.h"
#include "infraeqnc/ValueEntry.h"
#include <juce_audio_utils/juce_audio_utils.h>

class DelayEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit DelayEditor(DelayProcessor&);
    ~DelayEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;

    // What the switches change in the window (which time knobs show, what plays no part now) and the preset the
    // host may have picked. The timer does this; the snapshot tool calls it itself.
    void follow();

    DelayView view;
    RangeBar range;

private:
    struct Knob
    {
        ix::Slider slider;
        juce::Label label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    };
    // Two switches of which one is on
    struct Pair
    {
        juce::ToggleButton buttons[2];
        std::unique_ptr<juce::ParameterAttachment> attachment;
    };

    Knob& knob(int index) { return *knobs[(size_t) index]; }
    void setUp(Pair&, const char* id, const char* tip0, const char* tip1);
    void timerCallback() override { follow(); }

    friend struct PartMapAccess; // the snapshot tool's part map reads the layout
    DelayProcessor& proc;
    ix::LookAndFeel lnf;
    juce::TooltipWindow tooltips { this, 600 };
    ix::ValueEntry valueEntry;
    ix::PresetPanel presets;
    std::vector<std::unique_ptr<Knob>> knobs;
    Pair routing, first, character;
    juce::ToggleButton linkButton { "Link" }, syncButton { "Sync" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> linkAttachment, syncAttachment;
    juce::Rectangle<int> header, presetTitle;
    int ruleY = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DelayEditor)
};
