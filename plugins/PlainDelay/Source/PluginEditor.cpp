#include "PluginEditor.h"

namespace {

inline juce::String U(const char* s) { return juce::String(juce::CharPointer_UTF8(s)); }

enum { kTimeL, kNoteL, kTimeR, kNoteR, kFeedback, kSmear, kDrive, kWobble, kWidth, kDucking, kMix };
struct KnobSpec { const char* id; const char* name; bool big; const char* tip; };
const char* const kLeftTip = u8"左側で繰り返すまでの時間です。Link が入っているときは、左右ともこの時間になります";
const char* const kRightTip = u8"右側で繰り返すまでの時間です。Link を切ったときに使われます";
const KnobSpec kKnobs[] = {
    { ParamId::timeL,    "Time L",   true,  kLeftTip },
    { ParamId::noteL,    "Time L",   true,  kLeftTip },
    { ParamId::timeR,    "Time R",   true,  kRightTip },
    { ParamId::noteR,    "Time R",   true,  kRightTip },
    { ParamId::feedback, "Feedback", true,  u8"次の繰り返しに残る音の大きさです。100 % を超えると、膨らみ続けます" },
    { ParamId::smear,    "Smear",    false, u8"繰り返すたびに音をにじませて、響きに近づけます" },
    { ParamId::drive,    "Drive",    false, u8"テープに強く録ったときの歪みです。Tape のときに効きます" },
    { ParamId::wobble,   "Wobble",   false, u8"テープの回転むらによる音程の揺れです。Tape のときに効きます" },
    { ParamId::width,    "Width",    false, u8"繰り返す音の左右の広がりです。0 % で真ん中に集まります" },
    { ParamId::ducking,  "Ducking",  false, u8"音が鳴っている間だけ繰り返しを下げます。深く掛けても元の音が埋もれません" },
    { ParamId::mix,      "Mix",      true,  u8"元の音と繰り返しの割合です。センドで使うときは 100 % にします" },
};

constexpr int kRightX = 640, kRightW = 244;
constexpr int kDial = 44, kBigDial = 68, kKnobW = 76, kLabelH = 16, kTextH = 18;

} // namespace

DelayEditor::DelayEditor(DelayProcessor& p)
    : AudioProcessorEditor(&p), view(p), range(p), proc(p), presets(p.presets, [&p](int i) { p.loadFactoryProgram(i); })
{
    setLookAndFeel(&lnf);
    addChildComponent(valueEntry);
    addAndMakeVisible(view);
    addAndMakeVisible(range);
    addAndMakeVisible(presets);

    for (const auto& spec : kKnobs)
    {
        auto k = std::make_unique<Knob>();
        addAndMakeVisible(k->slider); // first, so the text box is made by this editor's look and feel
        k->slider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        k->slider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, kKnobW, kTextH);
        k->attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(proc.state, spec.id, k->slider);
        auto* prm = proc.state.getParameter(spec.id);
        k->slider.setDoubleClickReturnValue(true, prm->convertFrom0to1(prm->getDefaultValue()));
        k->slider.param = prm;
        k->slider.setTooltip(U(spec.tip));
        k->label.setText(spec.name, juce::dontSendNotification);
        k->label.setFont(juce::FontOptions(spec.big ? 13.5f : 12.0f));
        if (spec.big)
            k->label.setColour(juce::Label::textColourId, ix::colour::text);
        k->label.setJustificationType(juce::Justification::centred);
        addAndMakeVisible(k->label);
        knobs.push_back(std::move(k));
    }

    setUp(routing, ParamId::routing, u8"左の音は左、右の音は右で繰り返します", u8"繰り返すたびに左右が入れ替わります");
    setUp(first, ParamId::first, u8"最初の繰り返しを左で鳴らします。Ping-Pong のときに効きます", u8"最初の繰り返しを右で鳴らします。Ping-Pong のときに効きます");
    first.buttons[0].setButtonText(U(u8"L→R"));
    first.buttons[1].setButtonText(U(u8"R→L"));
    setUp(character, ParamId::character, u8"音色を変えずに繰り返します。時間を変えても音程は動きません",
          u8"テープのように、繰り返すたびに音が丸くなり、少し歪んで揺れます");

    linkButton.setTooltip(U(u8"右の時間を左にそろえます"));
    syncButton.setTooltip(U(u8"時間を曲のテンポに合わせます。テンポが変わっても拍からずれません"));
    linkAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(proc.state, ParamId::link, linkButton);
    syncAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(proc.state, ParamId::sync, syncButton);
    addAndMakeVisible(linkButton);
    addAndMakeVisible(syncButton);
    follow();
    setSize(900, 624);
    startTimerHz(15);
}

DelayEditor::~DelayEditor() { setLookAndFeel(nullptr); }

void DelayEditor::setUp(Pair& pair, const char* id, const char* tip0, const char* tip1)
{
    auto* choice = dynamic_cast<juce::AudioParameterChoice*>(proc.state.getParameter(id));
    pair.attachment = std::make_unique<juce::ParameterAttachment>(*choice, [&pair](float v) {
        for (int i = 0; i < 2; ++i)
            pair.buttons[i].setToggleState(i == juce::roundToInt(v), juce::dontSendNotification);
    });
    for (int i = 0; i < 2; ++i)
    {
        auto& b = pair.buttons[i];
        b.setButtonText(choice->choices[i]);
        b.setTooltip(U(i == 0 ? tip0 : tip1));
        b.setClickingTogglesState(false); // the parameter answers through the attachment
        b.onClick = [&pair, i] { pair.attachment->setValueAsCompleteGesture((float) i); };
        addAndMakeVisible(b);
    }
    pair.attachment->sendInitialUpdate();
}

void DelayEditor::follow()
{
    const bool sync = syncButton.getToggleState();
    for (int i : { kTimeL, kNoteL, kTimeR, kNoteR })
    {
        const bool visible = (i == kNoteL || i == kNoteR) == sync;
        knob(i).slider.setVisible(visible);
        knob(i).label.setVisible(visible);
    }
    // What plays no part now steps back; it can still be set for afterwards
    const bool linked = linkButton.getToggleState(), tape = character.buttons[1].getToggleState();
    for (auto [i, active] : { std::pair<int, bool> { kTimeR, ! linked }, { kNoteR, ! linked }, { kDrive, tape }, { kWobble, tape } })
    {
        knob(i).slider.setAlpha(active ? 1.0f : 0.45f);
        knob(i).label.setAlpha(active ? 1.0f : 0.45f);
    }
    for (auto& b : first.buttons)
        b.setAlpha(routing.buttons[1].getToggleState() ? 1.0f : 0.45f);
    presets.follow();
}

void DelayEditor::paint(juce::Graphics& g)
{
    g.fillAll(ix::colour::face);
    ix::drawHeader(g, header, kName);
    g.setFont(juce::FontOptions(12.0f, juce::Font::bold));
    g.setColour(ix::colour::dim);
    g.drawText("Presets", presetTitle, juce::Justification::centredLeft);
    g.setColour(ix::colour::faceLine);
    g.drawHorizontalLine(ruleY, (float) kRightX, (float) (kRightX + kRightW));
}

void DelayEditor::resized()
{
    header = { 16, 0, getWidth() - 32, 40 };
    view.setBounds(16, 40, 600, 330);
    routing.buttons[0].setBounds(17, 380, 88, 24);
    routing.buttons[1].setBounds(113, 380, 116, 24);
    first.buttons[0].setBounds(245, 380, 66, 24);
    first.buttons[1].setBounds(315, 380, 66, 24);
    character.buttons[0].setBounds(448, 380, 80, 24);
    character.buttons[1].setBounds(536, 380, 76, 24);

    auto place = [this](int index, int centreX, int dialTop) {
        const int d = kKnobs[index].big ? kBigDial : kDial;
        knob(index).label.setBounds(centreX - kKnobW / 2, dialTop - kLabelH - 1, kKnobW, kLabelH);
        knob(index).slider.setBounds(centreX - kKnobW / 2, dialTop, kKnobW, d + kTextH);
    };
    for (int i : { kTimeL, kNoteL })
        place(i, 64, 438);
    for (int i : { kTimeR, kNoteR })
        place(i, 164, 438);
    linkButton.setBounds(212, 448, 70, 24);
    syncButton.setBounds(212, 476, 70, 24);
    place(kFeedback, 338, 438);
    place(kSmear, 424, 454);
    place(kDrive, 500, 454);
    place(kWobble, 576, 454);
    range.setBounds(16, 552, 600, 52);

    presetTitle = { kRightX, 40, kRightW, 22 };
    presets.setBounds(kRightX, 62, kRightW, 258);
    ruleY = 336;
    place(kWidth, 700, 372);
    place(kDucking, 824, 372);
    place(kMix, 762, 472);
}
