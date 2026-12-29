#include "PluginEditor.h"

namespace {

inline juce::String U(const char* s) { return juce::String(juce::CharPointer_UTF8(s)); }

// The lines are broken by hand: left alone, Japanese breaks in the middle of a word
enum { kFreq, kGain, kQ, kSlope, kRelease, kOutput };
struct KnobSpec { const char* name; bool big; int x, y; const char* tip; };
const KnobSpec kKnobs[] = {
    { "Freq",    true,  66,  498, u8"効かせる音の高さです" },
    { "Gain",    true,  184, 498, u8"この高さの音を、\nどれだけ大きく、または小さくするかです" },
    { "Q",       false, 302, 512, u8"効かせる範囲の狭さです。大きいほど一点を狙い、\n小さいほど広くなだらかに変わります" },
    { "Slope",   false, 302, 512, u8"音の消え方の急さです" },
    { "Release", false, 748, 498, u8"音が小さくなった後、元へ戻るまでの時間です" },
    { "Output",  true,  842, 498, u8"最後の音量です。\nEQ で変わった大きさを元にそろえます" },
};
constexpr int kDial = 50, kBigDial = 68, kKnobW = 74, kLabelH = 16, kTextH = 18;
constexpr float kRest = 0.5f; // how far a control that does nothing now steps back

void drawType(juce::Graphics& g, int i, juce::Rectangle<float> r, bool on)
{
    juce::Path p;
    switch (i)
    {
        case 0: p.startNewSubPath(2, 14); p.cubicTo(5, 14, 6, 4, 10, 4); p.lineTo(22, 4); break;
        case 1: p.startNewSubPath(2, 12); p.lineTo(7, 12); p.cubicTo(11, 12, 11, 5, 15, 5); p.lineTo(22, 5); break;
        case 2: p.startNewSubPath(2, 12); p.cubicTo(9, 12, 9, 3, 12, 3); p.cubicTo(15, 3, 15, 12, 22, 12); break;
        case 3: p.startNewSubPath(2, 12); p.lineTo(9, 12); p.cubicTo(13, 12, 13, 5, 17, 5); p.lineTo(22, 5); break;
        default: p.startNewSubPath(2, 4); p.lineTo(14, 4); p.cubicTo(18, 4, 19, 14, 22, 14); break;
    }
    g.setColour(on ? ix::colour::text : ix::colour::dim);
    g.strokePath(p, juce::PathStrokeType(1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded),
                 juce::AffineTransform::translation(r.getCentreX() - 12.0f, r.getCentreY() - 8.5f));
}

void drawPlace(juce::Graphics& g, int i, juce::Rectangle<float> r, bool on)
{
    g.setColour(on ? placeColour((eq::Place) i) : ix::colour::dim);
    g.setFont(juce::FontOptions(13.0f));
    g.drawText(i == 0 ? "All" : i == 1 ? "Center" : "Sides", r, juce::Justification::centred);
}

juce::StringArray tipsOf(std::initializer_list<const char*> list)
{
    juce::StringArray s;
    for (auto* t : list) s.add(U(t));
    return s;
}

} // namespace

// ---- the numbers

int PointTabs::at(juce::Point<int> p) const
{
    for (int i = 0; i < eq::kPoints; ++i)
        if (cell(i).contains(p)) return i;
    return -1;
}
void PointTabs::paint(juce::Graphics& g)
{
    using namespace ix::colour;
    for (int i = 0; i < eq::kPoints; ++i)
    {
        const auto r = cell(i).toFloat();
        const bool on = PointParams::isOn(proc.points[(size_t) i].on), chosen = view.selected() == i;
        if (on)
        {
            g.setColour(chosen ? text : juce::Colour(0xff27292c));
            g.fillRoundedRectangle(r, ix::corner);
        }
        else if (chosen)
        {
            g.setColour(buttonRim);
            g.drawRoundedRectangle(r.reduced(0.5f), ix::corner, 1.0f);
        }
        g.setColour(on ? (chosen ? display : dim) : chosen ? dim : juce::Colour(0xff606368));
        g.setFont(juce::FontOptions(13.0f, on && chosen ? juce::Font::bold : juce::Font::plain));
        g.drawText(juce::String(i + 1), r, juce::Justification::centred);
    }
}
void PointTabs::mouseDown(const juce::MouseEvent& e)
{
    const int i = at(e.getPosition());
    if (i < 0 || e.mods.isPopupMenu()) return;
    // The second press on the same number; pressing two numbers quickly only chooses
    if (e.getNumberOfClicks() == 2 && view.selected() == i) view.turn(i);
    else view.select(i);
    repaint();
}

// ---- a choice in sight

juce::Rectangle<int> ChoiceBar::cell(int i) const
{
    const auto r = getLocalBounds().reduced(2);
    const int n = tips.size();
    return vertical ? r.withHeight(r.getHeight() / n).translated(0, i * (r.getHeight() / n)) : r.withWidth(r.getWidth() / n).translated(i * (r.getWidth() / n), 0);
}
void ChoiceBar::paint(juce::Graphics& g)
{
    g.setColour(ix::colour::display);
    g.fillRoundedRectangle(getLocalBounds().toFloat(), ix::corner);
    const int now = param != nullptr ? juce::roundToInt(PointParams::plain(param)) : -1;
    for (int i = 0; i < tips.size(); ++i)
    {
        const auto r = cell(i).toFloat();
        if (i == now)
        {
            g.setColour(ix::colour::knobRim);
            g.fillRoundedRectangle(r, 1.0f);
        }
        draw(g, i, r, i == now);
    }
}
void ChoiceBar::mouseDown(const juce::MouseEvent& e)
{
    if (param == nullptr || e.mods.isPopupMenu()) return;
    for (int i = 0; i < tips.size(); ++i)
        if (cell(i).contains(e.getPosition()))
        {
            param->beginChangeGesture();
            param->setValueNotifyingHost(param->convertTo0to1((float) i));
            param->endChangeGesture();
        }
    repaint();
}
juce::String ChoiceBar::getTooltip()
{
    for (int i = 0; i < tips.size(); ++i)
        if (cell(i).contains(getMouseXYRelative())) return tips[i];
    return {};
}

// ---- the threshold

void ThresholdBar::paint(juce::Graphics& g)
{
    using namespace ix::colour;
    const float t = xOf(param != nullptr ? PointParams::plain(param) : -30.0f), l = xOf(level), left = xOf(-60.0f), right = xOf(0.0f);
    g.setColour(display);
    g.fillRect(juce::Rectangle<float>::leftTopRightBottom(left, 4.0f, right, 18.0f));
    g.setColour(juce::Colour(0xff8b8d91));
    g.fillRect(juce::Rectangle<float>::leftTopRightBottom(left, 4.0f, juce::jmin(l, t), 18.0f));
    if (l > t)
    {
        g.setColour(lampOn);
        g.fillRect(juce::Rectangle<float>::leftTopRightBottom(t, 4.0f, l, 18.0f));
    }
    g.setColour(text);
    g.fillRect(juce::Rectangle<float>(t - 3.0f, 0.0f, 6.0f, 22.0f));
    g.setColour(juce::Colour(0xff7f8286));
    g.setFont(juce::FontOptions(11.0f));
    for (int db = -60; db <= 0; db += 20)
        g.drawText(juce::String(db), juce::Rectangle<float>(juce::jlimit(0.0f, (float) getWidth() - 28.0f, xOf((float) db) - 14.0f), 26.0f, 28.0f, 13.0f), juce::Justification::centred);
}
void ThresholdBar::mouseDown(const juce::MouseEvent& e)
{
    if (param == nullptr || ix::openOnRightClick(*this, param, e)) return;
    dragging = true;
    param->beginChangeGesture();
    mouseDrag(e);
}
void ThresholdBar::mouseDrag(const juce::MouseEvent& e)
{
    if (! dragging) return;
    const float db = juce::jlimit(-60.0f, 0.0f, -60.0f + 60.0f * (e.position.x - 6.0f) / ((float) getWidth() - 12.0f));
    param->setValueNotifyingHost(param->convertTo0to1(db));
    repaint();
}
void ThresholdBar::mouseUp(const juce::MouseEvent&)
{
    if (dragging) param->endChangeGesture();
    dragging = false;
}
void ThresholdBar::mouseDoubleClick(const juce::MouseEvent&)
{
    if (param == nullptr) return;
    param->beginChangeGesture();
    param->setValueNotifyingHost(param->getDefaultValue());
    param->endChangeGesture();
    repaint();
}

void PresetButton::paintButton(juce::Graphics& g, bool over, bool)
{
    using namespace ix::colour;
    const auto r = getLocalBounds().toFloat().reduced(0.5f);
    g.setColour(display);
    g.fillRoundedRectangle(r, ix::corner);
    g.setColour(over ? buttonRim.brighter(0.4f) : buttonRim);
    g.drawRoundedRectangle(r, ix::corner, 1.0f);
    g.setColour(ix::colour::text);
    g.setFont(juce::FontOptions(13.0f));
    g.drawText(getButtonText(), getLocalBounds().withTrimmedLeft(10).withTrimmedRight(24), juce::Justification::centredLeft, true);
    juce::Path p;
    p.addTriangle(r.getRight() - 16.0f, r.getCentreY() - 2.0f, r.getRight() - 8.0f, r.getCentreY() - 2.0f, r.getRight() - 12.0f, r.getCentreY() + 3.0f);
    g.setColour(dim);
    g.fillPath(p);
}

// ---- the window

EqEditor::EqEditor(EqProcessor& p)
    : AudioProcessorEditor(&p), view(p), tabs(p, view),
      types(false, tipsOf({ u8"低い音を消します。要らない低音の整理に使います", u8"低い側をまとめて上げ下げします", u8"狙った高さのまわりを上げ下げします",
                            u8"高い側をまとめて上げ下げします", u8"高い音を消します。\n奥へ引っ込めるときにも使います" }), drawType),
      places(true, tipsOf({ u8"左右の音に同じように効かせます", u8"歌やベースのように、\n真ん中から聴こえる音にだけ効かせます", u8"左右に広がった音にだけ効かせます。\n真ん中の音は変わりません" }), drawPlace),
      proc(p), presets(p.presets, [&p](int i) { p.loadFactoryProgram(i); })
{
    setLookAndFeel(&lnf);
    addChildComponent(valueEntry);
    for (auto* c : { (juce::Component*) &view, (juce::Component*) &tabs, (juce::Component*) &types, (juce::Component*) &places, (juce::Component*) &threshold,
                     (juce::Component*) &dynamicButton, (juce::Component*) &thresholdValue, (juce::Component*) &presetButton })
        addAndMakeVisible(c);
    for (size_t i = 0; i < knobs.size(); ++i)
    {
        auto& k = knobs[i];
        const auto& spec = kKnobs[i];
        addAndMakeVisible(k.slider); // first, so the text box is made by this editor's look and feel
        k.slider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        k.slider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, kKnobW, kTextH);
        k.slider.setTooltip(U(spec.tip));
        k.label.setText(spec.name, juce::dontSendNotification);
        k.label.setFont(juce::FontOptions(spec.big ? 13.5f : 12.0f));
        if (spec.big) k.label.setColour(juce::Label::textColourId, ix::colour::text);
        k.label.setJustificationType(juce::Justification::centred);
        addAndMakeVisible(k.label);
    }
    tabs.setTooltip(U(u8"ダブルクリックで点の ON/OFF を切り替えます。\nOFF にしても位置と設定は残ります"));
    view.hear.setTooltip(U(u8"押している間、この点が受け持つ音だけを鳴らします。\nこもりや耳に刺さる所を探せます"));
    dynamicButton.setTooltip(U(u8"この高さの音が大きくなったときだけ効かせます。\n普段の音色を保ったまま、飛び出す音を抑えます"));
    const auto thresholdTip = U(u8"帯は、この高さの音のいまの大きさです。\n白い印を超えた分だけ効きます");
    threshold.setTooltip(thresholdTip);
    thresholdValue.setTooltip(thresholdTip);
    thresholdValue.setJustificationType(juce::Justification::centredRight);
    thresholdValue.setFont(juce::FontOptions(13.0f));
    thresholdValue.setColour(juce::Label::textColourId, ix::colour::text);
    thresholdValue.setEditable(true);
    thresholdValue.onTextChange = [this] {
        auto* prm = proc.points[(size_t) proc.selected].threshold;
        if (const auto v = ix::valueFromText(*prm, thresholdValue.getText()))
        {
            prm->beginChangeGesture();
            prm->setValueNotifyingHost(prm->convertTo0to1(juce::jlimit(-60.0f, 0.0f, *v)));
            prm->endChangeGesture();
        }
        thresholdValue.setText(prm->getCurrentValueAsText(), juce::dontSendNotification);
    };
    presetButton.setTooltip(U(u8"最初から入っているプリセットと、\n自分で保存したプリセットです"));
    presetButton.onClick = [this] { presetSheet.setVisible(! presetSheet.isVisible()); presets.refresh(); presetSheet.toFront(false); };
    addChildComponent(presetSheet);
    addMouseListener(this, true);

    view.onSelect = [this] { follow(); };
    follow();
    setSize(900, 624);
    startTimerHz(30);
}

EqEditor::~EqEditor()
{
    removeMouseListener(this);
    setLookAndFeel(nullptr);
}

void EqEditor::attach()
{
    attached = proc.selected;
    const auto& p = proc.points[(size_t) attached];
    juce::RangedAudioParameter* const to[] = { p.hz, p.gain, p.q, p.slope, p.release, proc.state.getParameter(ParamId::output) };
    for (size_t i = 0; i < knobs.size(); ++i)
    {
        auto& k = knobs[i];
        if (k.slider.param == to[i]) continue;
        k.attachment.reset();
        k.slider.param = to[i];
        k.attachment = std::make_unique<juce::SliderParameterAttachment>(*to[i], k.slider);
        k.slider.setDoubleClickReturnValue(true, to[i]->convertFrom0to1(to[i]->getDefaultValue()));
        k.slider.updateText();
    }
    dynamicAttachment = std::make_unique<juce::ButtonParameterAttachment>(*p.dynamic, dynamicButton);
    types.attach(p.type);
    places.attach(p.place);
    threshold.attach(p.threshold);
}

void EqEditor::follow()
{
    if (attached != proc.selected) attach();
    const auto& prm = proc.points[(size_t) proc.selected];
    const auto p = prm.get();
    const bool cut = eq::isCut(p.type);
    auto rest = [](std::initializer_list<juce::Component*> list, bool works) {
        for (auto* c : list)
        {
            c->setAlpha(works ? 1.0f : kRest);
            c->setEnabled(works);
            c->setInterceptsMouseClicks(works, works);
        }
    };
    auto both = [&](int i, bool works) { rest({ &knobs[(size_t) i].slider, &knobs[(size_t) i].label }, works); };
    both(kFreq, p.on);
    both(kGain, p.on && ! cut);
    both(kQ, p.on);
    both(kSlope, p.on);
    both(kRelease, p.on && p.follows());
    rest({ &types, &places }, p.on);
    dynamicButton.setEnabled(p.on && ! cut); // fades by itself
    rest({ &threshold, &thresholdValue }, p.on && p.follows());
    for (auto* c : { (juce::Component*) &knobs[kQ].slider, (juce::Component*) &knobs[kQ].label }) c->setVisible(! cut);
    for (auto* c : { (juce::Component*) &knobs[kSlope].slider, (juce::Component*) &knobs[kSlope].label }) c->setVisible(cut);
    if (! thresholdValue.isBeingEdited()) thresholdValue.setText(prm.threshold->getCurrentValueAsText(), juce::dontSendNotification);
    threshold.setLevel(p.on && p.follows() ? proc.levelNow[(size_t) proc.selected].load(std::memory_order_relaxed) : -60.0f);

    // Painted from the parameters, which the host can move at any time
    tabs.repaint();
    types.repaint();
    places.repaint();
    if (const bool works = p.on && p.follows(); works != stateShown[0]) { stateShown[0] = works; repaint(thresholdTitle); }
    if (presetSheet.isVisible()) presets.follow();
    const auto name = proc.presets.currentName();
    if (presetButton.getButtonText() != name) presetButton.setButtonText(name);
}

void EqEditor::mouseDown(const juce::MouseEvent& e)
{
    if (! presetSheet.isVisible() || e.eventComponent == &presetButton || e.eventComponent == &presetSheet || presetSheet.isParentOf(e.eventComponent)) return;
    presetSheet.setVisible(false);
}

void EqEditor::paint(juce::Graphics& g)
{
    using namespace ix::colour;
    g.fillAll(face);
    ix::drawHeader(g, header, kName);
    g.setColour(faceLine);
    g.fillRect(480, 444, 1, 160);
    g.fillRect(786, 444, 1, 160);
    g.setColour(dim.withMultipliedAlpha(stateShown[0] ? 1.0f : kRest));
    g.setFont(juce::FontOptions(12.0f));
    g.drawText("Threshold", thresholdTitle, juce::Justification::centredLeft);
}

void EqEditor::resized()
{
    header = { 16, 0, getWidth() - 32, 40 };
    presetButton.setBounds(356, 8, 188, 24);
    presetSheet.setBounds(356, 35, 236, 274);
    view.setBounds(16, 40, 868, 392);
    tabs.setBounds(16, 442, 8 * 29 - 3, 24);
    types.setBounds(254, 440, 214, 28);
    places.setBounds(382, 496, 72, 76);
    for (size_t i = 0; i < knobs.size(); ++i)
    {
        const auto& s = kKnobs[i];
        const int d = s.big ? kBigDial : kDial;
        knobs[i].label.setBounds(s.x - kKnobW / 2, s.y - kLabelH - 1, kKnobW, kLabelH);
        knobs[i].slider.setBounds(s.x - kKnobW / 2, s.y, kKnobW, d + kTextH);
    }
    dynamicButton.setBounds(499, 442, 100, 24);
    thresholdTitle = { 502, 496, 80, 18 };
    thresholdValue.setBounds(612, 494, 94, 20);
    threshold.setBounds(496, 520, 212, 40);
}
