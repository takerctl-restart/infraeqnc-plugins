#include "PluginEditor.h"

namespace {

inline juce::String U(const char* s) { return juce::String(juce::CharPointer_UTF8(s)); }

struct KnobSpec { const char* id; const char* tip; };

// Three sections. The Cab switch heads the last one.
const char* kSectionNames[3] = { "Drive", "Tone", "Output" };
const std::vector<KnobSpec> kSections[3] = {
    { { ParamId::gain,      u8"歪ませる量です。2 段のクリップに半分ずつかかります" },
      { ParamId::tight,     u8"歪ませる前に低音を削るハイパスです。上げるほど低音が締まります" },
      { ParamId::low,       u8"120 Hz より低い帯域の歪みを足し引きします" },
      { ParamId::mid,       u8"120 Hz から 2.5 kHz までの帯域の歪みを足し引きします" },
      { ParamId::high,      u8"2.5 kHz より高い帯域の歪みを足し引きします" },
      { ParamId::harmonics, u8"偶数次の倍音を足します。高い帯域ではエキサイターの役目もします" } },
    { { ParamId::mud,      u8"300 Hz のこもりを削ります" },
      { ParamId::presence, u8"4 kHz を上げ下げします" },
      { ParamId::lead,     u8"Lead Freq のあたりを持ち上げます。歪ませる前と後の両方にかかるので、音が前に出て伸びます" },
      { ParamId::leadFreq, u8"Lead Boost で持ち上げる中心の周波数です" },
      { ParamId::hiCut,    u8"これより高い音を削ります。Cab を切っても効きます" },
      { ParamId::air,      u8"12 kHz より上を持ち上げます" } },
    { { ParamId::width,  u8"左右に広げる量です。0 % で左右は同じ音になります。どこまで上げても、モノラルにまとめた音は変わりません" },
      { ParamId::gate,   u8"これより小さい音を消すゲートです。左端の Off では働きません" },
      { ParamId::output, u8"出力の音量です" } },
};

const char* kCabTip = u8"キャビネットの特性をオンにします。5 kHz より上を一般的なキャビネットより多く残します";

constexpr int pad = 16, knobW = 101, dial = 64, textH = 18, labelH = 16, titleH = 24;
constexpr int sectionH = titleH + 6 + labelH + dial + textH;
constexpr int kPresetBarHeight = 28;
constexpr int kUserIdBase = 1000;

} // namespace

// ---------------------------------------------------------------- PresetBar

PresetBar::PresetBar(ClearDriveProcessor& p) : proc(p)
{
    list.setTextWhenNothingSelected("(no preset)");
    list.onChange = [this] {
        if (list.getSelectedId() != 0)
            select(list.getSelectedId());
    };
    prev.onClick = [this] { step(-1); };
    next.onClick = [this] { step(1); };
    saveButton.onClick = [this] { save(); };
    deleteButton.onClick = [this] { remove(); };
    folderButton.onClick = [] {
        PresetManager::folder().createDirectory();
        PresetManager::folder().startAsProcess();
    };
    list.setTooltip(U(u8"プリセットを選びます。自分で保存したものは User の下に並びます"));
    prev.setTooltip(U(u8"前のプリセットに切り替えます"));
    next.setTooltip(U(u8"次のプリセットに切り替えます"));
    saveButton.setTooltip(U(u8"今の設定をプリセットとして保存します"));
    deleteButton.setTooltip(U(u8"選んでいる自作のプリセットを消します"));
    folderButton.setTooltip(U(u8"プリセットの保存先のフォルダーを開きます"));
    for (juce::Component* c : { (juce::Component*) &list, (juce::Component*) &prev, (juce::Component*) &next,
                                (juce::Component*) &saveButton, (juce::Component*) &deleteButton,
                                (juce::Component*) &folderButton })
        addAndMakeVisible(c);
    refresh();
}

void PresetBar::resized()
{
    auto r = getLocalBounds();
    folderButton.setBounds(r.removeFromRight(64).reduced(2));
    deleteButton.setBounds(r.removeFromRight(64).reduced(2));
    saveButton.setBounds(r.removeFromRight(64).reduced(2));
    next.setBounds(r.removeFromRight(30).reduced(2));
    prev.setBounds(r.removeFromRight(30).reduced(2));
    list.setBounds(r.reduced(2));
}

void PresetBar::refresh()
{
    auto& pm = proc.presets;
    userNames = pm.userNames();
    list.clear(juce::dontSendNotification);
    list.addSectionHeading("Factory");
    for (int i = 0; i < pm.numFactory(); ++i)
        list.addItem(pm.factoryName(i), i + 1);
    if (!userNames.isEmpty())
    {
        list.addSeparator();
        list.addSectionHeading("User");
        for (int i = 0; i < userNames.size(); ++i)
            list.addItem(userNames[i], kUserIdBase + i);
    }

    const auto current = pm.currentName();
    int id = 0;
    for (int i = 0; i < pm.numFactory(); ++i)
        if (current == pm.factoryName(i))
            id = i + 1;
    if (id == 0 && userNames.contains(current))
        id = kUserIdBase + userNames.indexOf(current);
    list.setSelectedId(id, juce::dontSendNotification);
    deleteButton.setEnabled(id >= kUserIdBase);
}

void PresetBar::select(int itemId)
{
    if (itemId >= kUserIdBase)
        proc.presets.loadUser(userNames[itemId - kUserIdBase]);
    else
        proc.presets.loadFactory(itemId - 1);
    refresh();
}

void PresetBar::step(int delta)
{
    refresh();
    std::vector<int> ids;
    for (int i = 0; i < proc.presets.numFactory(); ++i)
        ids.push_back(i + 1);
    for (int i = 0; i < userNames.size(); ++i)
        ids.push_back(kUserIdBase + i);
    const auto it = std::find(ids.begin(), ids.end(), list.getSelectedId());
    const int pos = it == ids.end() ? (delta > 0 ? -1 : 0) : (int) (it - ids.begin());
    const int n = (int) ids.size();
    select(ids[(size_t) (((pos + delta) % n + n) % n)]);
}

void PresetBar::save()
{
    auto* w = new juce::AlertWindow("Save preset", "Preset name", juce::MessageBoxIconType::NoIcon, this);
    const auto current = proc.presets.currentName();
    w->addTextEditor("name", proc.presets.isFactoryName(current) ? juce::String() : current);
    w->addButton("Save", 1, juce::KeyPress(juce::KeyPress::returnKey));
    w->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    juce::Component::SafePointer<PresetBar> safe(this);
    w->enterModalState(true, juce::ModalCallbackFunction::create([safe, w](int result) {
        if (result != 1 || safe == nullptr)
            return;
        const auto name = juce::File::createLegalFileName(w->getTextEditorContents("name").trim());
        auto& pm = safe->proc.presets;
        if (name.isEmpty())
            return;
        if (pm.isFactoryName(name))
        {
            juce::AlertWindow::showAsync(juce::MessageBoxOptions()
                                             .withIconType(juce::MessageBoxIconType::WarningIcon)
                                             .withTitle("Save preset")
                                             .withMessage("\"" + name + "\" is a factory preset name. Choose another name.")
                                             .withButton("OK")
                                             .withAssociatedComponent(safe.getComponent()),
                                         nullptr);
            return;
        }
        auto write = [safe, name] {
            if (safe == nullptr)
                return;
            if (!safe->proc.presets.saveUser(name))
                juce::AlertWindow::showAsync(juce::MessageBoxOptions()
                                                 .withIconType(juce::MessageBoxIconType::WarningIcon)
                                                 .withTitle("Save preset")
                                                 .withMessage("Could not write to " + PresetManager::folder().getFullPathName())
                                                 .withButton("OK")
                                                 .withAssociatedComponent(safe.getComponent()),
                                             nullptr);
            safe->refresh();
        };
        if (pm.userExists(name))
            juce::AlertWindow::showAsync(juce::MessageBoxOptions()
                                             .withIconType(juce::MessageBoxIconType::QuestionIcon)
                                             .withTitle("Save preset")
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

void PresetBar::remove()
{
    const auto name = proc.presets.currentName();
    if (!userNames.contains(name))
        return;
    juce::Component::SafePointer<PresetBar> safe(this);
    juce::AlertWindow::showAsync(juce::MessageBoxOptions()
                                     .withIconType(juce::MessageBoxIconType::QuestionIcon)
                                     .withTitle("Delete preset")
                                     .withMessage("Delete \"" + name + "\"? The file is removed from "
                                                  + PresetManager::folder().getFullPathName() + ".")
                                     .withButton("Delete")
                                     .withButton("Cancel")
                                     .withAssociatedComponent(this),
                                 [safe, name](int r) {
                                     if (r != 1 || safe == nullptr)
                                         return;
                                     safe->proc.presets.deleteUser(name);
                                     safe->refresh();
                                 });
}

// ---------------------------------------------------------------- Editor

ClearDriveEditor::ClearDriveEditor(ClearDriveProcessor& p) : AudioProcessorEditor(&p), proc(p), presetBar(p)
{
    setLookAndFeel(&lnf);
    addChildComponent(valueEntry);
    addAndMakeVisible(presetBar);
    for (const auto& section : kSections)
        for (const auto& spec : section)
        {
            auto k = std::make_unique<Knob>();
            addAndMakeVisible(k->slider); // first, so the text box is made by this editor's look and feel
            k->slider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
            k->slider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, knobW, textH);
            k->attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(proc.state, spec.id, k->slider);
            auto* prm = proc.state.getParameter(spec.id);
            k->slider.setDoubleClickReturnValue(true, prm->convertFrom0to1(prm->getDefaultValue()));
            k->slider.param = prm;
            k->slider.setTooltip(U(spec.tip) + U(u8"。右クリックで数値を打ち込めます"));
            k->label.setText(prm->getName(32), juce::dontSendNotification);
            k->label.setFont(juce::FontOptions(13.0f));
            k->label.setJustificationType(juce::Justification::centred);
            addAndMakeVisible(k->label);
            knobs.push_back(std::move(k));
        }
    cabButton.setTooltip(U(kCabTip));
    cabAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(proc.state, ParamId::cab, cabButton);
    addAndMakeVisible(cabButton);
    setSize(pad + 6 * knobW + pad, 40 + kPresetBarHeight + 8 + 3 * sectionH + 3 * 24 + pad);
}

ClearDriveEditor::~ClearDriveEditor() { setLookAndFeel(nullptr); }

void ClearDriveEditor::paint(juce::Graphics& g)
{
    g.fillAll(ix::colour::face);
    ix::drawHeader(g, header, "ClearDrive");
    g.setFont(juce::FontOptions(12.0f, juce::Font::bold));
    for (int s = 0; s < 3; ++s)
    {
        if (s < 2)
        {
            g.setColour(ix::colour::dim);
            g.drawText(kSectionNames[s], sectionTitles[s], juce::Justification::centredLeft);
        }
        g.setColour(ix::colour::faceLine);
        g.drawHorizontalLine(sectionTitles[s].getY() - 12, (float) pad, (float) (getWidth() - pad));
    }
}

void ClearDriveEditor::resized()
{
    auto area = getLocalBounds().reduced(pad, 0);
    header = area.removeFromTop(40);
    presetBar.setBounds(area.removeFromTop(kPresetBarHeight));
    area.removeFromTop(8);
    area.removeFromBottom(pad);

    size_t idx = 0;
    for (int s = 0; s < 3; ++s)
    {
        area.removeFromTop(24);
        auto row = area.removeFromTop(sectionH);
        sectionTitles[s] = row.removeFromTop(titleH);
        row.removeFromTop(6);
        if (s == 2) // the Cab switch takes the place of the section title
            cabButton.setBounds(sectionTitles[s].withWidth(96));
        for (size_t c = 0; c < kSections[s].size(); ++c, ++idx)
        {
            auto cell = row.removeFromLeft(knobW);
            knobs[idx]->label.setBounds(cell.removeFromTop(labelH));
            knobs[idx]->slider.setBounds(cell.removeFromTop(dial + textH));
        }
    }
}
