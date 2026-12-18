#pragma once

#include "PluginProcessor.h"
#include <juce_audio_utils/juce_audio_utils.h>
#include "infraeqnc/InfraeqncLookAndFeel.h"
#include "infraeqnc/ValueEntry.h"

// Top-down view of the room, the listener and the source positions.
// Dragging in it moves the source: the direction sets Azimuth, the distance from the listener sets Distance.
class RoomView : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
public:
    explicit RoomView(SpacePanProcessor& p);
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;

private:
    struct Geometry
    {
        juce::Rectangle<float> room;
        juce::Point<float> head;
        float scale = 1.0f;
    };
    Geometry geometry() const;
    void moveSource(juce::Point<float> screen);
    void timerCallback() override { repaint(); }

    SpacePanProcessor& proc;
    juce::RangedAudioParameter *azimuth, *distance;
    bool dragging = false;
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

    SpacePanProcessor& proc;
    ix::LookAndFeel lnf;
    juce::TooltipWindow tooltips { this, 600 };
    ix::ValueEntry valueEntry;
    RoomView roomView;
    std::vector<std::unique_ptr<Knob>> knobs;
    juce::Rectangle<int> header;
    juce::Rectangle<int> sectionTitles[4];
    juce::ToggleButton dopplerButton { "Doppler" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> dopplerAtt;
    int rightX = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SpacePanEditor)
};
