#pragma once
// The picture: the curves, the points on them, and the sound's spectrum behind. A double click on an empty place turns
// a point on there, one on a point turns it off; dragging moves it, the wheel makes it narrower or wider. A cut that is chosen has a
// bar that lies along its fall: its end turns it steeper or flatter.
#include "PluginProcessor.h"
#include "infraeqnc/InfraeqncLookAndFeel.h"
#include "infraeqnc/ValueEntry.h"
#include <juce_audio_utils/juce_audio_utils.h>

juce::Colour placeColour(eq::Place);

class EqView : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit EqView(EqProcessor&);

    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    bool keyPressed(const juce::KeyPress&) override;

    void select(int point);
    void turn(int point); // on or off; an off point keeps where it was
    int selected() const { return proc.selected; }
    std::function<void()> onSelect;

    // One frame of the spectrum and of the gains that move. The editor's timer and the snapshot tool call it.
    void advance();

    // Geometry, shared with the part map
    juce::Rectangle<float> plot() const { return { 40.0f, 12.0f, 814.0f, 354.0f }; }
    float xOf(double hz) const;
    float yOf(double db) const;
    double hzAt(float x) const;
    double dbAt(float y) const;
    juce::Point<float> pointAt(int point) const;
    juce::Rectangle<float> valueBox(int point) const; // the numbers beside the chosen point
    bool hasBar() const;                              // the chosen point is a cut that is on
    juce::Point<float> barEnd() const;

    // Hears the chosen point's part of the sound while it is held; dragging it sideways searches
    class Hear : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        explicit Hear(EqView& v) : view(v) { setMouseCursor(juce::MouseCursor::LeftRightResizeCursor); }
        ~Hear() override { view.proc.listen = -1; }
        void paint(juce::Graphics&) override;
        void mouseDown(const juce::MouseEvent&) override;
        void mouseDrag(const juce::MouseEvent&) override;
        void mouseUp(const juce::MouseEvent&) override;

    private:
        EqView& view;
        int point = -1;
        double from = 0.0;
        float at = 0.0f;
    };
    Hear hear { *this };

private:
    friend struct PartMapAccess;
    static constexpr int kColumns = 280, kFftSize = 4096;
    int hit(juce::Point<float>) const;
    int freeSlot() const;
    void addAt(juce::Point<float>);
    void set(juce::RangedAudioParameter*, double value);
    double curveGain(int point) const; // the gain it is drawn with now
    void placeHear();
    void addResponse(std::vector<double>& to, const eq::Point&, double gainDb) const;
    void updateSpectrum(const ix::ScopeBuffer&, std::vector<float>&);
    juce::Path spectrumPath(const std::vector<float>&) const;
    float barAngle(int order) const;
    juce::Point<float> barReach() const; // from the point to the bar's end
    bool onBar(juce::Point<float>) const;
    void showBar(bool under);

    EqProcessor& proc;
    int hover = -1, dragging = -1;
    bool moved = false, turning = false, overBar = false;
    juce::Point<float> reachFrom;
    juce::Point<float> dragFrom;
    double startHz = 0.0, startDb = 0.0;
    std::vector<float> before, after, left, right; // the spectra, and room for the samples
    std::array<float, eq::kPoints> shownGain {};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(EqView)
};
