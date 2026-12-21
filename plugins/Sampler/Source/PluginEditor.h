#pragma once

#include "PluginProcessor.h"
#include <juce_audio_utils/juce_audio_utils.h>
#include "infraeqnc/InfraeqncLookAndFeel.h"

// The window: the instrument bar at the top, the tabs (Instrument, Tuning, Library) in the middle, and a
// keyboard across the whole width at the bottom.
class SamplerEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit SamplerEditor(SamplerProcessor&);
    ~SamplerEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void openInstrument();

    SamplerProcessor& proc;
    ix::LookAndFeel lnf;
    juce::TooltipWindow tooltips { this, 600 };
    juce::MidiKeyboardComponent keyboard;
    juce::TextButton openButton { "Open..." };
    std::unique_ptr<juce::FileChooser> chooser;
    juce::Rectangle<int> header, instrumentBar;
    juce::String shownName, shownInfo;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SamplerEditor)
};
