#pragma once

#include "PluginProcessor.h"
#include <juce_gui_basics/juce_gui_basics.h>

// Scale mode: the 12 keys from the root up as bars from the equal-tempered line, dragged up or down (cents)
class CentsBars : public juce::Component, public juce::SettableTooltipClient
{
public:
    std::function<void(int step, double cents)> onChange;
    void setCents(const std::array<double, 12>& c) { if (c != cents) { cents = c; repaint(); } }
    void setRoot(int r) { if (r != root) { root = r; repaint(); } }
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent& e) override { drag(e); }
    void mouseDrag(const juce::MouseEvent& e) override { drag(e); }
    void mouseDoubleClick(const juce::MouseEvent&) override;
    static constexpr double range = 50.0;   // cents shown up and down

private:
    juce::Rectangle<float> plot() const { return getLocalBounds().toFloat().reduced(0.0f, 18.0f); }
    int column(float x) const;
    void drag(const juce::MouseEvent&);
    std::array<double, 12> cents {};
    int dragging = -1, root = 0;
};

// The Tuning tab. At the left: the presets (factory, then the .scl files saved by the person) with Save,
// Delete and Folder. At the right: the way of tuning (Scale, EDO, Scala, Chord), the root key and A4, the
// controls of that way, and under them one octave of the result against equal temperament.
class TuningPanel : public juce::Component, private juce::ListBoxModel
{
public:
    explicit TuningPanel(SamplerProcessor&);
    void resized() override;
    void paint(juce::Graphics&) override;
    void refresh();   // shows the processor's tuning
    static juce::File userFolder();

private:
    struct Row { juce::String name; bool heading = false; int factory = -1; juce::File file; };
    int getNumRows() override { return (int) rows.size(); }
    void paintListBoxItem(int row, juce::Graphics&, int width, int height, bool selected) override;
    void listBoxItemClicked(int row, const juce::MouseEvent&) override;
    void showRoot(int root);
    void change(std::function<void(tuning::Settings&)> edit);   // edits the tuning; it is no longer a preset
    void save();
    void remove();
    void openScl();

    friend struct PartMapAccess;
    SamplerProcessor& proc;
    std::vector<Row> rows;
    juce::ListBox list { "Tunings", this };
    juce::TextButton saveButton { "Save" }, deleteButton { "Delete" }, folderButton { "Folder" };
    juce::TextButton modeButtons[4] { juce::TextButton("Scale"), juce::TextButton("EDO"), juce::TextButton("Scala"),
                                      juce::TextButton("Chord") };
    juce::ComboBox rootBox;
    std::unique_ptr<juce::ParameterAttachment> rootAttachment;
    juce::Slider a4Slider { juce::Slider::LinearBar, juce::Slider::TextBoxLeft },
        stepsSlider { juce::Slider::LinearBar, juce::Slider::TextBoxLeft };
    juce::Label rootLabel { {}, "Root" }, a4Label { {}, "A4" }, stepsLabel { {}, "Steps" };
    CentsBars bars;
    juce::TextButton sclButton { "Open .scl..." };
    juce::ToggleButton seventhButton { "7th as 7/4" };
    std::unique_ptr<juce::FileChooser> chooser;
    juce::Rectangle<int> listTitle, body, ruler, note;
    tuning::Settings shown;
};
