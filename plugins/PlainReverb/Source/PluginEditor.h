#pragma once

#include "PluginProcessor.h"
#include "ReverbView.h"
#include "infraeqnc/InfraeqncLookAndFeel.h"
#include "infraeqnc/ValueEntry.h"
#include <juce_audio_utils/juce_audio_utils.h>

class ReverbEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit ReverbEditor(ReverbProcessor&);
    ~ReverbEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;

    // What the switches change in the window (which pre-delay knob shows, Decay while frozen) and the preset
    // the host may have picked. The timer does this; the snapshot tool calls it itself.
    void follow();

    ReverbView view;

private:
    struct Knob
    {
        ix::Slider slider;
        juce::Label label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    };

    // Freeze is played like a key: a wide button with its lamp in the middle
    struct LampButton : juce::ToggleButton
    {
        using juce::ToggleButton::ToggleButton;
        void paintButton(juce::Graphics&, bool over, bool down) override;
    };

    Knob& knob(int index) { return *knobs[(size_t) index]; }
    void timerCallback() override { follow(); }

    friend struct PartMapAccess; // the snapshot tool's part map reads the layout
    ReverbProcessor& proc;
    ix::LookAndFeel lnf;
    juce::TooltipWindow tooltips { this, 600 };
    ix::ValueEntry valueEntry;
    ix::PresetPanel presets;
    std::vector<std::unique_ptr<Knob>> knobs;
    juce::ToggleButton types[reverb::kNumTypes];
    std::unique_ptr<juce::ParameterAttachment> typeAttachment;
    juce::ToggleButton syncButton { "Sync" };
    LampButton freezeButton { "Freeze" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> syncAttachment, freezeAttachment;
    juce::Rectangle<int> header, presetTitle;
    int ruleY = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ReverbEditor)
};
