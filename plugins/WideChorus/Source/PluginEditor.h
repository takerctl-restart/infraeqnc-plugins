#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "PluginProcessor.h"
#include "infraeqnc/InfraeqncLookAndFeel.h"
#include "infraeqnc/Vectorscope.h"
#include "infraeqnc/ValueEntry.h"

class WideChorusEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit WideChorusEditor (WideChorusProcessor&);
    ~WideChorusEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    struct Knob
    {
        ix::Slider slider;
        juce::Label label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    };

    void timerCallback() override;
    void setupKnob (Knob&, const juce::String& paramId, const juce::String& name, const char* tip);

    WideChorusProcessor& processor;
    ix::LookAndFeel lnf;
    juce::TooltipWindow tooltips { this, 600 };
    ix::ValueEntry valueEntry;

    ix::Vectorscope scope { "Width" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> scopeAtt;

    juce::ToggleButton wideButton { "Wide" }, chorusButton { "Chorus" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> wideAtt, chorusAtt;

    Knob monoBelow, sideTone;
    Knob rate, depth, delay, mix;
    Knob output;

    juce::Rectangle<int> header, meterArea;
    int divider1 = 0, divider2 = 0, rightX = 0;
    std::vector<float> scopeL, scopeR;
    float shownCorrelation = 1.0f, shownBalance = 0.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (WideChorusEditor)
};
