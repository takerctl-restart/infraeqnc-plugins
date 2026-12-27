#include "PluginEditor.h"

namespace {

inline juce::String U(const char* s) { return juce::String(juce::CharPointer_UTF8(s)); }

enum { kDecay, kSize, kPreDelay, kPreNote, kDiffusion, kModulation, kWidth, kDucking, kMix };
struct KnobSpec { const char* id; const char* name; bool big; const char* tip; };
const KnobSpec kKnobs[] = {
    { ParamId::decay,      "Decay",      true,  u8"響きが消えるまでの長さです" },
    { ParamId::size,       "Size",       false, u8"響く場所の広さです。広いほど、響きがゆっくり膨らみます" },
    { ParamId::preDelay,   "Pre-Delay",  false, u8"音が出てから響き始めるまでの間です。空けると元の音の輪郭が残ります" },
    { ParamId::preNote,    "Pre-Delay",  false, u8"音が出てから響き始めるまでの間を、曲のテンポに合わせた長さで決めます" },
    { ParamId::diffusion,  "Diffusion",  false, u8"響きのきめ細かさです。下げると、はね返りの粒が聞こえてきます" },
    { ParamId::modulation, "Modulation", false, u8"響きをわずかに揺らして、長い響きに厚みを出します" },
    { ParamId::width,      "Width",      false, u8"響きの左右の広がりです。0 % で真ん中に集まります" },
    { ParamId::ducking,    "Ducking",    false, u8"音が鳴っている間だけ響きを下げます。深く掛けても元の音が埋もれません" },
    { ParamId::mix,        "Mix",        true,  u8"元の音と響きの割合です。センドで使うときは 100 % にします" },
};
const char* const kTypeTips[] = {
    u8"壁からのはね返りが先に届き、少し遅れて響きが続きます",
    u8"広いホールのように、なだらかに膨らむ響きです",
    u8"鉄板を震わせる機材の響きです。音が出てすぐに濃く響きます",
    u8"現実にはない広さの響きです。ゆっくりと膨らみます",
};

constexpr int kRightX = 640, kRightW = 244;
constexpr int kDial = 44, kBigDial = 68, kKnobW = 84, kLabelH = 16, kTextH = 18;

} // namespace

void ReverbEditor::LampButton::paintButton(juce::Graphics& g, bool over, bool down)
{
    using namespace ix::colour;
    const auto r = getLocalBounds().toFloat().reduced(0.5f);
    g.setColour(down ? button.darker(0.2f) : over ? button.brighter(0.08f) : button);
    g.fillRoundedRectangle(r, ix::corner);
    g.setColour(hasKeyboardFocus(false) ? ix::colour::text.withAlpha(0.5f) : buttonRim);
    g.drawRoundedRectangle(r, ix::corner, 1.0f);
    const juce::Font font(juce::FontOptions(15.0f, juce::Font::bold));
    const float d = 14.0f, words = juce::GlyphArrangement::getStringWidth(font, getButtonText());
    const auto ring = juce::Rectangle<float>(d, d).withCentre({ r.getCentreX() - (words + 9.0f) * 0.5f, r.getCentreY() });
    g.setColour(display);
    g.fillEllipse(ring);
    g.setColour(buttonRim);
    g.drawEllipse(ring.reduced(0.5f), 1.5f);
    if (getToggleState())
    {
        g.setColour(lampOn);
        g.fillEllipse(ring.reduced(3.5f));
    }
    g.setColour(getToggleState() || over ? ix::colour::text : dim);
    g.setFont(font);
    g.drawText(getButtonText(), juce::Rectangle<float>(ring.getRight() + 9.0f, r.getY(), words + 6.0f, r.getHeight()),
               juce::Justification::centredLeft, false);
}

ReverbEditor::ReverbEditor(ReverbProcessor& p)
    : AudioProcessorEditor(&p), view(p), proc(p), presets(p.presets, [&p](int i) { p.loadFactoryProgram(i); })
{
    setLookAndFeel(&lnf);
    addChildComponent(valueEntry);
    addAndMakeVisible(view);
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

    auto* type = dynamic_cast<juce::AudioParameterChoice*>(proc.state.getParameter(ParamId::type));
    typeAttachment = std::make_unique<juce::ParameterAttachment>(*type, [this](float v) {
        for (int i = 0; i < reverb::kNumTypes; ++i)
            types[i].setToggleState(i == juce::roundToInt(v), juce::dontSendNotification);
    });
    for (int i = 0; i < reverb::kNumTypes; ++i)
    {
        types[i].setButtonText(type->choices[i]);
        types[i].setTooltip(U(kTypeTips[i]));
        types[i].setClickingTogglesState(false); // the parameter answers through the attachment
        types[i].onClick = [this, i] { typeAttachment->setValueAsCompleteGesture((float) i); };
        addAndMakeVisible(types[i]);
    }
    typeAttachment->sendInitialUpdate();

    syncButton.setTooltip(U(u8"Pre-Delay を曲のテンポに合わせます"));
    freezeButton.setTooltip(U(u8"今の響きをそのまま鳴らし続けます。響きを下に敷いて、その上で弾けます"));
    syncAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(proc.state, ParamId::preSync, syncButton);
    freezeAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(proc.state, ParamId::freeze, freezeButton);
    addAndMakeVisible(syncButton);
    addAndMakeVisible(freezeButton);
    follow();
    setSize(900, 624);
    startTimerHz(15);
}

ReverbEditor::~ReverbEditor() { setLookAndFeel(nullptr); }

void ReverbEditor::follow()
{
    const bool sync = syncButton.getToggleState();
    for (auto [index, visible] : { std::pair<int, bool> { kPreDelay, ! sync }, { kPreNote, sync } })
    {
        knob(index).slider.setVisible(visible);
        knob(index).label.setVisible(visible);
    }
    // The length plays no part while the sound is held; it can still be set for afterwards
    const float alpha = freezeButton.getToggleState() ? 0.45f : 1.0f;
    knob(kDecay).slider.setAlpha(alpha);
    knob(kDecay).label.setAlpha(alpha);
    presets.follow();
}

void ReverbEditor::paint(juce::Graphics& g)
{
    g.fillAll(ix::colour::face);
    ix::drawHeader(g, header, kName);
    g.setFont(juce::FontOptions(12.0f, juce::Font::bold));
    g.setColour(ix::colour::dim);
    g.drawText("Presets", presetTitle, juce::Justification::centredLeft);
    g.setColour(ix::colour::faceLine);
    g.drawHorizontalLine(ruleY, (float) kRightX, (float) (kRightX + kRightW));
}

void ReverbEditor::resized()
{
    header = { 16, 0, getWidth() - 32, 40 };
    view.setBounds(16, 40, 600, 392);
    for (int i = 0; i < reverb::kNumTypes; ++i)
        types[i].setBounds(17 + i * 104, 442, 96, 24);

    auto place = [this](int index, int centreX, int dialTop) {
        const int d = kKnobs[index].big ? kBigDial : kDial;
        knob(index).label.setBounds(centreX - kKnobW / 2, dialTop - kLabelH - 1, kKnobW, kLabelH);
        knob(index).slider.setBounds(centreX - kKnobW / 2, dialTop, kKnobW, d + kTextH);
    };
    place(kDecay, 64, 500);
    for (auto [index, x] : { std::pair<int, int> { kSize, 176 }, { kPreDelay, 272 }, { kPreNote, 272 }, { kDiffusion, 432 }, { kModulation, 536 } })
        place(index, x, 514);
    syncButton.setBounds(312, 524, 72, 24);

    presetTitle = { kRightX, 40, kRightW, 22 };
    presets.setBounds(kRightX, 62, kRightW, 258);
    ruleY = 336;
    place(kWidth, 700, 372);
    place(kDucking, 824, 372);
    place(kMix, 762, 466);
    freezeButton.setBounds(kRightX, 568, kRightW, 40);
}
