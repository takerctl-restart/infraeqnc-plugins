#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "PluginProcessor.h"
#include "infraeqnc/InfraeqncLookAndFeel.h"
#include "infraeqnc/ValueEntry.h"

//==============================================================================
class FtLookAndFeel final : public ix::LookAndFeel
{
public:
    FtLookAndFeel();
};

//==============================================================================
// Row of quick picks for an integer parameter; the one equal to the current value is lit (none when no pick matches).
// The owner applies a pick (onPick), so it can change other parameters with it.
class Segmented final : public juce::Component, public juce::SettableTooltipClient
{
public:
    Segmented (juce::RangedAudioParameter&, std::vector<int> picks);
    int getIndex() const;
    void refresh();
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    std::function<void (int value)> onPick;
    std::function<void()> onRightClick;

private:
    juce::RangedAudioParameter& param;
    std::vector<int> picks;
    int shown = -2;
};

//==============================================================================
// Small numeric field: name on top, value below. Drag sideways to change, click to type.
class NumberField final : public juce::Component, public juce::SettableTooltipClient, private juce::Label::Listener
{
public:
    NumberField();
    void bind (juce::RangedAudioParameter*, const juce::String& name, const juce::String& tip, float dragPixels = 250.0f);
    void refresh();
    void startTyping() { value.showEditor(); }

    // Optional: the owner applies new values itself (inside the field's gesture), e.g. to change other
    // parameters along with this one. onBegin comes first, once per drag, typed value or reset.
    std::function<void()> onBegin;
    std::function<void (float)> applyValue;
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;

private:
    void labelTextChanged (juce::Label*) override;
    void set (float plainValue);   // one change in its own gesture

    juce::RangedAudioParameter* param = nullptr;
    juce::String name;
    juce::Label value;
    float dragStart = 0.0f, dragPixels = 250.0f;
    bool dragged = false, rightClick = false;
};

//==============================================================================
// One octave of pitch at a time on ±2 octaves, 12-TET and the chosen division marked; the marker shows the
// whole shift. Drag = steps; the bar underneath scrolls.
class OctaveRuler final : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit OctaveRuler (FineTuneProcessor&);
    void follow();   // editor timer: keep the marker in view when the shift moves
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    static constexpr float barH = 14.0f;

private:
    static constexpr double span = 1200.0, rangeLo = -2400.0, rangeHi = 2400.0;
    juce::Rectangle<float> scale() const;
    juce::Rectangle<float> bar() const;
    juce::Rectangle<float> thumb() const;
    void scrollTo (double start);
    void setFromX (float x);
    FineTuneProcessor& proc;
    double viewStart = -600.0, lastTotal = 1e9, barGrab = 0;
    bool draggingBar = false, ignoreDrag = false;
};

//==============================================================================
// Distance from the nearest 12-TET semitone, ±50 cents. Drag = fine cents.
class FineRuler final : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit FineRuler (FineTuneProcessor&);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;

private:
    juce::Rectangle<float> scale() const;
    FineTuneProcessor& proc;
    float startFine = 0;
    bool ignoreDrag = false;
};

//==============================================================================
class FineTuneEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit FineTuneEditor (FineTuneProcessor&);
    ~FineTuneEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    void tick();

private:
    void timerCallback() override { tick(); }

    FineTuneProcessor& proc;
    FtLookAndFeel lnf;
    ix::ValueEntry valueEntry;
    juce::TooltipWindow tooltips { this, 600 };
    void setDivision (int to);   // keeps the pitch: Steps moves to the nearest step of the new division
    struct { int division = 12, steps = 0; } anchor;   // division and steps when the current change began
    void setAnchor();

    NumberField refField, stepsField, fineField, divisionField;
    Segmented division;
    OctaveRuler octave;
    FineRuler fine;
    juce::Rectangle<int> header, readoutArea;
    double shownTotal = 1e9;
    juce::String shownKey;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (FineTuneEditor)
};
