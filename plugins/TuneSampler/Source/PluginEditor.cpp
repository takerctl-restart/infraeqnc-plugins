#include "PluginEditor.h"

namespace {
inline juce::String U(const char* s) { return juce::String(juce::CharPointer_UTF8(s)); }

constexpr int pad = 16, windowW = 1070, windowH = 680, keyboardH = 118, rightW = 170;
constexpr int presetW = 220;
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
const juce::Identifier kTabProperty { "tab" }, kListProperty { "controlList" };
} // namespace

// ---------------------------------------------------------------- Keyboard

void Keyboard::drawWhiteNote(int note, juce::Graphics& g, juce::Rectangle<float> area, bool isDown, bool isOver,
                             juce::Colour lineColour, juce::Colour textColour)
{
    juce::MidiKeyboardComponent::drawWhiteNote(note, g, area, isDown, isOver, lineColour, textColour);
    for (const auto& c : colours)
        if (note >= c.lo && note <= c.hi)
        {
            g.setColour(c.colour.withMultipliedAlpha(0.25f));
            g.fillRect(area.withTrimmedRight(1.0f));
        }
}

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

// ---------------------------------------------------------------- StarButton

juce::Path StarButton::star(juce::Rectangle<float> area)
{
    juce::Path p;
    const float r = juce::jmin(area.getWidth(), area.getHeight()) * 0.5f;
    p.addStar(area.getCentre(), 5, r * 0.45f, r, 0.0f);
    return p;
}

void StarButton::paintButton(juce::Graphics& g, bool over, bool)
{
    const auto p = star(getLocalBounds().toFloat().withSizeKeepingCentre(16.0f, 16.0f));
    const float alpha = isEnabled() ? 1.0f : 0.35f;
    if (getToggleState())
    {
        g.setColour(ix::colour::lampOn.withMultipliedAlpha(alpha));
        g.fillPath(p);
    }
    else
    {
        g.setColour((over ? ix::colour::text : ix::colour::dim).withMultipliedAlpha(alpha));
        g.strokePath(p, juce::PathStrokeType(1.3f, juce::PathStrokeType::curved));
    }
}

// ---------------------------------------------------------------- LibraryPanel

namespace {
constexpr int libRowH = 26, sourceW = 220, starW = 30;
const char* kSourceNames[] = { "Favorites", "Recent" };
}

LibraryPanel::LibraryPanel(std::function<void(const juce::File&)> o) : open(std::move(o))
{
    for (auto* l : { &sourceList, &fileList })
    {
        l->setRowHeight(libRowH);
        l->setColour(juce::ListBox::backgroundColourId, ix::colour::display);
        l->setColour(juce::ListBox::outlineColourId, juce::Colours::transparentBlack);
        l->getViewport()->setScrollBarThickness(8);
        addAndMakeVisible(*l);
    }
    addButton.setTooltip(U(u8"音源を探す場所として左の一覧に加えます"));
    removeButton.setTooltip(U(u8"選んでいるフォルダーを一覧から外します。ファイルは消えません"));
    addButton.onClick = [this] { addFolder(); };
    removeButton.onClick = [this] {
        if (source >= 2)
        {
            library.removeFolder(library.folders()[source - 2]);
            source = 0;
            refresh(current);
        }
    };
    addAndMakeVisible(addButton);
    addAndMakeVisible(removeButton);
}

void LibraryPanel::resized()
{
    auto r = getLocalBounds();
    auto left = r.removeFromLeft(sourceW);
    r.removeFromLeft(16);
    sourceTitle = left.removeFromTop(22);
    auto buttons = left.removeFromBottom(26);
    left.removeFromBottom(6);
    sourceList.setBounds(left);
    const int w = (buttons.getWidth() - 4) / 2;
    addButton.setBounds(buttons.removeFromLeft(w));
    buttons.removeFromLeft(4);
    removeButton.setBounds(buttons);
    fileTitle = r.removeFromTop(22);
    fileList.setBounds(r);
}

void LibraryPanel::paint(juce::Graphics& g)
{
    g.setFont(juce::FontOptions(12.0f, juce::Font::bold));
    g.setColour(ix::colour::dim);
    g.drawText("Library", sourceTitle, juce::Justification::centredLeft);
    const juce::String title = source < 2 ? juce::String(kSourceNames[source])
                                          : library.folders()[source - 2].getFullPathName();
    g.drawText(title, fileTitle, juce::Justification::centredLeft, true);
    if (files.isEmpty())
    {
        // An empty list says what fills it
        static const char* kEmpty[] = { u8"音源の星を押すとここに並びます",
                                        u8"開いた音源がここに並びます",
                                        u8"このフォルダーに開ける音源はありません" };
        g.setFont(juce::FontOptions("Yu Gothic UI", 13.0f, juce::Font::plain));
        g.drawText(U(kEmpty[juce::jmin(source, 2)]), fileList.getBounds().reduced(14, 12).removeFromTop(24),
                   juce::Justification::centredLeft, true);
    }
}

void LibraryPanel::refresh(const juce::File& now)
{
    current = now;
    library.load();
    if (source >= 2 + library.folders().size())
        source = 0;
    sourceList.updateContent();
    sourceList.selectRow(source, true, true);
    fillFiles();
}

void LibraryPanel::fillFiles()
{
    files = source == 0 ? library.favorites()
          : source == 1 ? library.recent()
                        : library.instrumentsIn(library.folders()[source - 2]);
    fileList.updateContent();
    const int i = files.indexOf(current);
    if (i >= 0)
        fileList.selectRow(i, true, true);
    else
        fileList.deselectAllRows();
    removeButton.setEnabled(source >= 2);
    fileList.repaint();
    repaint();
}

void LibraryPanel::chooseSource(int index)
{
    source = juce::jlimit(0, 1 + library.folders().size(), index);
    fileList.scrollToEnsureRowIsOnscreen(0);
    fillFiles();
}

void LibraryPanel::addFolder()
{
    chooser = std::make_unique<juce::FileChooser>("Add a folder", current.getParentDirectory());
    juce::Component::SafePointer<LibraryPanel> safe(this);
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                         [safe](const juce::FileChooser& fc) {
                             const auto dir = fc.getResult();
                             if (safe == nullptr || !dir.isDirectory())
                                 return;
                             safe->library.addFolder(dir);
                             safe->library.load();
                             safe->source = 2 + safe->library.folders().indexOf(dir);
                             safe->refresh(safe->current);
                         });
}

int LibraryPanel::Sources::getNumRows() { return 2 + owner.library.folders().size(); }

void LibraryPanel::Sources::paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool selected)
{
    if (selected)
    {
        g.setColour(ix::colour::text);
        g.fillRect(0, 0, width, height);
    }
    g.setColour(selected ? ix::colour::display : ix::colour::text);
    g.setFont(juce::FontOptions(13.0f));
    const juce::String name = row < 2 ? juce::String(kSourceNames[row])
                                      : owner.library.folders()[row - 2].getFileName();
    g.drawText(name, 10, 0, width - 14, height, juce::Justification::centredLeft, true);
    if (row == 1)
    {
        // Favorites and Recent apart from the folders
        g.setColour(ix::colour::faceLine);
        g.fillRect(0, height - 1, width, 1);
    }
}

void LibraryPanel::Sources::listBoxItemClicked(int row, const juce::MouseEvent&) { owner.chooseSource(row); }

juce::String LibraryPanel::Sources::getTooltipForRow(int row)
{
    if (row >= 2)
        return owner.library.folders()[row - 2].getFullPathName();
    return {};
}

void LibraryPanel::paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool selected)
{
    if (!juce::isPositiveAndBelow(row, files.size()))
        return;
    const auto& f = files.getReference(row);
    if (selected)
    {
        g.setColour(ix::colour::text);
        g.fillRect(0, 0, width, height);
    }
    const auto ink = selected ? ix::colour::display : ix::colour::text;
    const auto p = StarButton::star(juce::Rectangle<float>(0.0f, 0.0f, (float) starW, (float) height).withSizeKeepingCentre(13.0f, 13.0f));
    if (library.isFavorite(f))
    {
        g.setColour(ix::colour::lampOn);
        g.fillPath(p);
    }
    else
    {
        g.setColour(selected ? ix::colour::display.withAlpha(0.5f) : ix::colour::dim.withAlpha(0.6f));
        g.strokePath(p, juce::PathStrokeType(1.1f));
    }
    auto text = juce::Rectangle<int>(starW, 0, width - starW - 10, height);
    g.setColour(f.existsAsFile() ? ink : ink.withAlpha(0.45f));
    g.setFont(juce::FontOptions(13.0f));
    const auto& title = library.title(f);
    const auto& name = title.name;
    const int nameW = juce::jmin(text.getWidth(), (int) juce::GlyphArrangement::getStringWidth(g.getCurrentFont(), name) + 16);
    g.drawText(name, text.removeFromLeft(nameW), juce::Justification::centredLeft, true);
    // Where it is, dimmer: its bank, or the folder it sits in (the full path is in the row's tip)
    g.setColour(selected ? ix::colour::display.withAlpha(0.6f) : ix::colour::dim);
    g.setFont(juce::FontOptions(11.5f));
    g.drawText(title.from, text, juce::Justification::centredLeft, true);
}

void LibraryPanel::listBoxItemClicked(int row, const juce::MouseEvent& e)
{
    if (!juce::isPositiveAndBelow(row, files.size()))
        return;
    const auto f = files[row];
    if (e.x < starW)
    {
        library.setFavorite(f, !library.isFavorite(f));
        refresh(current);
        return;
    }
    open(f);
}

juce::String LibraryPanel::getTooltipForRow(int row)
{
    if (!juce::isPositiveAndBelow(row, files.size()))
        return {};
    return files[row].existsAsFile() ? files[row].getFullPathName()
                                     : U(u8"ファイルが見つかりません") + "\n" + files[row].getFullPathName();
}

// ---------------------------------------------------------------- Editor

SamplerEditor::SamplerEditor(SamplerProcessor& p)
    : AudioProcessorEditor(&p), proc(p), keyboard(p.keyboardState, juce::MidiKeyboardComponent::horizontalKeyboard),
      libraryPanel([this](const juce::File& f) { open(f); }), tuningPanel(p), screenView(p),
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

    starButton.setTooltip(U(u8"お気に入りに入れると Library からすぐ開けます"));
    starButton.onClick = [this] {
        const auto f = proc.instrumentFile();
        if (f == juce::File())
            return;
        libraryPanel.library.setFavorite(f, !libraryPanel.library.isFavorite(f));
        libraryPanel.refresh(f);
        timerCallback();
    };
    presetButton.setTooltip(U(u8"SoundFont の中のどの音色を鳴らすかです"));
    presetButton.onClick = [this] { choosePreset(); };
    addChildComponent(presetButton);
    prevButton.setTooltip(U(u8"同じフォルダーの前の音源です"));
    nextButton.setTooltip(U(u8"同じフォルダーの次の音源です"));
    prevButton.onClick = [this] { step(-1); };
    nextButton.onClick = [this] { step(1); };
    for (juce::Component* c : { (juce::Component*) &starButton, (juce::Component*) &prevButton, (juce::Component*) &nextButton })
        addAndMakeVisible(c);
    addChildComponent(libraryPanel);
    addChildComponent(screenView);
    addChildComponent(tuningPanel);

    tabs.onChange = [this](int i) { showTab(i); };
    addAndMakeVisible(tabs);

    ownButton.setTooltip(U(u8"音源の作者が作った画面です"));
    listButton.setTooltip(U(u8"音源のつまみをすべて並べます。\n作者の画面にないつまみもあります"));
    ownButton.setConnectedEdges(juce::Button::ConnectedOnRight);
    listButton.setConnectedEdges(juce::Button::ConnectedOnLeft);
    for (auto* b : { &ownButton, &listButton })
    {
        b->setColour(juce::TextButton::buttonOnColourId, ix::colour::lampOn);
        b->setColour(juce::TextButton::textColourOnId, ix::colour::display);
        b->onClick = [this, b] {
            proc.state.state.setProperty(kListProperty, b == &listButton, nullptr);
            showScreenChoice();
        };
        addChildComponent(*b);
    }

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
    if (index == 2)
        libraryPanel.refresh(proc.instrumentFile()); // another window may have changed the library
    libraryPanel.setVisible(index == 2);
    screenView.setVisible(instrument && hasScreen);
    showScreenChoice();
    if (index == 1)
        tuningPanel.refresh(); // a saved .scl may have been added meanwhile
    tuningPanel.setVisible(index == 1);
    repaint();
}

void SamplerEditor::showScreenChoice()
{
    const bool list = proc.state.state.getProperty(kListProperty, false);
    screenView.showOwnScreen(!list);
    ownButton.setToggleState(!list, juce::dontSendNotification);
    listButton.setToggleState(list, juce::dontSendNotification);
    for (auto* b : { &ownButton, &listButton })
        b->setVisible(tabs.current() == 0 && hasScreen && screenView.hasBoth());
}

void SamplerEditor::openInstrument()
{
    chooser = std::make_unique<juce::FileChooser>("Open an instrument", proc.instrumentFile(), Library::openWildcard());
    juce::Component::SafePointer<SamplerEditor> safe(this);
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                         [safe](const juce::FileChooser& fc) {
                             const auto file = fc.getResult();
                             if (safe != nullptr && file != juce::File())
                                 safe->open(file);
                         });
}

void SamplerEditor::open(const juce::File& file)
{
    opening = file;
    proc.openInstrument(file);
    libraryPanel.refresh(file);
    timerCallback();
}

void SamplerEditor::choosePreset()
{
    const auto& presets = proc.soundFontPresets();
    const int current = proc.currentPresetIndex();
    // One menu while there is one bank; a submenu per bank otherwise
    juce::PopupMenu menu;
    std::map<int, juce::PopupMenu> banks;
    for (size_t i = 0; i < presets.size(); ++i)
    {
        const auto& p = presets[i];
        banks[p.bank].addItem((int) i + 1, juce::String(p.program).paddedLeft('0', 3) + "  " + p.name, true, (int) i == current);
    }
    if (banks.size() == 1)
        menu = banks.begin()->second;
    else
        for (auto& [bank, sub] : banks)
            menu.addSubMenu("Bank " + juce::String(bank), sub, true, nullptr,
                            current >= 0 && presets[(size_t) current].bank == bank);
    juce::Component::SafePointer<SamplerEditor> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&presetButton).withMinimumWidth(presetButton.getWidth()),
                       [safe](int result) {
                           if (safe == nullptr || result <= 0)
                               return;
                           safe->proc.setCurrentProgram(result - 1);
                           safe->timerCallback();
                       });
}

void SamplerEditor::step(int direction)
{
    const auto f = Library::neighbour(proc.instrumentFile(), direction);
    if (f != juce::File() && f != proc.instrumentFile())
        open(f);
}

void SamplerEditor::timerCallback()
{
    const auto file = proc.instrumentFile();
    auto& library = libraryPanel.library;
    const juce::String name = file == juce::File() ? juce::String("No instrument") : library.title(file).name;
    const bool loading = proc.isLoading() || proc.instrumentPending();
    juce::String info;
    if (file != juce::File())
        info = !file.existsAsFile() ? U(u8"ファイルが見つかりません") + " · " + file.getFullPathName()
             : loading ? U(u8"読み込み中")
             : (file.hasFileExtension("dspreset") ? juce::String("DecentSampler") : file.getFileExtension().substring(1).toUpperCase()) + " · " + juce::String(proc.numRegions()) + U(u8" 個の音");
    if (file != juce::File() && library.title(file).inBank && library.title(file).from != name)
        info = library.title(file).from + " · " + info;
    const bool fav = file != juce::File() && libraryPanel.library.isFavorite(file);
    starButton.setEnabled(file != juce::File());
    if (file != steppedFrom)
    {
        steppedFrom = file;
        const auto beside = file.existsAsFile() ? Library::neighbour(file, 1) : juce::File();
        canStep = beside != juce::File() && beside != file;
    }
    prevButton.setEnabled(canStep);
    nextButton.setEnabled(canStep);
    const auto& presets = proc.soundFontPresets();
    const int preset = proc.currentPresetIndex();
    presetButton.setVisible(!presets.empty());
    const auto presetText = preset >= 0 ? juce::String(presets[(size_t) preset].program).paddedLeft('0', 3) + "  "
                                              + presets[(size_t) preset].name
                                        : juce::String();
    if (presetButton.getButtonText() != presetText)
        presetButton.setButtonText(presetText);
    if (!loading && opening != juce::File())
    {
        if (opening == file && proc.instrumentFound())
        {
            library.addRecent(file);
            if (libraryPanel.isVisible())
                libraryPanel.refresh(file);
        }
        opening = juce::File();
    }
    if (screenView.stale())
    {
        hasScreen = screenView.rebuild();
        keyboard.colours = hasScreen ? proc.screen()->keyColours : std::vector<instui::KeyColour> {};
        keyboard.repaint();
        screenView.setVisible(tabs.current() == 0 && hasScreen);
        showScreenChoice();
        repaint();
    }
    if (proc.keyMap() != shownKeys)
    {
        shownKeys = proc.keyMap();
        repaint(keyBand);
    }
    if (starButton.getToggleState() != fav)
        starButton.setToggleState(fav, juce::dontSendNotification);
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
    ix::drawHeader(g, header, "TuneSampler");

    // Instrument bar
    g.setColour(display);
    g.fillRoundedRectangle(instrumentBar.toFloat(), ix::corner);
    auto bar = instrumentBar.reduced(12, 3).withTrimmedRight(84 + 3 * 28 + 8 + (presetButton.isVisible() ? presetW + 8 : 0));
    g.setColour(ix::colour::text);
    g.setFont(juce::FontOptions(15.0f, juce::Font::bold));
    g.drawText(shownName, bar.removeFromTop(18), juce::Justification::centredLeft, true);
    g.setColour(dim);
    g.setFont(juce::FontOptions("Yu Gothic UI", 11.5f, juce::Font::plain));
    g.drawText(shownInfo, bar, juce::Justification::centredLeft, true);

    // Over the keyboard: amber where a key plays, blue where it switches the instrument's articulation
    for (int k = 21; k <= 108; ++k)
        if (shownKeys[(size_t) k] != keymap::none)
        {
            const auto r = keyboard.getRectangleForKey(k).translated((float) keyboard.getX(), 0.0f);
            g.setColour(shownKeys[(size_t) k] == keymap::plays ? lampOn : juce::Colour(0xff6fa8dc));
            g.fillRect(juce::Rectangle<float>(r.getX(), (float) keyBand.getY(), r.getWidth(), (float) keyBand.getHeight()));
        }

    g.setColour(faceLine);
    g.drawHorizontalLine(tabs.getBottom(), (float) pad, (float) (getWidth() - pad));

    if (tabs.current() == 0 && !hasScreen)
    {
        // Instrument: without the instrument's own screen, a card with what was loaded
        g.setColour(display);
        g.fillRoundedRectangle(instrumentCard.toFloat(), ix::corner);
        auto card = instrumentCard.reduced(24, 20);
        g.setColour(ix::colour::text);
        g.setFont(juce::FontOptions(26.0f, juce::Font::bold));
        g.drawText(shownName, card.removeFromTop(34), juce::Justification::centredLeft, true);
        g.setColour(dim);
        g.setFont(juce::FontOptions("Yu Gothic UI", 13.0f, juce::Font::plain));
        g.drawText(shownInfo, card.removeFromTop(22), juce::Justification::centredLeft, true);
    }
    if (tabs.current() == 0)
    {

        g.setFont(juce::FontOptions(12.0f, juce::Font::bold));
        g.setColour(dim);
        g.drawText("Voice", voiceTitle, juce::Justification::centred);
        g.drawText("Output", outputTitle, juce::Justification::centred);
        g.setColour(faceLine);
        g.drawVerticalLine(commonRuleX, (float) commonArea.getY() + 4.0f, (float) commonArea.getBottom());
    }
}

void SamplerEditor::resized()
{
    auto area = getLocalBounds().reduced(pad, 0);
    header = area.removeFromTop(40);
    instrumentBar = area.removeFromTop(38);
    {
        auto row = instrumentBar;
        openButton.setBounds(row.removeFromRight(84).reduced(8, 7));
        nextButton.setBounds(row.removeFromRight(28).withSizeKeepingCentre(12, 12));
        prevButton.setBounds(row.removeFromRight(28).withSizeKeepingCentre(12, 12));
        starButton.setBounds(row.removeFromRight(28).withSizeKeepingCentre(24, 24));
        row.removeFromRight(8);
        presetButton.setBounds(row.removeFromRight(presetW).reduced(0, 7));
    }
    area.removeFromTop(6);
    auto tabRow = area.removeFromTop(30);
    tabs.setBounds(tabRow);
    tabRow.removeFromRight(rightW + knobGap);
    listButton.setBounds(tabRow.removeFromRight(64).withTrimmedBottom(5));
    ownButton.setBounds(tabRow.removeFromRight(64).withTrimmedBottom(5));
    area.removeFromTop(10);

    area.removeFromBottom(14);
    const auto keys = area.removeFromBottom(keyboardH);
    keyboard.setBounds(keys);
    keyboard.setKeyWidth((float) keys.getWidth() / 52.0f); // 52 white keys across the width
    keyBand = area.removeFromBottom(10).removeFromBottom(5).withTrimmedBottom(1).withX(keys.getX()).withWidth(keys.getWidth());
    content = area;
    libraryPanel.setBounds(content);
    tuningPanel.setBounds(content);

    // Instrument tab: the card (or the instrument's screen) at the left, the common knobs at the right
    auto right = content.removeFromRight(rightW);
    content.removeFromRight(knobGap);
    instrumentCard = content;
    screenView.setBounds(instrumentCard);
    // Two columns, Voice and Output, each with its knobs one under the other over the card's height
    auto placeColumn = [&](juce::Rectangle<int> col, juce::Rectangle<int>& title, int first, int count) {
        title = col.removeFromTop(titleH).withSizeKeepingCentre(knobW, titleH);
        const int step = col.getHeight() / count;
        for (int i = 0; i < count; ++i)
        {
            auto cell = col.removeFromTop(step).withSizeKeepingCentre(knobW, labelH + dial + textH);
            knobs[(size_t) (first + i)]->label.setBounds(cell.removeFromTop(labelH));
            knobs[(size_t) (first + i)]->slider.setBounds(cell);
        }
    };
    commonRuleX = right.getCentreX();
    commonArea = right;
    placeColumn(right.removeFromLeft(rightW / 2), voiceTitle, 0, kNumVoice);
    placeColumn(right, outputTitle, kNumVoice, (int) knobs.size() - kNumVoice);
    content = libraryPanel.getBounds(); // the whole area under the tabs, for the other tabs
}
