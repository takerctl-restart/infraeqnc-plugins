#pragma once

#include "PluginProcessor.h"
#include <juce_audio_utils/juce_audio_utils.h>
#include "infraeqnc/InfraeqncLookAndFeel.h"
#include "infraeqnc/ValueEntry.h"

// The factory presets and the user's own in one list: a click loads one. Save, Delete and a button that
// opens the folder sit under it.
class PresetPanel : public juce::Component, private juce::ListBoxModel
{
public:
    explicit PresetPanel(ClearDriveProcessor& p);
    void resized() override;
    void refresh();

private:
    struct Row
    {
        juce::String name;
        bool heading = false;
        int factory = -1; // index of a factory preset, or -1 for a user preset
    };

    int getNumRows() override { return (int) rows.size(); }
    void paintListBoxItem(int row, juce::Graphics&, int width, int height, bool selected) override;
    void listBoxItemClicked(int row, const juce::MouseEvent&) override;
    juce::String getTooltipForRow(int row) override;
    void save();
    void remove();

    friend struct PartMapAccess; // the snapshot tool's part map (Tests/Parts.h) reads the layout
    ClearDriveProcessor& proc;
    juce::ListBox list { "Presets", this };
    juce::TextButton saveButton { "Save" }, deleteButton { "Delete" }, folderButton { "Folder" };
    std::vector<Row> rows;
};

// The tone and the drive over frequency, both as controls.
//   Top: the white curve is what the tone controls do; its points move Tight, Mud, Lead, Presence,
//        Hi-Cut and Air.
//   Bottom: the pink bands are how hard each band is driven (Gain plus its Low, Mid or High Drive);
//        the dashed line is Gain, the level the bands are set against. Both move up and down.
//   Behind both: the spectrum of what comes out. With Cab on, an amber line shows the cabinet's part of the curve.
class ToneView : public juce::Component, public juce::TooltipClient, private juce::Timer
{
public:
    explicit ToneView(ClearDriveProcessor& p);
    void paint(juce::Graphics&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    juce::String getTooltip() override;

    // Screen x of a frequency, for laying out the knobs under the bands
    float xOf(double hz) const;

private:
    enum class Item { None, Tight, Mud, Lead, Presence, HiCut, Air, Gain, Low, Mid, High };

    struct Geo
    {
        float left, right, toneTop, toneBottom, driveTop, driveBottom;
        float x(double hz) const;
        double hz(float x) const;
        float yTone(double db) const;
        float yDrive(double db) const;
        float pxPerToneDb() const { return (toneBottom - toneTop) / 36.0f; }
        float pxPerDriveDb() const { return (driveBottom - driveTop) / 102.0f; }
    };

    Geo geo() const;
    double value(const char* id) const;
    drive::Params toneParams() const;
    juce::Point<float> pointOf(Item, const Geo&) const;
    juce::Rectangle<float> bandRect(int band, const Geo&) const;
    Item hitTest(juce::Point<float>, const Geo&) const;
    std::vector<juce::RangedAudioParameter*> paramsFor(Item) const;
    juce::String labelFor(Item) const;
    void timerCallback() override;
    bool updateSpectrum(); // true when there is something new to draw

    friend struct PartMapAccess; // the snapshot tool's part map (Tests/Parts.h) reads the layout
    ClearDriveProcessor& proc;
    Item hover = Item::None, grab = Item::None;
    juce::Point<float> downAt;
    std::vector<float> downValues; // plain values of paramsFor(grab) at the press
    drive::Params shown;           // the values the curve was computed for
    std::vector<double> curve;     // dB at kCurvePoints log-spaced frequencies
    std::vector<double> cabCurve;  // the cabinet's part, at the same frequencies
    std::vector<float> spectrum;   // dB of the output at kSpectrumColumns log-spaced frequencies
    std::vector<float> scopeL, scopeR;
};

class ClearDriveEditor : public juce::AudioProcessorEditor
{
public:
    explicit ClearDriveEditor(ClearDriveProcessor&);
    ~ClearDriveEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;

private:
    struct Knob
    {
        ix::Slider slider;
        juce::Label label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    };

    friend struct PartMapAccess; // the snapshot tool's part map (Tests/Parts.h) reads the layout
    ClearDriveProcessor& proc;
    ix::LookAndFeel lnf;
    juce::TooltipWindow tooltips { this, 600 };
    ix::ValueEntry valueEntry;
    ToneView toneView;
    PresetPanel presets;
    std::vector<std::unique_ptr<Knob>> knobs; // the drive row under the graph, then the output group
    juce::ToggleButton cabButton { "Cab" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> cabAttachment;
    juce::Rectangle<int> header, presetTitle, outputTitle;
    int rightX = 0, cabLineY = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ClearDriveEditor)
};
