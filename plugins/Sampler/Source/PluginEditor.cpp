#include "PluginEditor.h"

namespace {
inline juce::String U(const char* s) { return juce::String(juce::CharPointer_UTF8(s)); }
constexpr int pad = 16, width = 960, height = 640, keyboardH = 118;
} // namespace

SamplerEditor::SamplerEditor(SamplerProcessor& p)
    : AudioProcessorEditor(&p), proc(p), keyboard(p.keyboardState, juce::MidiKeyboardComponent::horizontalKeyboard)
{
    setLookAndFeel(&lnf);

    // The keyboard spans the whole width: all 88 piano keys, the white keys stretched to fill it
    keyboard.setAvailableRange(21, 108);
    keyboard.setScrollButtonsVisible(false);
    keyboard.setColour(juce::MidiKeyboardComponent::whiteNoteColourId, juce::Colour(0xffd8d7d2));
    keyboard.setColour(juce::MidiKeyboardComponent::blackNoteColourId, juce::Colour(0xff1c1d20));
    keyboard.setColour(juce::MidiKeyboardComponent::keySeparatorLineColourId, juce::Colour(0xff8a8b8e));
    keyboard.setColour(juce::MidiKeyboardComponent::keyDownOverlayColourId, ix::colour::lampOn);
    keyboard.setColour(juce::MidiKeyboardComponent::mouseOverKeyOverlayColourId, ix::colour::lampOn.withAlpha(0.35f));
    keyboard.setColour(juce::MidiKeyboardComponent::shadowColourId, juce::Colours::transparentBlack);
    keyboard.setWantsKeyboardFocus(false);
    addAndMakeVisible(keyboard);

    openButton.setTooltip(U(u8"鳴らす音源のファイルです"));
    openButton.onClick = [this] { openInstrument(); };
    addAndMakeVisible(openButton);

    setSize(width, height);
    timerCallback();
    startTimerHz(10);
}

SamplerEditor::~SamplerEditor() { setLookAndFeel(nullptr); }

void SamplerEditor::openInstrument()
{
    chooser = std::make_unique<juce::FileChooser>("Open an instrument", proc.instrumentFile(), "*.sfz");
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                         [this](const juce::FileChooser& fc) {
                             const auto file = fc.getResult();
                             if (file != juce::File())
                                 proc.loadInstrument(file);
                             timerCallback();
                         });
}

void SamplerEditor::timerCallback()
{
    const auto file = proc.instrumentFile();
    const juce::String name = file == juce::File() ? juce::String("No instrument") : file.getFileNameWithoutExtension();
    juce::String info;
    if (file != juce::File())
        info = !file.existsAsFile() ? U(u8"ファイルが見つかりません") + " · " + file.getFullPathName()
             : file.getFileExtension().substring(1).toUpperCase() + " · " + juce::String(proc.numRegions()) + U(u8" 個の音");
    if (name != shownName || info != shownInfo)
    {
        shownName = name;
        shownInfo = info;
        repaint(instrumentBar);
    }
}

void SamplerEditor::paint(juce::Graphics& g)
{
    g.fillAll(ix::colour::face);
    ix::drawHeader(g, header, "Sampler");

    g.setColour(ix::colour::display);
    g.fillRoundedRectangle(instrumentBar.toFloat(), ix::corner);
    auto text = instrumentBar.reduced(12, 3).withTrimmedRight(100);
    g.setColour(ix::colour::text);
    g.setFont(juce::FontOptions(15.0f, juce::Font::bold));
    g.drawText(shownName, text.removeFromTop(18), juce::Justification::centredLeft, true);
    g.setColour(ix::colour::dim);
    g.setFont(juce::FontOptions("Yu Gothic UI", 11.5f, juce::Font::plain));
    g.drawText(shownInfo, text, juce::Justification::centredLeft, true);
}

void SamplerEditor::resized()
{
    auto area = getLocalBounds().reduced(pad, 0);
    header = area.removeFromTop(40);
    instrumentBar = area.removeFromTop(38);
    openButton.setBounds(instrumentBar.withLeft(instrumentBar.getRight() - 84).reduced(8, 7));
    area.removeFromBottom(14);
    const auto keys = area.removeFromBottom(keyboardH);
    keyboard.setBounds(keys);
    // 52 white keys across the width
    keyboard.setKeyWidth((float) keys.getWidth() / 52.0f);
}
