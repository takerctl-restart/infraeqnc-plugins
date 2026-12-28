#pragma once

#include "PluginProcessor.h"
#include <juce_gui_basics/juce_gui_basics.h>

// The repeats on a time axis: the left side above the middle line, the right side below it. Their height is their
// level, their brightness what is sounding in them now. The points move Time L, Time R and Feedback.
class DelayView : public juce::Component, public juce::TooltipClient, private juce::Timer
{
public:
    explicit DelayView(DelayProcessor& p);
    void paint(juce::Graphics&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    juce::String getTooltip() override;

    // Takes over the settings and moves the picture on by dt seconds. The timer does this; the snapshot tool and
    // the tests call it themselves.
    void advance(double dt);

private:
    enum class Item { None, TimeL, TimeR, Feedback };
    struct Repeat { double at; int side, count; double level; }; // count: how many passes through the loop before it

    juce::Rectangle<float> plot() const;
    float half() const { return plot().getHeight() * 0.5f - 2.0f; } // a level of 1
    float xOf(double seconds) const { return plot().getX() + plot().getWidth() * (float) (seconds / span); }
    float yOf(const Repeat&) const;

    bool on(const char* id) const { return proc.state.getRawParameterValue(id)->load() > 0.5f; }
    juce::RangedAudioParameter* paramFor(Item) const;
    Repeat repeatOf(Item) const; // the one its point sits on
    juce::Point<float> pointOf(Item) const;
    bool shows(Item) const;
    Item hitTest(juce::Point<float>) const;
    float glow(const Repeat&) const; // 0..1

    void timerCallback() override;
    void updateShape();
    double wantedSpan() const; // in seconds
    void drawGrid(juce::Graphics&) const;
    void drawRepeats(juce::Graphics&) const;
    void drawPoints(juce::Graphics&) const;

    friend struct PartMapAccess; // the snapshot tool's part map reads the layout
    DelayProcessor& proc;
    Item hover = Item::None, grab = Item::None;
    juce::RangedAudioParameter* held = nullptr; // grab's parameter at the press
    juce::Point<float> downAt;
    double downSeconds = 0.0, downLevel = 0.0;

    delay::Params shown;
    bool sync = true;
    double bpm = 120.0;
    double span = 0.0, gridSpan = 1.0; // seconds across; the grid's in beats or seconds
    std::vector<Repeat> repeats;
    double lastTick = 0.0;
};

// Which sounds the repeats keep, as a bar from low to high: each end moves on its own, the middle moves both
class RangeBar : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
public:
    explicit RangeBar(DelayProcessor& p);
    void paint(juce::Graphics&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;

private:
    enum class Item { None, Low, High, Both };
    juce::Rectangle<float> bar() const { return { 74.0f, 4.0f, (float) getWidth() - 80.0f, 18.0f }; }
    float xOf(double hz) const;
    float low() const { return proc.state.getRawParameterValue(ParamId::rangeLow)->load(); }
    float high() const { return proc.state.getRawParameterValue(ParamId::rangeHigh)->load(); }
    std::vector<juce::RangedAudioParameter*> paramsFor(Item) const;
    Item hitTest(juce::Point<float>) const;
    void timerCallback() override;

    friend struct PartMapAccess;
    DelayProcessor& proc;
    Item hover = Item::None, grab = Item::None;
    float downX = 0.0f, shownLow = 0.0f, shownHigh = 0.0f;
    std::vector<float> downValues;
};
