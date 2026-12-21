#pragma once

#include "PluginProcessor.h"
#include <juce_audio_utils/juce_audio_utils.h>
#include "infraeqnc/InfraeqncLookAndFeel.h"
#include "infraeqnc/ValueEntry.h"

// Top-down view of the room, the listener, the path from A to B and the source on it.
//   Free:   the source is point A and moves anywhere in front.
//   Circle: the arc from A to B; pulling the arc scales both distances, the source moves along it (Position).
//   Line:   the straight line from A to B; pulling the line moves it, the source moves along it (Position).
// A and B move on their own in Circle and Line. The room's corner sets Room Size.
// With Snap on, points land on the grid behind: polar in Circle, square otherwise.
class RoomView : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
public:
    explicit RoomView(SpacePanProcessor& p);
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    juce::String getTooltip() override;

private:
    // Listener-centred metres: x to the right, y to the front
    struct Frame
    {
        juce::Point<float> head;
        float scale = 1.0f;
        juce::Point<float> toScreen(double x, double y) const { return { head.x + (float) x * scale, head.y - (float) y * scale }; }
        juce::Point<double> toMetres(juce::Point<float> p) const { return { (p.x - head.x) / scale, (head.y - p.y) / scale }; }
    };
    enum class Grab { None, Source, A, B, Arc, Line, Corner, Ear };

    Frame frame() const;
    Frame fitFrame() const;
    space::PathMode mode() const;
    space::Room room() const;                                // with the ear where it sits now
    bool pathInRoom() const;
    // Metres from the ear to the reference point the path is drawn around (0 while the path moves with the ear)
    juce::Point<double> pathOffset() const;
    juce::Point<double> toEar(space::PathPoint p) const { return toXYPoint(p) + pathOffset(); }
    space::PathPoint fromEar(juce::Point<double> m) const;  // the path's own point at m (metres from the ear)
    static juce::Point<double> toXYPoint(space::PathPoint p);
    space::PathPoint pointA() const;
    space::PathPoint pointB() const;
    double gridStep(const Frame&) const;
    bool snapOn() const;
    space::PathPoint snapped(space::PathPoint p, const Frame&) const;
    double nearestPosition(juce::Point<double> m) const;
    juce::Point<float> cornerOnScreen(const Frame&) const;
    Grab hitTest(juce::Point<float> p, const Frame&) const;
    std::vector<juce::RangedAudioParameter*> paramsFor(Grab g) const;
    void setPoint(juce::RangedAudioParameter* az, juce::RangedAudioParameter* dist, space::PathPoint p);
    void dragTo(juce::Point<float> screen);
    void timerCallback() override { repaint(); }

    friend struct PartMapAccess; // the snapshot tool's part map (Tests/Parts.h) reads the layout
    SpacePanProcessor& proc;
    juce::RangedAudioParameter *aAz, *aDist, *bAz, *bDist, *position, *roomSize, *earX, *earY, *earFollow;
    Grab grab = Grab::None;
    Frame frozen;                          // the frame stays put while dragging
    juce::Point<double> downAt;            // metres
    space::PathPoint downA, downB;
    double downRoom = 10.0, downCornerDist = 1.0;
    juce::Point<double> downEar;          // the ear in the room's metres, at the press
    std::vector<juce::RangedAudioParameter*> gesture; // the parameters whose change gesture the press began
};

class SpacePanEditor : public juce::AudioProcessorEditor
{
public:
    explicit SpacePanEditor(SpacePanProcessor&);
    ~SpacePanEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;

private:
    struct Knob
    {
        ix::Slider slider;
        juce::Label label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    };
    void pathChanged(int index);

    friend struct PartMapAccess; // the snapshot tool's part map (Tests/Parts.h) reads the layout
    SpacePanProcessor& proc;
    ix::LookAndFeel lnf;
    juce::TooltipWindow tooltips { this, 600 };
    ix::ValueEntry valueEntry;
    RoomView roomView;
    std::vector<std::unique_ptr<Knob>> knobs;
    juce::Rectangle<int> header;
    std::vector<juce::Rectangle<int>> sectionTitles;
    juce::ToggleButton pathButtons[3];
    std::unique_ptr<juce::ParameterAttachment> pathAtt;
    juce::ToggleButton followButton { "Follow Ear" };  // on: the path moves with the ear; off: it stays in the room
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> followAtt;
    juce::ToggleButton snapButton { "Snap" };
    juce::ToggleButton dopplerButton { "Doppler" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> dopplerAtt;
    int rightX = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SpacePanEditor)
};
