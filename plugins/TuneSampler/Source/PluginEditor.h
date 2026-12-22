#pragma once

#include "PluginProcessor.h"
#include <juce_audio_utils/juce_audio_utils.h>
#include "infraeqnc/InfraeqncLookAndFeel.h"
#include "infraeqnc/ValueEntry.h"
#include "Library.h"
#include "TuningPanel.h"
#include "InstrumentScreen.h"

// JUCE's keyboard with plain black keys (its own draws them light grey on top)
class Keyboard : public juce::MidiKeyboardComponent
{
public:
    using juce::MidiKeyboardComponent::MidiKeyboardComponent;
    void drawBlackNote(int note, juce::Graphics&, juce::Rectangle<float> area, bool isDown, bool isOver,
                       juce::Colour noteFillColour) override;
    void drawWhiteNote(int note, juce::Graphics&, juce::Rectangle<float> area, bool isDown, bool isOver,
                       juce::Colour lineColour, juce::Colour textColour) override;
    std::vector<instui::KeyColour> colours;   // a DecentSampler screen's tints on the white keys
};

// The tabs under the instrument bar: their names as text, the chosen one underlined in amber.
class TabBar : public juce::Component, public juce::SettableTooltipClient
{
public:
    TabBar(juce::StringArray names, juce::StringArray tips);
    std::function<void(int)> onChange;
    int current() const { return chosen; }
    void choose(int index);
    juce::String getTooltip() override;
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseMove(const juce::MouseEvent&) override { repaint(); }
    void mouseExit(const juce::MouseEvent&) override { repaint(); }

private:
    friend struct PartMapAccess;
    juce::Rectangle<int> tabArea(int index) const;
    int tabAt(juce::Point<int>) const;
    juce::StringArray names, tips;
    int chosen = 0;
};

// The star in the instrument bar: filled amber when the loaded instrument is a favorite
class StarButton : public juce::Button
{
public:
    StarButton() : juce::Button("Favorite") { setClickingTogglesState(false); }
    void paintButton(juce::Graphics&, bool over, bool down) override;
    static juce::Path star(juce::Rectangle<float> area);
};

// The Library tab. At the left: Favorites, Recent and the folders added to the library. At the right: the
// instruments in the one chosen there; a click opens one, a click on its star makes it a favorite or not.
class LibraryPanel : public juce::Component, private juce::ListBoxModel
{
public:
    explicit LibraryPanel(std::function<void(const juce::File&)> open);
    void resized() override;
    void paint(juce::Graphics&) override;
    void refresh(const juce::File& current);   // reads the library file again and marks the loaded instrument
    Library library;

private:
    friend struct PartMapAccess;
    // The left list is a ListBox of its own; its model is this small class
    struct Sources : juce::ListBoxModel
    {
        LibraryPanel& owner;
        explicit Sources(LibraryPanel& o) : owner(o) {}
        int getNumRows() override;
        void paintListBoxItem(int row, juce::Graphics&, int width, int height, bool selected) override;
        void listBoxItemClicked(int row, const juce::MouseEvent&) override;
        juce::String getTooltipForRow(int row) override;
    };
    int getNumRows() override { return files.size(); }
    void paintListBoxItem(int row, juce::Graphics&, int width, int height, bool selected) override;
    void listBoxItemClicked(int row, const juce::MouseEvent&) override;
    juce::String getTooltipForRow(int row) override;
    void chooseSource(int index);
    void addFolder();
    void fillFiles();

    std::function<void(const juce::File&)> open;
    Sources sources { *this };
    juce::ListBox sourceList { "Sources", &sources }, fileList { "Instruments", this };
    juce::TextButton addButton { "Add Folder" }, removeButton { "Remove" };
    std::unique_ptr<juce::FileChooser> chooser;
    juce::Array<juce::File> files;
    juce::File current;
    int source = 0;   // 0 Favorites, 1 Recent, 2.. the folders
    juce::Rectangle<int> sourceTitle, fileTitle;
};

// The window: the instrument bar at the top, the tabs (Instrument, Tuning, Library) in the middle, and a
// keyboard across the whole width at the bottom.
class SamplerEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit SamplerEditor(SamplerProcessor&);
    ~SamplerEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;

private:
    friend struct PartMapAccess;
    struct Knob
    {
        ix::Slider slider;
        juce::Label label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    };
    void timerCallback() override;
    void openInstrument();
    void showTab(int index);
    void open(const juce::File& file);   // starts reading it; it goes to Recent once it is there
    void showScreenChoice();
    void step(int direction);            // the instrument before or after the loaded one in its folder
    void choosePreset();                 // a SoundFont's presets in a menu

    SamplerProcessor& proc;
    ix::LookAndFeel lnf;
    juce::TooltipWindow tooltips { this, 600 };
    ix::ValueEntry valueEntry;
    Keyboard keyboard;
    juce::TextButton openButton { "Open..." };
    StarButton starButton;
    juce::TextButton presetButton;
    juce::ArrowButton prevButton { "Previous", 0.5f, ix::colour::dim }, nextButton { "Next", 0.0f, ix::colour::dim };
    LibraryPanel libraryPanel;
    TuningPanel tuningPanel;
    InstrumentScreen screenView;
    bool hasScreen = false;
    juce::TextButton ownButton { "Screen" }, listButton { "List" };   // an SFZ with a screen of its own: that or all its controls
    juce::File opening;                  // for Recent
    TabBar tabs;
    std::vector<std::unique_ptr<Knob>> knobs;   // Voice: Voices, Transpose, Velocity; Output: Pan, Width, Output
    std::unique_ptr<juce::FileChooser> chooser;
    juce::Rectangle<int> header, instrumentBar, content, instrumentCard, voiceTitle, outputTitle;
    juce::Rectangle<int> commonArea;   // Voice and Output beside each other, a line between them
    int commonRuleX = 0;
    juce::String shownName, shownInfo;
    juce::File steppedFrom;   // the instrument the arrows were last set for
    bool canStep = false;     // there is another beside it
    keymap::Keys shownKeys {};
    juce::Rectangle<int> keyBand;   // the strip over the keyboard: which keys play, which switch

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SamplerEditor)
};
