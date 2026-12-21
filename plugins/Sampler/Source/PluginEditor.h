#pragma once

#include "PluginProcessor.h"
#include <juce_audio_utils/juce_audio_utils.h>
#include "infraeqnc/InfraeqncLookAndFeel.h"
#include "infraeqnc/ValueEntry.h"

// JUCE's keyboard with plain black keys (its own draws them light grey on top)
class Keyboard : public juce::MidiKeyboardComponent
{
public:
    using juce::MidiKeyboardComponent::MidiKeyboardComponent;
    void drawBlackNote(int note, juce::Graphics&, juce::Rectangle<float> area, bool isDown, bool isOver,
                       juce::Colour noteFillColour) override;
};

// The tabs under the instrument bar: their names as text, the chosen one underlined in amber.
class TabBar : public juce::Component, public juce::SettableTooltipClient
{
public:
    TabBar(juce::StringArray names, juce::StringArray tips);
    std::function<void(int)> onChange;
    int current() const { return chosen; }
    void choose(int index);
    juce::String getTooltip() override;
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseMove(const juce::MouseEvent&) override { repaint(); }
    void mouseExit(const juce::MouseEvent&) override { repaint(); }

private:
    juce::Rectangle<int> tabArea(int index) const;
    int tabAt(juce::Point<int>) const;
    juce::StringArray names, tips;
    int chosen = 0;
};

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
    struct Knob
    {
        ix::Slider slider;
        juce::Label label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    };
    void timerCallback() override;
    void openInstrument();
    void showTab(int index);

    SamplerProcessor& proc;
    ix::LookAndFeel lnf;
    juce::TooltipWindow tooltips { this, 600 };
    ix::ValueEntry valueEntry;
    Keyboard keyboard;
    juce::TextButton openButton { "Open..." };
    TabBar tabs;
    std::vector<std::unique_ptr<Knob>> knobs;   // Voice: Voices, Transpose, Velocity; Output: Pan, Width, Output
    std::unique_ptr<juce::FileChooser> chooser;
    juce::Rectangle<int> header, instrumentBar, content, instrumentCard, voiceTitle, outputTitle;
    int outputRuleY = 0;
    juce::String shownName, shownInfo;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SamplerEditor)
};
