#include "PluginEditor.h"

namespace {
inline juce::String U(const char* s) { return juce::String(juce::CharPointer_UTF8(s)); }

constexpr int pad = 16, windowW = 960, windowH = 640, keyboardH = 118, rightW = 264;
constexpr int knobW = 72, dial = 44, textH = 18, labelH = 16, titleH = 22, knobGap = 24;

struct KnobSpec { const char* id; const char* tip; };
const KnobSpec kVoiceKnobs[] = {
    { ParamId::voices,    u8"同時に鳴らせる音の数です。足りないと古い音から消えます" },
    { ParamId::transpose, u8"弾いた鍵から何半音ずらして鳴らすかです" },
    { ParamId::velocity,  u8"弾く強さをどれだけ音に反映するかです。0 % ではいつも一番強く鳴ります" },
};
const KnobSpec kOutputKnobs[] = {
    { ParamId::pan,    u8"左右の釣り合いです" },
    { ParamId::width,  u8"左右の広がりです。0 % で左右は同じ音になります" },
    { ParamId::output, u8"出力の音量です" },
};
constexpr int kNumVoice = (int) std::size(kVoiceKnobs);

const char* kTabNames[] = { "Instrument", "Tuning", "Library" };
const char* kTabTips[] = { u8"音源の画面と、どの音源にも共通のつまみです",
                           u8"音階ごとの音の高さです",
                           u8"お気に入りと最近使った音源です" };
const juce::Identifier kTabProperty { "tab" };
} // namespace

// ---------------------------------------------------------------- Keyboard

void Keyboard::drawBlackNote(int, juce::Graphics& g, juce::Rectangle<float> area, bool isDown, bool isOver, juce::Colour fill)
{
    g.setColour(fill);
    g.fillRect(area);
    if (isDown || isOver)
    {
        g.setColour(findColour(isDown ? keyDownOverlayColourId : mouseOverKeyOverlayColourId));
        g.fillRect(area);
    }
    g.setColour(juce::Colours::white.withAlpha(0.12f)); // a thin edge at the front of the key
    g.fillRect(area.removeFromBottom(3.0f).reduced(2.0f, 0.0f));
}

// ---------------------------------------------------------------- TabBar

TabBar::TabBar(juce::StringArray n, juce::StringArray t) : names(std::move(n)), tips(std::move(t)) {}

juce::Rectangle<int> TabBar::tabArea(int index) const
{
    juce::Font font { juce::FontOptions(13.5f, juce::Font::bold) };
    int x = 0;
    for (int i = 0; i < names.size(); ++i)
    {
        const int w = (int) std::ceil(juce::GlyphArrangement::getStringWidth(font, names[i])) + 32;
        if (i == index)
            return { x, 0, w, getHeight() };
        x += w + 2;
    }
    return {};
}

int TabBar::tabAt(juce::Point<int> p) const
{
    for (int i = 0; i < names.size(); ++i)
        if (tabArea(i).contains(p))
            return i;
    return -1;
}

void TabBar::choose(int index)
{
    index = juce::jlimit(0, names.size() - 1, index);
    if (index == chosen)
        return;
    chosen = index;
    repaint();
    if (onChange)
        onChange(chosen);
}

juce::String TabBar::getTooltip()
{
    const int i = tabAt(getMouseXYRelative());
    return i >= 0 ? tips[i] : juce::String();
}

void TabBar::mouseDown(const juce::MouseEvent& e)
{
    const int i = tabAt(e.getPosition());
    if (i >= 0)
        choose(i);
}

void TabBar::paint(juce::Graphics& g)
{
    const int hover = isMouseOver() ? tabAt(getMouseXYRelative()) : -1;
    g.setFont(juce::FontOptions(13.5f, juce::Font::bold));
    for (int i = 0; i < names.size(); ++i)
    {
        auto r = tabArea(i);
        g.setColour(i == chosen || i == hover ? ix::colour::text : ix::colour::dim);
        g.drawText(names[i], r.withTrimmedBottom(3), juce::Justification::centred);
        if (i == chosen)
        {
            g.setColour(ix::colour::lampOn);
            g.fillRect(r.removeFromBottom(2));
        }
    }
}

// ---------------------------------------------------------------- Editor

SamplerEditor::SamplerEditor(SamplerProcessor& p)
    : AudioProcessorEditor(&p), proc(p), keyboard(p.keyboardState, juce::MidiKeyboardComponent::horizontalKeyboard),
      tabs(juce::StringArray(kTabNames, 3), juce::StringArray(kTabTips, 3))
{
    setLookAndFeel(&lnf);
    addChildComponent(valueEntry);

    // The keyboard spans the whole width: all 88 piano keys, the white keys stretched to fill it
    keyboard.setAvailableRange(21, 108);
    keyboard.setScrollButtonsVisible(false);
    keyboard.setColour(juce::MidiKeyboardComponent::whiteNoteColourId, juce::Colour(0xffd8d7d2));
    keyboard.setColour(juce::MidiKeyboardComponent::blackNoteColourId, juce::Colour(0xff0c0d0e));
    keyboard.setOctaveForMiddleC(4); // middle C reads C4
    keyboard.setColour(juce::MidiKeyboardComponent::keySeparatorLineColourId, juce::Colour(0xff8a8b8e));
    keyboard.setColour(juce::MidiKeyboardComponent::keyDownOverlayColourId, ix::colour::lampOn);
    keyboard.setColour(juce::MidiKeyboardComponent::mouseOverKeyOverlayColourId, ix::colour::lampOn.withAlpha(0.35f));
    keyboard.setColour(juce::MidiKeyboardComponent::shadowColourId, juce::Colours::transparentBlack);
    keyboard.setWantsKeyboardFocus(false);
    addAndMakeVisible(keyboard);

    openButton.setTooltip(U(u8"鳴らす音源のファイルです"));
    openButton.onClick = [this] { openInstrument(); };
    addAndMakeVisible(openButton);

    tabs.onChange = [this](int i) { showTab(i); };
    addAndMakeVisible(tabs);

    auto addKnob = [this](const KnobSpec& spec) {
        auto k = std::make_unique<Knob>();
        addChildComponent(k->slider); // first, so the text box is made by this editor's look and feel
        k->slider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        k->slider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, knobW, textH);
        k->attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(proc.state, spec.id, k->slider);
        auto* prm = proc.state.getParameter(spec.id);
        k->slider.setDoubleClickReturnValue(true, prm->convertFrom0to1(prm->getDefaultValue()));
        k->slider.param = prm;
        k->slider.setTooltip(U(spec.tip));
        k->label.setText(prm->getName(32), juce::dontSendNotification);
        k->label.setFont(juce::FontOptions(12.0f));
        k->label.setJustificationType(juce::Justification::centred);
        addChildComponent(k->label);
        knobs.push_back(std::move(k));
    };
    for (const auto& s : kVoiceKnobs)
        addKnob(s);
    for (const auto& s : kOutputKnobs)
        addKnob(s);

    setSize(windowW, windowH);
    // The window opens on the tab it was left on
    tabs.choose((int) proc.state.state.getProperty(kTabProperty, 0));
    showTab(tabs.current());
    timerCallback();
    startTimerHz(10);
}

SamplerEditor::~SamplerEditor() { setLookAndFeel(nullptr); }

void SamplerEditor::showTab(int index)
{
    proc.state.state.setProperty(kTabProperty, index, nullptr);
    const bool instrument = index == 0;
    for (auto& k : knobs)
    {
        k->slider.setVisible(instrument);
        k->label.setVisible(instrument);
    }
    repaint();
}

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
        repaint();
    }
}

void SamplerEditor::paint(juce::Graphics& g)
{
    using namespace ix::colour;
    g.fillAll(face);
    ix::drawHeader(g, header, "Sampler");

    // Instrument bar
    g.setColour(display);
    g.fillRoundedRectangle(instrumentBar.toFloat(), ix::corner);
    auto bar = instrumentBar.reduced(12, 3).withTrimmedRight(100);
    g.setColour(ix::colour::text);
    g.setFont(juce::FontOptions(15.0f, juce::Font::bold));
    g.drawText(shownName, bar.removeFromTop(18), juce::Justification::centredLeft, true);
    g.setColour(dim);
    g.setFont(juce::FontOptions("Yu Gothic UI", 11.5f, juce::Font::plain));
    g.drawText(shownInfo, bar, juce::Justification::centredLeft, true);

    g.setColour(faceLine);
    g.drawHorizontalLine(tabs.getBottom(), (float) pad, (float) (getWidth() - pad));

    if (tabs.current() == 0)
    {
        // Instrument: the instrument's own screen goes here; without one, a card with what was loaded
        g.setColour(display);
        g.fillRoundedRectangle(instrumentCard.toFloat(), ix::corner);
        auto card = instrumentCard.reduced(24, 20);
        g.setColour(ix::colour::text);
        g.setFont(juce::FontOptions(26.0f, juce::Font::bold));
        g.drawText(shownName, card.removeFromTop(34), juce::Justification::centredLeft, true);
        g.setColour(dim);
        g.setFont(juce::FontOptions("Yu Gothic UI", 13.0f, juce::Font::plain));
        g.drawText(shownInfo, card.removeFromTop(22), juce::Justification::centredLeft, true);

        g.setFont(juce::FontOptions(12.0f, juce::Font::bold));
        g.setColour(dim);
        g.drawText("Voice", voiceTitle, juce::Justification::centredLeft);
        g.drawText("Output", outputTitle, juce::Justification::centredLeft);
        g.setColour(faceLine);
        g.drawHorizontalLine(outputRuleY, (float) outputTitle.getX(), (float) (getWidth() - pad));
    }
}

void SamplerEditor::resized()
{
    auto area = getLocalBounds().reduced(pad, 0);
    header = area.removeFromTop(40);
    instrumentBar = area.removeFromTop(38);
    openButton.setBounds(instrumentBar.withLeft(instrumentBar.getRight() - 84).reduced(8, 7));
    area.removeFromTop(6);
    tabs.setBounds(area.removeFromTop(30));
    area.removeFromTop(10);

    area.removeFromBottom(14);
    const auto keys = area.removeFromBottom(keyboardH);
    keyboard.setBounds(keys);
    keyboard.setKeyWidth((float) keys.getWidth() / 52.0f); // 52 white keys across the width
    area.removeFromBottom(10);
    content = area;

    // Instrument tab: the card (or the instrument's screen) at the left, the common knobs at the right
    auto right = content.removeFromRight(rightW);
    content.removeFromRight(knobGap);
    instrumentCard = content;
    auto placeRow = [&](juce::Rectangle<int>& col, int first, int count) {
        auto row = col.removeFromTop(labelH + dial + textH);
        for (int i = 0; i < count; ++i)
        {
            auto cell = row.removeFromLeft(rightW / 3).withSizeKeepingCentre(knobW, row.getHeight());
            knobs[(size_t) (first + i)]->label.setBounds(cell.removeFromTop(labelH));
            knobs[(size_t) (first + i)]->slider.setBounds(cell);
        }
    };
    voiceTitle = right.removeFromTop(titleH);
    placeRow(right, 0, kNumVoice);
    right.removeFromTop(18);
    outputRuleY = right.getY() - 9;
    outputTitle = right.removeFromTop(titleH);
    placeRow(right, kNumVoice, (int) knobs.size() - kNumVoice);
    content = instrumentCard.getUnion(right.withHeight(instrumentCard.getHeight())); // the whole area under the tabs, for the other tabs
}
