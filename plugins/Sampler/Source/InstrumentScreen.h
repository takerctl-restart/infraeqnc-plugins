#pragma once

#include "PluginProcessor.h"
#include <juce_gui_basics/juce_gui_basics.h>

// The instrument's own screen on the Instrument tab.
// DecentSampler: its <ui> drawn at its own size, scaled to fit; its controls move the instrument's settings.
// SFZ: the <control> header's image with a knob for each controller it names.
class InstrumentScreen : public juce::Component, private juce::Timer
{
public:
    explicit InstrumentScreen(SamplerProcessor&);
    ~InstrumentScreen() override;

    // Builds the screen for the instrument loaded now; true if it has one
    bool rebuild();
    // True if the instrument changed since the screen was built
    bool stale() const { return shownLoad != proc.loadCount(); }
    void resized() override;
    void paint(juce::Graphics&) override;

private:
    class Canvas;
    struct Widget;
    void timerCallback() override;
    void layout();

    SamplerProcessor& proc;
    instui::Model* model = nullptr;
    std::unique_ptr<Canvas> canvas;
    std::vector<std::unique_ptr<Widget>> widgets;   // one per element; null for what is only drawn
    juce::Image image;                              // an SFZ's image
    juce::Rectangle<int> imageArea;
    juce::BigInteger shownFlags;
    int shownLoad = -1;   // the processor's load count this screen was built for
};
