#pragma once

#include "PluginProcessor.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <complex>

// The reverb as a picture: pitch upwards, time to the right.
//   The white curve is how long each pitch takes to die away; its points move Decay, Low and High.
//   What enters the reverb comes in at the left edge, drifts to the right as it ages and fades until it is gone
//   at the curve. Freeze stops it where it is.
//   The bracket at the left edge is the range that gets reverb.
//   The thin line is what comes out now, dry sound included: the louder, the further to the right.
class ReverbView : public juce::Component, public juce::TooltipClient, private juce::Timer
{
public:
    explicit ReverbView(ReverbProcessor& p);
    void paint(juce::Graphics&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    juce::String getTooltip() override;

    // Takes in what has been played since the last call and moves the picture on by dt seconds.
    // The timer does this; the snapshot tool calls it itself.
    void advance(double dt);

private:
    enum class Item { None, Low, Decay, High, RangeLow, RangeHigh, Range };

    // The flow starts at full speed and loses the same share of it every second (half every kHalf seconds), so
    // that no moment stands out as the one where it slows down
    static constexpr double kHalf = 4.0, kLongest = 32.0;
    static constexpr int kRows = 162, kColumns = 3300; // ten milliseconds each
    static constexpr double kMinHz = 20.0, kMaxHz = 20000.0;

    juce::Rectangle<float> plot() const;
    float xOf(double seconds) const;
    double secondsAt(float x) const;
    float yOf(double hz) const;

    double value(const char* id) const { return proc.state.getRawParameterValue(id)->load(); }
    std::vector<juce::RangedAudioParameter*> paramsFor(Item) const; // the first is the one right-click opens
    juce::Point<float> pointOf(Item) const;                         // of the three points on the curve
    Item hitTest(juce::Point<float>) const;

    void timerCallback() override;
    void takeInput();
    bool updateOutput(double dt); // true when the line moved
    void updateShape();           // what depends on the settings
    void drawFlow();
    void drawAxes(juce::Graphics&) const;
    void drawRange(juce::Graphics&) const;
    void drawPoints(juce::Graphics&) const;

    friend struct PartMapAccess; // the snapshot tool's part map reads the layout
    ReverbProcessor& proc;
    Item hover = Item::None, grab = Item::None;
    juce::Point<float> downAt;
    std::vector<float> downValues; // plain values of paramsFor(grab) at the press

    reverb::Params shown;
    bool shapeValid = false;
    std::vector<double> life = std::vector<double>((size_t) kRows); // seconds, row 0 at the top

    // What went in: level in half decibels above -100 dB, one column every 10 ms, kept as long as it can be seen
    std::vector<juce::uint8> history = std::vector<juce::uint8>((size_t) kRows * kColumns);
    juce::int64 columns = 0, nextSample = 0;
    juce::int64 lastHeard = -1; // the last column with something in it
    double historyRate = 0.0;
    double newest = 0.0, flow = 0.0; // seconds on the flow's own clock, which stands still while frozen
    float topDb = -50.0f;            // the brightest level, following the loudest sound slowly down
    std::vector<std::complex<float>> work;

    std::vector<float> outputDb;
    std::vector<float> scopeL, scopeR;
    juce::Image picture;
    double lastTick = 0.0;
};
