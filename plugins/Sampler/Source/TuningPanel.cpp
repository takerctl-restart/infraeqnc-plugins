#include "TuningPanel.h"
#include "Library.h"
#include "infraeqnc/InfraeqncLookAndFeel.h"

namespace {
inline juce::String U(const char* s) { return juce::String(juce::CharPointer_UTF8(s)); }
constexpr int listW = 220, rowH = 26;
const char* kModeTips[] = { u8"12 の音それぞれの高さをずらします", u8"1 オクターブを等しい幅に分けます",
                            u8"Scala ファイルの音階で鳴らします", u8"和音が濁らないよう弾くたびに合わせます" };
} // namespace

// ---------------------------------------------------------------- CentsBars

int CentsBars::column(float x) const { return juce::jlimit(0, 11, (int) (x / (float) getWidth() * 12.0f)); }

void CentsBars::drag(const juce::MouseEvent& e)
{
    if (!e.mouseWasDraggedSinceMouseDown() || dragging < 0)
        dragging = column((float) e.x); // the column the drag started in, wherever it goes
    if (e.getNumberOfClicks() > 1)
        return;
    const auto p = plot();
    const double v = juce::jlimit(-range, range, (p.getCentreY() - (float) e.y) / (p.getHeight() * 0.5f) * range);
    const double rounded = std::round(v * 10.0) / 10.0;
    if (onChange)
        onChange(dragging, rounded);
}

void CentsBars::mouseDoubleClick(const juce::MouseEvent& e)
{
    if (onChange)
        onChange(column((float) e.x), 0.0);
}

void CentsBars::paint(juce::Graphics& g)
{
    using namespace ix::colour;
    const auto p = plot();
    g.setColour(display);
    g.fillRoundedRectangle(p, ix::corner);
    g.setColour(grid);
    for (double c : { -25.0, 25.0 })
        g.drawHorizontalLine((int) (p.getCentreY() - (float) (c / range) * p.getHeight() * 0.5f), p.getX(), p.getRight());
    g.setColour(faceLine);
    g.drawHorizontalLine((int) p.getCentreY(), p.getX(), p.getRight());
    const float w = p.getWidth() / 12.0f;
    for (int i = 0; i < 12; ++i)
    {
        const auto col = juce::Rectangle<float>(p.getX() + w * (float) i, p.getY(), w, p.getHeight());
        const double c = cents[(size_t) i];
        const float h = (float) (std::abs(juce::jlimit(-range, range, c)) / range) * p.getHeight() * 0.5f;
        auto bar = juce::Rectangle<float>(col.getX() + w * 0.25f, c >= 0 ? p.getCentreY() - h : p.getCentreY(), w * 0.5f, h);
        g.setColour(lampOn);
        g.fillRect(bar.getHeight() < 1.0f ? bar.withHeight(1.0f) : bar);
        g.setFont(juce::FontOptions(11.0f));
        g.setColour(c == 0.0 ? dim : ix::colour::text);
        g.drawText((c > 0 ? "+" : "") + juce::String(c, std::abs(c - std::round(c)) < 0.05 ? 0 : 1),
                   juce::Rectangle<float>(col.getX(), 0.0f, w, 16.0f), juce::Justification::centred);
        g.setColour(dim);
        g.setFont(juce::FontOptions(12.0f, juce::Font::bold));
        g.drawText(tuning::noteName(i), juce::Rectangle<float>(col.getX(), p.getBottom() + 2.0f, w, 16.0f), juce::Justification::centred);
    }
}

// ---------------------------------------------------------------- TuningPanel

juce::File TuningPanel::userFolder() { return Library::defaultDir().getChildFile("Tunings"); }

TuningPanel::TuningPanel(SamplerProcessor& p) : proc(p)
{
    list.setRowHeight(rowH);
    list.setColour(juce::ListBox::backgroundColourId, ix::colour::display);
    list.setColour(juce::ListBox::outlineColourId, juce::Colours::transparentBlack);
    list.getViewport()->setScrollBarThickness(8);
    saveButton.setTooltip(U(u8"今の音律を .scl ファイルとして残します"));
    deleteButton.setTooltip(U(u8"選んでいる自作の音律を消します"));
    folderButton.setTooltip(U(u8"音律の保存先のフォルダーを開きます"));
    saveButton.onClick = [this] { save(); };
    deleteButton.onClick = [this] { remove(); };
    folderButton.onClick = [] {
        userFolder().createDirectory();
        userFolder().startAsProcess();
    };
    for (int i = 0; i < 4; ++i)
    {
        auto& b = modeButtons[i];
        b.setClickingTogglesState(false);
        b.setColour(juce::TextButton::buttonOnColourId, ix::colour::lampOn);
        b.setColour(juce::TextButton::textColourOnId, ix::colour::display);
        b.setConnectedEdges((i > 0 ? juce::Button::ConnectedOnLeft : 0) | (i < 3 ? juce::Button::ConnectedOnRight : 0));
        b.setTooltip(U(kModeTips[i]));
        b.onClick = [this, i] { change([i](tuning::Settings& s) { s.mode = (tuning::Mode) i; }); };
        addAndMakeVisible(b);
    }
    for (int i = 0; i < 12; ++i)
        rootBox.addItem(tuning::noteName(i), i + 1);
    rootBox.setTooltip(U(u8"音階の始まりの音です。この音は普段の高さのままです"));
    rootBox.onChange = [this] {
        const int r = rootBox.getSelectedId() - 1;
        if (r >= 0 && r != proc.getTuning().root)
        {
            auto s = proc.getTuning();
            s.root = r; // a performance setting: the preset stays chosen
            proc.setTuning(s);
            refresh();
        }
    };
    a4Slider.setRange(415.0, 466.0, 0.1);
    a4Slider.setTextValueSuffix(" Hz");
    a4Slider.setDoubleClickReturnValue(true, 440.0);
    a4Slider.setTooltip(U(u8"全体の基準の高さです"));
    a4Slider.onValueChange = [this] {
        auto s = proc.getTuning();
        if (std::abs(s.a4 - a4Slider.getValue()) > 1e-6)
        {
            s.a4 = a4Slider.getValue();
            proc.setTuning(s);
            refresh();
        }
    };
    stepsSlider.setRange(5.0, 72.0, 1.0);
    stepsSlider.setDoubleClickReturnValue(true, 19.0);
    stepsSlider.setTooltip(U(u8"1 オクターブをいくつに分けるかです"));
    stepsSlider.onValueChange = [this] {
        const int n = (int) stepsSlider.getValue();
        if (n != proc.getTuning().steps)
            change([n](tuning::Settings& s) { s.steps = n; });
    };
    for (auto* sl : { &a4Slider, &stepsSlider })
    {
        sl->setColour(juce::Slider::trackColourId, ix::colour::knobRim);
        sl->setColour(juce::Slider::backgroundColourId, ix::colour::display);
        sl->setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    }
    for (auto* l : { &rootLabel, &a4Label, &stepsLabel })
    {
        l->setFont(juce::FontOptions(12.0f, juce::Font::bold));
        l->setJustificationType(juce::Justification::centredRight);
    }
    bars.setTooltip(U(u8"その音を何セント上げ下げするかです"));
    bars.onChange = [this](int pc, double c) { change([pc, c](tuning::Settings& s) { s.cents[(size_t) pc] = c; }); };
    sclButton.setTooltip(U(u8"使う .scl ファイルです"));
    sclButton.onClick = [this] { openScl(); };
    seventhButton.setTooltip(U(u8"短 7 度をよりよく溶け合う 7/4 にします"));
    seventhButton.onClick = [this] {
        const bool on = seventhButton.getToggleState();
        change([on](tuning::Settings& s) { s.harmonicSeventh = on; });
    };
    for (juce::Component* c : { (juce::Component*) &list, (juce::Component*) &saveButton, (juce::Component*) &deleteButton,
                                (juce::Component*) &folderButton, (juce::Component*) &rootBox, (juce::Component*) &a4Slider,
                                (juce::Component*) &rootLabel, (juce::Component*) &a4Label })
        addAndMakeVisible(c);
    for (juce::Component* c : { (juce::Component*) &bars, (juce::Component*) &stepsSlider, (juce::Component*) &stepsLabel,
                                (juce::Component*) &sclButton, (juce::Component*) &seventhButton })
        addChildComponent(c);
    refresh();
}

void TuningPanel::change(std::function<void(tuning::Settings&)> edit)
{
    auto s = proc.getTuning();
    edit(s);
    // The factory preset or the file it came from is left behind
    if (!(s == proc.getTuning()))
    {
        s.name = "Custom";
        proc.setTuning(s);
    }
    refresh();
}

void TuningPanel::resized()
{
    auto r = getLocalBounds();
    auto left = r.removeFromLeft(listW);
    r.removeFromLeft(24);
    listTitle = left.removeFromTop(22);
    auto buttons = left.removeFromBottom(26);
    left.removeFromBottom(6);
    list.setBounds(left);
    constexpr int gapW = 4;
    const int w = (buttons.getWidth() - 2 * gapW) / 3;
    saveButton.setBounds(buttons.removeFromLeft(w));
    buttons.removeFromLeft(gapW);
    deleteButton.setBounds(buttons.removeFromLeft(w));
    buttons.removeFromLeft(gapW);
    folderButton.setBounds(buttons);

    auto top = r.removeFromTop(28);
    for (auto& b : modeButtons)
        b.setBounds(top.removeFromLeft(72));
    a4Slider.setBounds(top.removeFromRight(120));
    a4Label.setBounds(top.removeFromRight(34));
    top.removeFromRight(16);
    rootBox.setBounds(top.removeFromRight(68));
    rootLabel.setBounds(top.removeFromRight(44));
    r.removeFromTop(14);
    ruler = r.removeFromBottom(56);
    r.removeFromBottom(12);
    body = r;
    bars.setBounds(body);
    auto row = body.withHeight(26);
    stepsLabel.setBounds(row.removeFromLeft(48));
    row.removeFromLeft(8);
    stepsSlider.setBounds(row.removeFromLeft(220));
    sclButton.setBounds(body.withSize(140, 26));
    seventhButton.setBounds(body.withSize(200, 26));
    note = body.withTrimmedTop(40);
}

void TuningPanel::refresh()
{
    const auto& t = proc.getTuning();
    shown = t;
    rows.clear();
    rows.push_back({ "Factory", true });
    const auto f = tuning::factory();
    for (int i = 0; i < (int) f.size(); ++i)
        rows.push_back({ f[(size_t) i].name, false, i });
    auto files = userFolder().findChildFiles(juce::File::findFiles, false, "*.scl");
    files.sort();
    if (!files.isEmpty())
    {
        rows.push_back({ "User", true });
        for (const auto& file : files)
            rows.push_back({ file.getFileNameWithoutExtension(), false, -1, file });
    }
    list.updateContent();
    int selected = -1;
    for (int i = 0; i < (int) rows.size() && selected < 0; ++i)
        if (!rows[(size_t) i].heading && rows[(size_t) i].name == t.name)
            selected = i;
    if (selected >= 0)
        list.selectRow(selected, true, true);
    else
        list.deselectAllRows();
    deleteButton.setEnabled(selected >= 0 && rows[(size_t) selected].factory < 0);
    saveButton.setEnabled(t.mode != tuning::chord);

    for (int i = 0; i < 4; ++i)
        modeButtons[i].setToggleState(i == (int) t.mode, juce::dontSendNotification);
    rootBox.setSelectedId(t.root + 1, juce::dontSendNotification);
    a4Slider.setValue(t.a4, juce::dontSendNotification);
    stepsSlider.setValue(t.steps, juce::dontSendNotification);
    seventhButton.setToggleState(t.harmonicSeventh, juce::dontSendNotification);
    bars.setCents(t.cents);
    bars.setVisible(t.mode == tuning::scale);
    stepsSlider.setVisible(t.mode == tuning::edo);
    stepsLabel.setVisible(t.mode == tuning::edo);
    sclButton.setVisible(t.mode == tuning::scala);
    seventhButton.setVisible(t.mode == tuning::chord);
    // Root matters where a scale starts from it
    rootBox.setEnabled(t.mode == tuning::edo || t.mode == tuning::scala);
    list.repaint();
    repaint();
}

void TuningPanel::paint(juce::Graphics& g)
{
    using namespace ix::colour;
    g.setFont(juce::FontOptions(12.0f, juce::Font::bold));
    g.setColour(dim);
    g.drawText("Tunings", listTitle, juce::Justification::centredLeft);
    // The bars' track (the look and feel draws only the filled part)
    g.setColour(display);
    for (auto* sl : { &a4Slider, &stepsSlider })
        if (sl->isVisible())
            g.fillRoundedRectangle(sl->getBounds().toFloat(), ix::corner);

    // What the chosen way gives, in words where it has no controls of its own
    g.setFont(juce::FontOptions("Yu Gothic UI", 13.0f, juce::Font::plain));
    juce::String words;
    if (shown.mode == tuning::edo)
        words = "1 step = " + juce::String(1200.0 / shown.steps, 2) + " cents";
    else if (shown.mode == tuning::scala)
    {
        const auto scl = tuning::parseScl(shown.scl);
        words = scl.ok() ? scl.description + "\n" + juce::String((int) scl.degrees.size()) + U(u8" 音 · 周期 ")
                              + juce::String(scl.degrees.back(), 2) + " cents"
                        : U(u8".scl ファイルを開くと、その音階で鳴ります");
    }
    else if (shown.mode == tuning::chord)
        words = U(u8"新しく弾いた音を、押さえている一番低い音に対して純正の響きに合わせます。\n"
                 u8"鳴っている音の高さは変わりません");
    g.setColour(ix::colour::text);
    g.drawFittedText(words, note.removeFromTop(60), juce::Justification::topLeft, 3);

    // One octave from the root: equal temperament as grey marks with the note names, this tuning in amber
    const auto r = ruler.toFloat();
    g.setColour(display);
    g.fillRoundedRectangle(r, ix::corner);
    const auto line = r.reduced(16.0f, 0.0f);
    auto x = [&](double cents) { return line.getX() + (float) (cents / 1200.0) * line.getWidth(); };
    g.setFont(juce::FontOptions(11.0f));
    const int root = shown.mode == tuning::scale || shown.mode == tuning::chord ? 0 : shown.root;
    for (int i = 0; i <= 12; ++i)
    {
        g.setColour(grid.brighter(0.3f));
        g.fillRect(x(100.0 * i) - 0.5f, r.getY() + 8.0f, 1.0f, 20.0f);
        g.setColour(dim);
        g.drawText(tuning::noteName(root + i), juce::Rectangle<float>(x(100.0 * i) - 20.0f, r.getBottom() - 22.0f, 40.0f, 16.0f),
                   juce::Justification::centred);
    }
    std::vector<double> marks;
    if (shown.mode == tuning::chord)
        for (int i = 0; i <= 12; ++i)
            marks.push_back(tuning::justInterval(i, shown.harmonicSeventh));
    else
    {
        const int k0 = 60 + root;
        for (int i = 0; i <= 96; ++i)
        {
            const double c = shown.keyCents(k0 + i) - shown.keyCents(k0);
            if (c > 1200.5)
                break;
            marks.push_back(c);
        }
    }
    g.setColour(lampOn);
    for (double c : marks)
        if (c >= -0.5 && c <= 1200.5)
            g.fillRect(x(c) - 1.0f, r.getY() + 12.0f, 2.0f, 14.0f);
}

void TuningPanel::paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool selected)
{
    if (!juce::isPositiveAndBelow(row, (int) rows.size()))
        return;
    const auto& r = rows[(size_t) row];
    if (r.heading)
    {
        g.setColour(ix::colour::dim);
        g.setFont(juce::FontOptions(11.0f));
        g.drawText(r.name, 10, 0, width - 14, height, juce::Justification::bottomLeft);
        return;
    }
    if (selected)
    {
        g.setColour(ix::colour::text);
        g.fillRect(0, 0, width, height);
    }
    g.setColour(selected ? ix::colour::display : ix::colour::text);
    g.setFont(juce::FontOptions(13.0f));
    g.drawText(r.name, 10, 0, width - 14, height, juce::Justification::centredLeft, true);
}

void TuningPanel::listBoxItemClicked(int row, const juce::MouseEvent&)
{
    if (!juce::isPositiveAndBelow(row, (int) rows.size()) || rows[(size_t) row].heading)
    {
        refresh();
        return;
    }
    const auto& r = rows[(size_t) row];
    const auto now = proc.getTuning();
    tuning::Settings s;
    if (r.factory >= 0)
        s = tuning::factory()[(size_t) r.factory];
    else
    {
        s.mode = tuning::scala;
        s.scl = r.file.loadFileAsString();
        s.name = r.name;
    }
    // Root and A4 belong to the playing, not to the preset
    s.root = now.root;
    s.a4 = now.a4;
    proc.setTuning(s);
    refresh();
}

void TuningPanel::openScl()
{
    chooser = std::make_unique<juce::FileChooser>("Open a Scala file", userFolder(), "*.scl");
    juce::Component::SafePointer<TuningPanel> safe(this);
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                         [safe](const juce::FileChooser& fc) {
                             const auto file = fc.getResult();
                             if (safe == nullptr || !file.existsAsFile())
                                 return;
                             const auto text = file.loadFileAsString();
                             if (!tuning::parseScl(text).ok())
                             {
                                 juce::AlertWindow::showAsync(juce::MessageBoxOptions()
                                                                  .withIconType(juce::MessageBoxIconType::WarningIcon)
                                                                  .withTitle("Open a Scala file")
                                                                  .withMessage(file.getFileName() + " is not a Scala scale.")
                                                                  .withButton("OK")
                                                                  .withAssociatedComponent(safe.getComponent()),
                                                              nullptr);
                                 return;
                             }
                             auto s = safe->proc.getTuning();
                             s.mode = tuning::scala;
                             s.scl = text;
                             s.name = file.getFileNameWithoutExtension();
                             safe->proc.setTuning(s);
                             safe->refresh();
                         });
}

void TuningPanel::save()
{
    auto* w = new juce::AlertWindow("Save tuning", "Name", juce::MessageBoxIconType::NoIcon, this);
    const auto& t = proc.getTuning();
    w->addTextEditor("name", t.name == "Custom" ? juce::String() : t.name);
    w->addButton("Save", 1, juce::KeyPress(juce::KeyPress::returnKey));
    w->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    juce::Component::SafePointer<TuningPanel> safe(this);
    w->enterModalState(true, juce::ModalCallbackFunction::create([safe, w](int result) {
        if (result != 1 || safe == nullptr)
            return;
        const auto name = juce::File::createLegalFileName(w->getTextEditorContents("name").trim());
        if (name.isEmpty())
            return;
        const auto file = userFolder().getChildFile(name + ".scl");
        auto write = [safe, name, file] {
            if (safe == nullptr)
                return;
            auto s = safe->proc.getTuning();
            s.name = name;
            userFolder().createDirectory();
            if (!file.replaceWithText(s.sclText()))
            {
                juce::AlertWindow::showAsync(juce::MessageBoxOptions()
                                                 .withIconType(juce::MessageBoxIconType::WarningIcon)
                                                 .withTitle("Save tuning")
                                                 .withMessage("Could not write to " + userFolder().getFullPathName())
                                                 .withButton("OK")
                                                 .withAssociatedComponent(safe.getComponent()),
                                             nullptr);
                return;
            }
            // It is now that file: a Scala scale under its name
            s.mode = tuning::scala;
            s.scl = file.loadFileAsString();
            safe->proc.setTuning(s);
            safe->refresh();
        };
        if (file.existsAsFile())
            juce::AlertWindow::showAsync(juce::MessageBoxOptions()
                                             .withIconType(juce::MessageBoxIconType::QuestionIcon)
                                             .withTitle("Save tuning")
                                             .withMessage("\"" + name + "\" already exists. Overwrite it?")
                                             .withButton("Overwrite")
                                             .withButton("Cancel")
                                             .withAssociatedComponent(safe.getComponent()),
                                         [write](int r) {
                                             if (r == 1)
                                                 write();
                                         });
        else
            write();
    }), true);
}

void TuningPanel::remove()
{
    const auto file = userFolder().getChildFile(proc.getTuning().name + ".scl");
    if (!file.existsAsFile())
        return;
    juce::Component::SafePointer<TuningPanel> safe(this);
    juce::AlertWindow::showAsync(juce::MessageBoxOptions()
                                     .withIconType(juce::MessageBoxIconType::QuestionIcon)
                                     .withTitle("Delete tuning")
                                     .withMessage("Delete \"" + file.getFileNameWithoutExtension() + "\"? The file is removed from "
                                                  + userFolder().getFullPathName() + ".")
                                     .withButton("Delete")
                                     .withButton("Cancel")
                                     .withAssociatedComponent(this),
                                 [safe, file](int r) {
                                     if (r != 1 || safe == nullptr)
                                         return;
                                     file.deleteFile();
                                     auto s = safe->proc.getTuning();
                                     s.name = "Custom"; // the scale keeps playing; it is no file now
                                     safe->proc.setTuning(s);
                                     safe->refresh();
                                 });
}
