#pragma once

#include "PluginProcessor.h"
#include <juce_gui_basics/juce_gui_basics.h>

// The instrument's own screen on the Instrument tab.
// DecentSampler: its <ui> drawn at its own size, scaled to fit; its controls move the instrument's settings.
// SFZ in an ARIA bank: the bank's screen, drawn the same way.
// SFZ otherwise, or when asked for: the <control> header's image and all its controllers in rows, scrolled when there
// are more than fit.
class InstrumentScreen : public juce::Component, private juce::Timer
{
public:
    explicit InstrumentScreen(SamplerProcessor&);
    ~InstrumentScreen() override;

    // Builds the screen for the instrument loaded now; true if it has one
    bool rebuild();
    // True if the instrument changed since the screen was built
    bool stale() const { return shownLoad != proc.loadCount(); }
    // An SFZ whose own screen can be drawn may show either: that screen, or its controls in rows
    bool hasBoth() const { return drawable; }
    void showOwnScreen(bool own);
    void resized() override;
    void paint(juce::Graphics&) override;

private:
    friend struct PartMapAccess;
    class Canvas;
    class Rows;
    class AriaCanvas;
    struct Widget;
    void timerCallback() override;
    void layout();

    SamplerProcessor& proc;
    std::shared_ptr<instui::Model> model;   // the one this screen was built for
    std::unique_ptr<Canvas> canvas;
    std::vector<std::unique_ptr<Widget>> widgets;   // one per element; null for what is only drawn
    std::unique_ptr<Rows> rows;                     // an SFZ's image and controls
    juce::Viewport scroller;                        // shows them
    std::unique_ptr<AriaCanvas> aria;               // or its screen in the ARIA bank
    bool drawable = false, ownScreen = true;
    juce::BigInteger shownFlags;
    int shownLoad = -1;   // the processor's load count this screen was built for
};
