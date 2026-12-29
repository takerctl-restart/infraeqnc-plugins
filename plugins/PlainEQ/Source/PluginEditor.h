#pragma once

#include "EqView.h"
#include "PluginProcessor.h"
#include "infraeqnc/InfraeqncLookAndFeel.h"
#include "infraeqnc/ValueEntry.h"
#include <juce_audio_utils/juce_audio_utils.h>

// The numbers 1 to 8: a click chooses a point, a double click turns it on or off
class PointTabs : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit PointTabs(EqProcessor& p, EqView& v) : proc(p), view(v) {}
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    juce::Rectangle<int> cell(int i) const { return { i * 29, 0, 26, getHeight() }; }

private:
    int at(juce::Point<int>) const;
    EqProcessor& proc;
    EqView& view;
};

// A choice of the chosen point, all of its values in sight
class ChoiceBar : public juce::Component, public juce::TooltipClient
{
public:
    using Draw = std::function<void(juce::Graphics&, int index, juce::Rectangle<float>, bool on)>;
    ChoiceBar(bool isVertical, juce::StringArray tipsForEach, Draw d) : vertical(isVertical), tips(std::move(tipsForEach)), draw(std::move(d)) {}
    void attach(juce::RangedAudioParameter* p) { param = p; repaint(); }
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    juce::String getTooltip() override;
    juce::Rectangle<int> cell(int i) const;

private:
    bool vertical;
    juce::StringArray tips;
    Draw draw;
    juce::RangedAudioParameter* param = nullptr;
};

// How loud the point's part of the sound is now, with the threshold on it; what is over it is what the point acts on
class ThresholdBar : public juce::Component, public juce::SettableTooltipClient
{
public:
    void attach(juce::RangedAudioParameter* p) { param = p; repaint(); }
    void setLevel(float db) { if (std::abs(db - level) > 0.05f) { level = db; repaint(); } }
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    float xOf(float db) const { return 6.0f + ((float) getWidth() - 12.0f) * juce::jlimit(0.0f, 1.0f, (db + 60.0f) / 60.0f); }

private:
    juce::RangedAudioParameter* param = nullptr;
    float level = -60.0f;
    bool dragging = false;
};

// Shows the preset's name; a click opens the list under it
class PresetButton : public juce::Button
{
public:
    PresetButton() : juce::Button("Presets") {}
    void paintButton(juce::Graphics&, bool over, bool down) override;
};

// What the open presets lie on, over the picture
class PresetSheet : public juce::Component
{
public:
    explicit PresetSheet(juce::Component& c) : content(c) { addAndMakeVisible(c); }
    void paint(juce::Graphics& g) override
    {
        g.fillAll(ix::colour::face);
        g.setColour(ix::colour::buttonRim);
        g.drawRect(getLocalBounds());
    }
    void resized() override { content.setBounds(getLocalBounds().reduced(8)); }

private:
    juce::Component& content;
};

class EqEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit EqEditor(EqProcessor&);
    ~EqEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;

    // Everything that shows the chosen point and the preset, as they are now. The timer does this and moves the
    // picture; the snapshot tool calls both itself.
    void follow();

    EqView view;
    PointTabs tabs;
    ChoiceBar types, places;
    ThresholdBar threshold;

private:
    struct Knob
    {
        ix::Slider slider;
        juce::Label label;
        std::unique_ptr<juce::SliderParameterAttachment> attachment;
    };
    void attach(); // to the chosen point
    void timerCallback() override { view.advance(); follow(); }
    void mouseDown(const juce::MouseEvent&) override; // anywhere: closes the presets

    friend struct PartMapAccess; // the snapshot tool's part map reads the layout
    EqProcessor& proc;
    ix::LookAndFeel lnf;
    juce::TooltipWindow tooltips { this, 600 };
    ix::ValueEntry valueEntry;
    ix::PresetPanel presets;
    PresetSheet presetSheet { presets };
    PresetButton presetButton;
    std::array<Knob, 6> knobs; // freq, gain, q, slope, release, output
    juce::ToggleButton dynamicButton { "Dynamic" };
    std::unique_ptr<juce::ButtonParameterAttachment> dynamicAttachment;
    juce::Label thresholdValue;
    juce::Rectangle<int> header, thresholdTitle;
    int attached = -1;
    bool stateShown[4] {};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(EqEditor)
};
