#include "PluginEditor.h"
#include <complex>

namespace
{
// Neutral hardware-grey face; colour only where it carries meaning (bands, key, state)
// The infraeqnc palette (shared/infraeqnc); panels sit one step above the face
const juce::Colour face    = ix::colour::face;
const juce::Colour panel   { 0xff35373b };
const juce::Colour well    = ix::colour::display;
const juce::Colour edge    = ix::colour::faceLine;
const juce::Colour textCol = ix::colour::text;
const juce::Colour dimText = ix::colour::dim;
const juce::Colour keyCol  { 0xffe57a96 };
const juce::Colour shared  { 0xffcfcfcf };

const juce::Colour bandColour[] = { juce::Colour (0xffd6c7a1),   // Full
                                    juce::Colour (0xffe0954f),   // Low
                                    juce::Colour (0xff9cc46a),   // Mid
                                    juce::Colour (0xff69a7de) }; // High

juce::String u8 (const char* s) { return juce::String (juce::CharPointer_UTF8 (s)); }

// Knobs that stay knobs (the rest are edited on the spectrum, the meters and the number fields)
struct KnobDef { const char* id; const char* name; const char* tip; };
const KnobDef knobDefs[] = {
    { "ratio",     "Ratio",      "Threshold を超えた分をどれだけ縮めるかです。4 : 1 なら超えた 4 dB を 1 dB にします" },
    { "duckRatio", "Duck Ratio", "Sidechain との差が Duck Thr を超えた分に対して、どれだけの割合で下げるかです" },
    { "knee",      "Knee",       "効き始めをなめらかにする幅です。0 dB でかっちり効きます" },
    { "amount",    "Amount",     "Target とのずれをどれだけ埋めるかです。100 % で合わせきります" },
    { "attack",    "Attack",     "音量の変化に反応する速さです。短いほど立ち上がりに素早く反応します" },
    { "release",   "Release",    "元に戻るまでの速さです" },
};

const char* tipThresh   = "自分のトラックの音量がこれを超えると押さえ始めます";
const char* tipFloor    = "指定した音量よりも大きい音を変化させます";
const char* tipDuckThr  = "Sidechain が自分のトラックよりこの値以上大きくなると下げ始めます";
const char* tipTarget   = "保ちたい「自分のトラック − Sidechain」の音量差です";
const char* tipGain     = "この帯域の音量を足し引きします";
const char* tipMaxCut   = "下げる量の上限です";
const char* tipMaxBoost = "Ride で持ち上げる量の上限です";
const char* tipOn       = "この帯域の処理をオンにします";
const char* tipCurve[]  = { "入る音量と出る音量の関係です。白い点は今の音の位置です",
                            "Sidechain と自分の差に対して、下げる量の形です。白い点は今の位置です",
                            "自分と Sidechain の差に対して、上げ下げする量の形です。白い点は今の位置です" };
const char* tipModes[]     = { "自分のトラックの音量だけで押さえます", "Sidechain が大きいときに下げます", "Sidechain との音量差を保ちます" };
const char* tipBandModes[] = { "全体をまとめて処理します", "Low・Mid・High に分けて、帯域ごとに処理します" };
const char* tipLevel    = "白い棒は自分のトラック、桃色の棒は Sidechain の音量です";
const char* tipDiff     = "自分のトラックと Sidechain の音量差です";
const char* tipOutput   = "出力の音量です";
const char* tipDivider  = "帯域の分け目です";
const char* tipHpf      = "ハイパスフィルターの周波数です";
const char* tipLpf      = "ローパスフィルターの周波数です";
const char* tipSlope    = "フィルターの効き具合です";
const char* tipSpectrum = "灰色は入る音、白い線は出る音、桃色の線は Sidechain です。太い線は音量の変化です";

juce::String tipText (const char* tip) { return juce::String (juce::CharPointer_UTF8 (tip)); }

const std::vector<juce::String>& knobIdsFor (int mode)
{
    static const std::vector<juce::String> comp { "ratio", "knee", "attack", "release" };
    static const std::vector<juce::String> duck { "duckRatio", "knee", "attack", "release" };
    static const std::vector<juce::String> ride { "amount", "attack", "release" };
    return mode == rc::Duck ? duck : mode == rc::Ride ? ride : comp;
}

void placeKnob (KnobSet::Knob& k, juce::Rectangle<int> cell)
{
    k.slider.setVisible (true);
    k.label.setVisible (true);
    k.label.setFont (juce::FontOptions (12.5f));
    k.label.setColour (juce::Label::textColourId, dimText);
    k.label.setBounds (cell.removeFromTop (16));
    k.slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, juce::jmin (cell.getWidth(), 76), 16);
    k.slider.setBounds (cell.withTrimmedBottom (4).reduced (2, 0));
}

void placeRow (const std::vector<KnobSet::Knob*>& ks, juce::Rectangle<int> area, int maxCellW, int maxCellH)
{
    const int n = (int) ks.size();
    if (n == 0) return;
    const int cellW = juce::jmin (maxCellW, area.getWidth() / n);
    const int cellH = juce::jmin (maxCellH, area.getHeight());
    const int x0 = area.getX() + (area.getWidth() - n * cellW) / 2;
    const int y0 = area.getY() + (area.getHeight() - cellH) / 2;
    for (int i = 0; i < n; ++i)
        placeKnob (*ks[(size_t) i], { x0 + i * cellW, y0, cellW, cellH });
}

// Small labels that mix Japanese in: the face that has the kana, at the size of the English labels
juce::FontOptions captionFont (const juce::String& t, float size)
{
    for (auto p = t.getCharPointer(); ! p.isEmpty(); ++p)
        if (*p > 0x2fff) return juce::FontOptions ("Yu Gothic UI", size + 0.5f, juce::Font::plain);
    return juce::FontOptions (size);
}

juce::String signedDb (float v) { return (v > 0.05f ? "+" : "") + juce::String (std::abs (v) < 0.05f ? 0.0f : v, 1) + " dB"; }

void drawPanel (juce::Graphics& g, juce::Rectangle<int> b, juce::Colour strip, bool active)
{
    auto r = b.toFloat();
    g.setColour (panel);
    g.fillRoundedRectangle (r, ix::corner);
    g.setColour (edge);
    g.drawRoundedRectangle (r.reduced (0.5f), ix::corner, 1.0f);
    g.setColour (strip.withAlpha (active ? 1.0f : 0.3f));
    g.fillRoundedRectangle (r.removeFromTop (4.0f).reduced (6.0f, 0.0f).translated (0, 1.0f), 2.0f);
}

void setParamValue (juce::RangedAudioParameter& p, float v)
{
    const auto& range = p.getNormalisableRange();
    p.setValueNotifyingHost (p.convertTo0to1 (juce::jlimit (range.start, range.end, v)));
}
} // namespace

//==============================================================================
RcLookAndFeel::RcLookAndFeel()
{
    setColour (juce::ResizableWindow::backgroundColourId, face);
    setColour (juce::Slider::rotarySliderOutlineColourId, juce::Colour (0xff4a4e55));
    setColour (juce::Slider::thumbColourId, textCol);
    setColour (juce::Slider::textBoxTextColourId, textCol);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::trackColourId, bandColour[0]);
    setColour (juce::Slider::backgroundColourId, well);
    setColour (juce::Label::textColourId, dimText);
    setColour (juce::Label::textWhenEditingColourId, textCol);
    setColour (juce::Label::backgroundWhenEditingColourId, well);
    setColour (juce::Label::outlineWhenEditingColourId, edge);
    setColour (juce::TextEditor::backgroundColourId, well);
    setColour (juce::TextEditor::textColourId, textCol);
    setColour (juce::TextEditor::highlightColourId, juce::Colour (0xff5a6070));
    setColour (juce::TextEditor::focusedOutlineColourId, edge);
    setColour (juce::CaretComponent::caretColourId, textCol);
    setColour (juce::ToggleButton::textColourId, textCol);
    setColour (juce::ToggleButton::tickColourId, textCol);
    setColour (juce::ToggleButton::tickDisabledColourId, dimText);
}

//==============================================================================
Segmented::Segmented (juce::RangedAudioParameter& p, juce::StringArray l) : param (p), labels (std::move (l)), accent (textCol) {}

int Segmented::getIndex() const { return juce::roundToInt (param.convertFrom0to1 (param.getValue())); }

void Segmented::refresh()
{
    const int i = getIndex();
    if (i != shown) { shown = i; repaint(); }
}

void Segmented::paint (juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    const float alpha = isEnabled() ? 1.0f : 0.4f;
    g.setColour (well.withAlpha (alpha));
    g.fillRoundedRectangle (b, ix::corner);
    const int n = labels.size();
    const float w = b.getWidth() / (float) n;
    g.setFont (juce::FontOptions (12.5f, juce::Font::bold));
    for (int i = 0; i < n; ++i)
    {
        auto seg = juce::Rectangle<float> (b.getX() + w * (float) i, b.getY(), w, b.getHeight());
        const bool sel = i == getIndex();
        if (sel)
        {
            g.setColour (accent.withAlpha (alpha));
            g.fillRoundedRectangle (seg.reduced (2.0f), ix::corner);
        }
        g.setColour ((sel ? well : dimText).withAlpha (alpha));
        g.drawText (labels[i], seg, juce::Justification::centred);
    }
}

juce::String Segmented::getTooltip()
{
    if (tips.isEmpty()) return SettableTooltipClient::getTooltip();
    const int i = juce::jlimit (0, labels.size() - 1, getMouseXYRelative().x * labels.size() / juce::jmax (1, getWidth()));
    return tips[i];
}

void Segmented::mouseDown (const juce::MouseEvent& e)
{
    if (ix::openOnRightClick (*this, &param, e)) return;
    if (! isEnabled()) return;
    const int i = juce::jlimit (0, labels.size() - 1, e.x * labels.size() / juce::jmax (1, getWidth()));
    if (i == getIndex()) return;
    param.beginChangeGesture();
    param.setValueNotifyingHost (param.convertTo0to1 ((float) i));
    param.endChangeGesture();
    refresh();
}

//==============================================================================
NumberField::NumberField() : accent (textCol)
{
    value.setJustificationType (juce::Justification::centredLeft);
    value.setFont (juce::FontOptions (13.5f, juce::Font::bold));
    value.setColour (juce::Label::textColourId, textCol);
    value.setInterceptsMouseClicks (false, true);   // the field handles drags; the editor child still gets clicks
    value.addListener (this);
    addAndMakeVisible (value);
    setMouseCursor (juce::MouseCursor::LeftRightResizeCursor);
}

void NumberField::bind (juce::RangedAudioParameter* p, const juce::String& n, const juce::String& tip)
{
    param = p;
    name = n;
    setTooltip (tip);
    value.setText ({}, juce::dontSendNotification);
    refresh();
    repaint();
}

void NumberField::refresh()
{
    if (param == nullptr || value.isBeingEdited()) return;
    const auto t = param->getCurrentValueAsText();
    if (t != value.getText()) value.setText (t, juce::dontSendNotification);
}

void NumberField::resized()
{
    value.setBounds (getLocalBounds().withTrimmedTop (13).reduced (4, 0));
}

void NumberField::paint (juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    g.setColour (well);
    g.fillRoundedRectangle (b, ix::corner);
    g.setColour (accent.withAlpha (0.8f));
    g.fillRect (b.withWidth (2.0f).reduced (0.0f, 4.0f));
    g.setColour (dimText);
    g.setFont (juce::FontOptions (11.0f));
    g.drawText (name, b.withTrimmedLeft (7.0f).withHeight (15.0f).translated (0, 1.0f), juce::Justification::centredLeft);
}

void NumberField::mouseDown (const juce::MouseEvent& e)
{
    rightClick = ix::openOnRightClick (*this, param, e);
    if (param == nullptr || rightClick) return;
    dragStart = param->getValue();
    dragged = false;
    param->beginChangeGesture();
}

void NumberField::mouseDrag (const juce::MouseEvent& e)
{
    if (param == nullptr || rightClick) return;
    if (std::abs (e.getDistanceFromDragStartX()) > 2) dragged = true;
    if (! dragged) return;
    const float speed = e.mods.isShiftDown() ? 1000.0f : 250.0f;   // shift = fine
    param->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, dragStart + (float) e.getDistanceFromDragStartX() / speed));
    refresh();
}

void NumberField::mouseUp (const juce::MouseEvent&)
{
    if (param == nullptr || rightClick) return;
    param->endChangeGesture();
    if (! dragged) value.showEditor();
}

void NumberField::labelTextChanged (juce::Label*)
{
    if (param == nullptr) return;
    if (auto v = ix::valueFromText (*param, value.getText()))
    {
        param->beginChangeGesture();
        setParamValue (*param, *v);
        param->endChangeGesture();
    }
    value.setText ({}, juce::dontSendNotification);
    refresh();
}

//==============================================================================
MarkerMeter::MarkerMeter (float l, float h, bool c) : lo (l), hi (h), centred (c), accent (textCol)
{
    setMouseCursor (juce::MouseCursor::LeftRightResizeCursor);
}

void MarkerMeter::bind (juce::RangedAudioParameter* p, juce::Colour c, Shade s)
{
    param = p;
    accent = c;
    shade = s;
    repaint();
}

void MarkerMeter::setValues (float a, bool aValid, float b, bool bValid, bool withB)
{
    va = a; vb = b; aOk = aValid; bOk = bValid; showB = withB;
    repaint();
}

juce::Rectangle<float> MarkerMeter::track() const { return getLocalBounds().toFloat().reduced (1.0f, 0.0f); }

float MarkerMeter::xFor (float db) const
{
    const auto t = track();
    return t.getX() + (juce::jlimit (lo, hi, db) - lo) / (hi - lo) * t.getWidth();
}

float MarkerMeter::dbFor (float x) const
{
    const auto t = track();
    return lo + (x - t.getX()) / t.getWidth() * (hi - lo);
}

void MarkerMeter::paint (juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    const auto t = track();
    g.setColour (well);
    g.fillRoundedRectangle (b, ix::corner);

    const float mx = param != nullptr ? xFor (param->convertFrom0to1 (param->getValue())) : 0.0f;
    if (param != nullptr && shade == Shade::belowMarker)
    {
        g.setColour (juce::Colours::black.withAlpha (0.35f));
        g.fillRect (juce::Rectangle<float>::leftTopRightBottom (t.getX(), b.getY(), mx, b.getBottom()));
    }
    else if (param != nullptr && shade == Shade::aboveMarker)
    {
        g.setColour (accent.withAlpha (0.14f));
        g.fillRect (juce::Rectangle<float>::leftTopRightBottom (mx, b.getY(), t.getRight(), b.getBottom()));
    }

    const auto inner = b.reduced (0.0f, 6.0f);
    if (centred)
    {
        const float x0 = xFor (0.0f);
        g.setColour (juce::Colours::white.withAlpha (0.2f));
        g.drawVerticalLine ((int) x0, b.getY() + 2, b.getBottom() - 2);
        if (aOk)
        {
            const float x = xFor (va);
            g.setColour (textCol.withAlpha (0.6f));
            g.fillRect (juce::Rectangle<float>::leftTopRightBottom (juce::jmin (x, x0), inner.getY(), juce::jmax (x, x0), inner.getBottom()));
        }
    }
    else
    {
        auto top = showB ? inner.withHeight (inner.getHeight() * 0.5f - 1.0f) : inner;
        if (aOk)
        {
            g.setColour (textCol.withAlpha (0.6f));
            g.fillRect (top.withRight (xFor (va)));
        }
        if (showB && bOk)
        {
            g.setColour (keyCol.withAlpha (0.85f));
            g.fillRect (inner.withTop (inner.getCentreY() + 1.0f).withRight (xFor (vb)));
        }
    }

    // The caption sits on a dark plate so it stays readable over the bars
    const juce::Font font { captionFont (caption, 10.5f) };
    const float tw = juce::GlyphArrangement::getStringWidth (font, caption);
    const auto plate = juce::Rectangle<float> (tw + 8.0f, 14.0f)
                           .withCentre (b.getCentre())
                           .withX (centred ? b.getX() + 2.0f : b.getRight() - 2.0f - (tw + 8.0f));
    g.setColour (well.withAlpha (0.85f));
    g.fillRoundedRectangle (plate, ix::corner);
    g.setColour (dimText.withAlpha (0.9f));
    g.setFont (font);
    g.drawText (caption, plate, juce::Justification::centred);

    if (param != nullptr)
    {
        g.setColour (accent);
        g.fillRect (juce::Rectangle<float> (mx - 1.0f, b.getY(), 2.0f, b.getHeight()));
        juce::Path tri;
        tri.addTriangle (mx - 5.0f, b.getY(), mx + 5.0f, b.getY(), mx, b.getY() + 6.0f);
        g.fillPath (tri);
    }
}

void MarkerMeter::setFromX (float x)
{
    if (param != nullptr) setParamValue (*param, dbFor (x));
}

void MarkerMeter::mouseDown (const juce::MouseEvent& e)
{
    rightClick = ix::openOnRightClick (*this, param, e);
    if (param == nullptr || rightClick) return;
    param->beginChangeGesture();
    setFromX ((float) e.x);
}

void MarkerMeter::mouseDrag (const juce::MouseEvent& e) { if (! rightClick) setFromX ((float) e.x); }

void MarkerMeter::mouseUp (const juce::MouseEvent&)
{
    if (param != nullptr && ! rightClick) param->endChangeGesture();
}

void MarkerMeter::mouseDoubleClick (const juce::MouseEvent&)
{
    if (param == nullptr) return;
    param->beginChangeGesture();
    param->setValueNotifyingHost (param->getDefaultValue());
    param->endChangeGesture();
}

//==============================================================================
void KnobSet::create (juce::Component& parent, RelativeCompProcessor& proc, int set, juce::Colour c)
{
    const auto& pre = RelativeCompProcessor::setPrefix[(size_t) set];
    for (const auto& d : knobDefs)
    {
        auto k = std::make_unique<Knob>();
        k->id = d.id;
        k->slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        k->slider.setColour (juce::Slider::rotarySliderFillColourId, c);
        k->label.setText (d.name, juce::dontSendNotification);
        k->label.setJustificationType (juce::Justification::centred);
        k->label.setInterceptsMouseClicks (false, false);
        parent.addChildComponent (k->slider);
        parent.addChildComponent (k->label);
        k->att = std::make_unique<SliderAtt> (proc.apvts, pre + d.id, k->slider);
        if (auto* prm = proc.apvts.getParameter (pre + d.id))
            k->slider.setDoubleClickReturnValue (true, prm->convertFrom0to1 (prm->getDefaultValue()));
        k->slider.param = proc.apvts.getParameter (pre + d.id);
        k->slider.setTooltip (tipText (d.tip));
        knobs.push_back (std::move (k));
    }
}

KnobSet::Knob* KnobSet::find (const juce::String& id) const
{
    for (const auto& k : knobs)
        if (k->id == id) return k.get();
    return nullptr;
}

void KnobSet::hideAll()
{
    for (auto& k : knobs) { k->slider.setVisible (false); k->label.setVisible (false); }
}

//==============================================================================
SpectrumView::SpectrumView (RelativeCompProcessor& p)
    : proc (p),
      xLowParam (p.apvts.getParameter ("xLow")),
      xHighParam (p.apvts.getParameter ("xHigh"))
{
    for (int s = 0; s < 4; ++s)
    {
        const auto& pre = RelativeCompProcessor::setPrefix[(size_t) s];
        gainP[(size_t) s]  = p.apvts.getParameter (pre + "gain");
        cutP[(size_t) s]   = p.apvts.getParameter (pre + "maxCut");
        boostP[(size_t) s] = p.apvts.getParameter (pre + "maxBoost");
        modeP[(size_t) s]  = p.apvts.getParameter (pre + "mode");
    }
    passP  = { p.apvts.getParameter ("hpf"), p.apvts.getParameter ("lpf") };
    slopeP = { p.apvts.getParameter ("hpfSlope"), p.apvts.getParameter ("lpfSlope") };
    ringSelf.assign ((size_t) fftSize, 0.0f);
    ringKey.assign ((size_t) fftSize, 0.0f);
    ringOut.assign ((size_t) fftSize, 0.0f);
    pullOut.assign ((size_t) RelativeCompProcessor::analyserFifoSize, 0.0f);
    pullSelf.assign ((size_t) RelativeCompProcessor::analyserFifoSize, 0.0f);
    pullKey.assign ((size_t) RelativeCompProcessor::analyserFifoSize, 0.0f);
    fftBuf.assign ((size_t) fftSize * 2, 0.0f);
    selfDb.fill (-150.0f);
    keyDb.fill (-150.0f);
    outDb.fill (-150.0f);
    gainDb.fill (0.0f);
    proc.analyserOn.store (true);
}

SpectrumView::~SpectrumView()
{
    proc.analyserOn.store (false);
}

float SpectrumView::pointFreq (float p) { return 20.0f * std::pow (1000.0f, p / (float) (numPoints - 1)); }

juce::Rectangle<float> SpectrumView::plotArea() const
{
    return getLocalBounds().toFloat().reduced (1.0f).withTrimmedBottom (17.0f);
}

float SpectrumView::xForFreq (float f) const
{
    const auto r = plotArea();
    return r.getX() + r.getWidth() * std::log (f / 20.0f) / std::log (1000.0f);
}

float SpectrumView::freqForX (float x) const
{
    const auto r = plotArea();
    return 20.0f * std::pow (1000.0f, (x - r.getX()) / r.getWidth());
}

float SpectrumView::gainY (float db) const
{
    const auto r = plotArea();
    return r.getCentreY() - juce::jlimit (-1.0f, 1.0f, db / 24.0f) * r.getHeight() * 0.5f;
}

float SpectrumView::dbAtY (float y) const
{
    const auto r = plotArea();
    return (r.getCentreY() - y) / (r.getHeight() * 0.5f) * 24.0f;
}

juce::Range<float> SpectrumView::regionX (int set) const
{
    const auto r = plotArea();
    if (! threeBand) return { r.getX(), r.getRight() };
    const float xs[] = { r.getX(), xForFreq (f1), xForFreq (f2), r.getRight() };
    return { xs[set - 1], xs[set] };
}

bool SpectrumView::showsBoost (int set) const { return juce::roundToInt (valueOf (modeP[(size_t) set])) == rc::Ride; }

bool SpectrumView::filterOn (int i) const
{
    const float f = valueOf (passP[(size_t) i]);
    return filterOrder (i) > 0 && (i == 0 ? f > rc::Engine::hpfOffHz : f < rc::Engine::lpfOffHz);
}

int SpectrumView::filterOrder (int i) const
{
    return rc::orderForSlopeIndex (juce::roundToInt (valueOf (slopeP[(size_t) i])));
}

float SpectrumView::curveDbAt (float f, int skipFilter) const
{
    double mag;
    if (! threeBand)
    {
        mag = setGain[0];
    }
    else
    {
        // Crossover (LR4 + allpass on the low band) weighted by each band's gain
        using C = std::complex<double>;
        const double r2 = std::sqrt (2.0);
        auto den = [r2] (C s) { return s * s + r2 * s + 1.0; };
        auto lp2 = [&] (C s) { return 1.0 / den (s); };
        auto hp2 = [&] (C s) { return s * s / den (s); };
        auto ap2 = [&] (C s) { return (s * s - r2 * s + 1.0) / den (s); };
        const C s1 (0.0, f / f1), s2 (0.0, f / f2);
        const C l1 = lp2 (s1), h1 = hp2 (s1), l2 = lp2 (s2), h2 = hp2 (s2);
        mag = std::abs (setGain[1] * l1 * l1 * ap2 (s2) + setGain[2] * h1 * h1 * l2 * l2 + setGain[3] * h1 * h1 * h2 * h2);
    }
    // Butterworth magnitudes of the pass filters
    if (filterOn (0) && skipFilter != 0) mag /= std::sqrt (1.0 + std::pow ((double) valueOf (passP[0]) / f, 2.0 * filterOrder (0)));
    if (filterOn (1) && skipFilter != 1) mag /= std::sqrt (1.0 + std::pow ((double) f / valueOf (passP[1]), 2.0 * filterOrder (1)));
    return (float) juce::Decibels::gainToDecibels (mag, -60.0);
}

float SpectrumView::slopeAngle (float dbPerOct) const
{
    // Same angle as the drawn curve's asymptote: dB/oct in pixels over one octave in pixels
    const auto r = plotArea();
    const float pxPerDb = r.getHeight() * 0.5f / 24.0f, pxPerOct = r.getWidth() / std::log2 (1000.0f);
    return std::atan (dbPerOct * pxPerDb / pxPerOct);
}

juce::Point<float> SpectrumView::filterDot (int i) const
{
    const float f = juce::jlimit (20.0f, 20000.0f, valueOf (passP[(size_t) i]));
    const auto r = plotArea();
    // Kept a dot's radius inside the plot, so the dot at 20 Hz or 20 kHz is not cut off.
    // Height: the filter's own -3 dB point (a Butterworth is -3.01 dB at its cutoff whatever the order),
    // so the dot sits on the curve while on and stays at the same height when turned off.
    return { juce::jlimit (r.getX() + 7.0f, r.getRight() - 7.0f, xForFreq (f)), gainY (curveDbAt (f, i) - 3.0103f) };
}

juce::Point<float> SpectrumView::filterTip (int i) const
{
    const float a = slopeAngle (6.0f * (float) filterOrder (i)), len = 40.0f;
    return filterDot (i) + juce::Point<float> ((i == 0 ? -1.0f : 1.0f) * std::cos (a), std::sin (a)) * len;
}

SpectrumView::Hit SpectrumView::grabAt (juce::Point<float> p) const
{
    const auto r = plotArea();
    if (! r.expanded (6.0f).contains (p)) return {};
    for (int i = 0; i < 2; ++i)
        if (p.getDistanceFrom (filterTip (i)) < 9.0f) return { Grab::slope, i, 0 };
    for (int i = 0; i < 2; ++i)
        if (p.getDistanceFrom (filterDot (i)) < 9.0f) return { Grab::filter, i, 0 };
    if (! r.contains (p)) return {};
    if (threeBand)
    {
        if (std::abs (p.x - xForFreq (f1)) < 7.0f) return { Grab::divider, 0, 0 };
        if (std::abs (p.x - xForFreq (f2)) < 7.0f) return { Grab::divider, 1, 0 };
    }
    const int set = ! threeBand ? 0 : p.x < xForFreq (f1) ? 1 : p.x < xForFreq (f2) ? 2 : 3;
    const int ps = paramSet (set);
    if (std::abs (p.y - gainY (-valueOf (cutP[(size_t) ps]))) < 6.0f) return { Grab::cut, 0, set };
    if (showsBoost (set) && std::abs (p.y - gainY (valueOf (boostP[(size_t) ps]))) < 6.0f) return { Grab::boost, 0, set };
    return { Grab::gain, 0, set };
}

juce::RangedAudioParameter* SpectrumView::paramFor (const Hit& h) const
{
    const auto ps = (size_t) paramSet (h.set);
    switch (h.what)
    {
        case Grab::divider: return h.index == 0 ? xLowParam : xHighParam;
        case Grab::cut:     return cutP[ps];
        case Grab::boost:   return boostP[ps];
        case Grab::gain:    return gainP[ps];
        case Grab::filter:  return passP[(size_t) h.index];
        case Grab::slope:   return slopeP[(size_t) h.index];
        default:            return nullptr;
    }
}

void SpectrumView::analyse (const std::vector<float>& ring, int pos, std::array<float, numPoints>& out)
{
    for (int i = 0; i < fftSize; ++i)
        fftBuf[(size_t) i] = ring[(size_t) ((pos + i) % fftSize)];
    std::fill (fftBuf.begin() + fftSize, fftBuf.end(), 0.0f);
    window.multiplyWithWindowingTable (fftBuf.data(), (size_t) fftSize);
    fft.performFrequencyOnlyForwardTransform (fftBuf.data(), true);

    const float fs   = (float) proc.currentSampleRate.load();
    const float norm = 4.0f / (float) fftSize;          // Hann coherent gain 0.5, one-sided
    const float binPerHz = (float) fftSize / fs;
    const int lastBin = fftSize / 2 - 1;

    for (int p = 0; p < numPoints; ++p)
    {
        const float f = pointFreq ((float) p);
        const float lo = pointFreq ((float) p - 0.5f) * binPerHz, hi = pointFreq ((float) p + 0.5f) * binPerHz;
        float mag = 0.0f;
        if (hi - lo < 1.0f)
        {
            const float b = juce::jlimit (1.0f, (float) lastBin - 1.0f, f * binPerHz);
            const int i0 = (int) b;
            mag = juce::jmap (b - (float) i0, fftBuf[(size_t) i0], fftBuf[(size_t) i0 + 1]);
        }
        else
        {
            for (int b = juce::jmax (1, (int) std::ceil (lo)); b <= juce::jmin (lastBin, (int) hi); ++b)
                mag = juce::jmax (mag, fftBuf[(size_t) b]);
        }
        // +3 dB/oct tilt around 1 kHz so typical music reads roughly flat
        const float db = 20.0f * std::log10 (mag * norm + 1.0e-9f) + 3.0f * std::log2 (f / 1000.0f);
        out[(size_t) p] = db > out[(size_t) p] ? db : juce::jmax (db, out[(size_t) p] - 1.2f);
    }
}

void SpectrumView::update (bool three, bool isLinked, const std::array<float, 4>& totalDb, const std::array<bool, 4>& on)
{
    const int n = proc.pullAnalyser (pullSelf.data(), pullKey.data(), (int) pullSelf.size());
    for (int i = 0; i < n; ++i)
    {
        ringSelf[(size_t) ringPos] = pullSelf[(size_t) i];
        ringKey[(size_t) ringPos]  = pullKey[(size_t) i];
        ringPos = (ringPos + 1) % fftSize;
    }
    if (n > 0)
    {
        analyse (ringSelf, ringPos, selfDb);
        analyse (ringKey, ringPos, keyDb);
    }
    else
    {
        for (auto& v : selfDb) v -= 1.2f;
        for (auto& v : keyDb)  v -= 1.2f;
    }
    const int no = proc.pullOutput (pullOut.data(), (int) pullOut.size());
    for (int i = 0; i < no; ++i)
    {
        ringOut[(size_t) outPos] = pullOut[(size_t) i];
        outPos = (outPos + 1) % fftSize;
    }
    if (no > 0) analyse (ringOut, outPos, outDb);
    else for (auto& v : outDb) v -= 1.2f;

    threeBand = three;
    linked = isLinked;
    bandOn = on;
    f1 = valueOf (xLowParam);
    f2 = juce::jmax (valueOf (xHighParam), f1 * 1.25f);

    for (int s = 0; s < 4; ++s)
        setGain[(size_t) s] = juce::Decibels::decibelsToGain ((double) totalDb[(size_t) s]);
    for (int p = 0; p < numPoints; ++p)
        gainDb[(size_t) p] = curveDbAt (pointFreq ((float) p));
    repaint();
}

void SpectrumView::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    const auto r = plotArea();
    g.setColour (well);
    g.fillRoundedRectangle (bounds, ix::corner);

    // Band regions
    if (threeBand)
        for (int s = 1; s <= 3; ++s)
        {
            const auto x = regionX (s);
            g.setColour (bandColour[s].withAlpha (bandOn[(size_t) s] ? 0.13f : 0.04f));
            g.fillRect (juce::Rectangle<float>::leftTopRightBottom (x.getStart(), r.getY(), x.getEnd(), r.getBottom()));
        }

    // Grid
    g.setFont (juce::FontOptions (11.0f));
    for (float f : { 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f })
    {
        const float x = xForFreq (f);
        g.setColour (juce::Colours::white.withAlpha (0.06f));
        g.drawVerticalLine ((int) x, r.getY(), r.getBottom());
        g.setColour (dimText);
        g.drawText (f >= 1000 ? juce::String ((int) (f / 1000)) + "k" : juce::String ((int) f),
                    juce::Rectangle<float> (x - 20, r.getBottom() + 1, 40, 15), juce::Justification::centred);
    }
    for (float db : { -12.0f, 12.0f })
    {
        g.setColour (juce::Colours::white.withAlpha (0.05f));
        g.drawHorizontalLine ((int) gainY (db), r.getX(), r.getRight());
        g.setColour (dimText.withAlpha (0.8f));
        g.drawText ((db > 0 ? "+" : "") + juce::String ((int) db), juce::Rectangle<float> (r.getRight() - 30, gainY (db) - 14, 26, 13),
                    juce::Justification::centredRight);
    }
    g.setColour (juce::Colours::white.withAlpha (0.18f));
    g.drawHorizontalLine ((int) gainY (0.0f), r.getX(), r.getRight());

    // Spectra (-90..0 dB)
    auto specY = [&] (float db) { return r.getBottom() - juce::jlimit (0.0f, 1.0f, (db + 90.0f) / 90.0f) * r.getHeight(); };
    auto curve = [&] (const std::array<float, numPoints>& d, auto yOf)
    {
        juce::Path p;
        for (int i = 0; i < numPoints; ++i)
        {
            const float x = r.getX() + r.getWidth() * (float) i / (float) (numPoints - 1);
            if (i == 0) p.startNewSubPath (x, yOf (d[0])); else p.lineTo (x, yOf (d[(size_t) i]));
        }
        return p;
    };
    // The input as a grey fill, the output as a white line over it, the key in pink
    auto fill = curve (selfDb, specY);
    fill.lineTo (r.getRight(), r.getBottom());
    fill.lineTo (r.getX(), r.getBottom());
    fill.closeSubPath();
    g.setColour (dimText.withAlpha (0.2f));
    g.fillPath (fill);
    if (proc.keyConnected.load())
    {
        g.setColour (keyCol.withAlpha (0.85f));
        g.strokePath (curve (keyDb, specY), juce::PathStrokeType (1.3f));
    }
    g.setColour (textCol.withAlpha (0.8f));
    g.strokePath (curve (outDb, specY), juce::PathStrokeType (1.2f));

    // Max Cut / Max Boost limits per band (dashed, draggable)
    const float dashes[] = { 6.0f, 4.0f };
    for (int s = threeBand ? 1 : 0; s <= (threeBand ? 3 : 0); ++s)
    {
        const auto x = regionX (s);
        const auto ps = (size_t) paramSet (s);
        g.setColour (bandColour[s].withAlpha (bandOn[(size_t) s] ? 0.95f : 0.35f));
        const float yc = gainY (-valueOf (cutP[ps]));
        g.drawDashedLine ({ x.getStart() + 3, yc, x.getEnd() - 3, yc }, dashes, 2, 1.6f);
        if (showsBoost (s))
        {
            const float yb = gainY (valueOf (boostP[ps]));
            g.drawDashedLine ({ x.getStart() + 3, yb, x.getEnd() - 3, yb }, dashes, 2, 1.6f);
        }
    }

    // Gain curve
    g.setColour (threeBand ? textCol : bandColour[0]);
    g.strokePath (curve (gainDb, [this] (float db) { return gainY (db); }),
                  juce::PathStrokeType (2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // Crossover dividers
    if (threeBand)
    {
        for (int i = 0; i < 2; ++i)
        {
            const float f = i == 0 ? f1 : f2;
            const float x = xForFreq (f);
            const bool active = drag.what == Grab::divider && drag.index == i;
            g.setColour (textCol.withAlpha (active ? 0.95f : 0.55f));
            g.drawLine (x, r.getY(), x, r.getBottom(), active ? 2.0f : 1.4f);
            const auto tag = juce::Rectangle<float> (x - 30, r.getY() + 4, 60, 17);
            g.setColour (panel);
            g.fillRoundedRectangle (tag, ix::corner);
            g.setColour (textCol);
            g.drawText (f >= 1000 ? juce::String (f / 1000.0f, 2) + " k" : juce::String (juce::roundToInt (f)) + " Hz",
                        tag, juce::Justification::centred);
        }
    }

    // Pass filter handles: dot on the curve at the cutoff, bar along the roll-off (its angle is the slope)
    for (int i = 0; i < 2; ++i)
    {
        const auto dot = filterDot (i);
        const bool on = filterOn (i);
        const bool active = (drag.what == Grab::filter || drag.what == Grab::slope) && drag.index == i;
        // The bar stays visible while off (flat when the slope is Off) so it can be turned back down
        const auto tip = filterTip (i);
        g.setColour (textCol.withAlpha (active ? 0.95f : on ? 0.7f : 0.35f));
        g.drawLine ({ dot, tip }, 2.0f);
        g.fillEllipse (juce::Rectangle<float> (9.0f, 9.0f).withCentre (tip));
        g.setColour (well);
        g.fillEllipse (juce::Rectangle<float> (4.0f, 4.0f).withCentre (tip));
        if (on)
        {
            g.setColour (textCol);
            g.fillEllipse (juce::Rectangle<float> (13.0f, 13.0f).withCentre (dot));
        }
        else
        {
            g.setColour (well);
            g.fillEllipse (juce::Rectangle<float> (12.0f, 12.0f).withCentre (dot));
            g.setColour (textCol.withAlpha (0.6f));
            g.drawEllipse (juce::Rectangle<float> (12.0f, 12.0f).withCentre (dot), 1.5f);
        }
    }

    // Value tag while dragging
    if (drag.what == Grab::gain || drag.what == Grab::cut || drag.what == Grab::boost
        || drag.what == Grab::filter || drag.what == Grab::slope)
    {
        const juce::String nm = drag.what == Grab::gain ? "Gain" : drag.what == Grab::cut ? "Max Cut"
                              : drag.what == Grab::boost ? "Max Boost" : drag.index == 0 ? "HPF" : "LPF";
        const auto text = nm + "  " + paramFor (drag)->getCurrentValueAsText();
        auto tag = juce::Rectangle<float> (0, 0, 120, 20).withCentre (tagPos.translated (0, -22));
        tag = tag.constrainedWithin (r);
        g.setColour (panel);
        g.fillRoundedRectangle (tag, ix::corner);
        g.setColour (bandColour[drag.set]);
        g.drawRoundedRectangle (tag, ix::corner, 1.0f);
        g.setColour (textCol);
        g.drawText (text, tag, juce::Justification::centred);
    }
}

void SpectrumView::mouseMove (const juce::MouseEvent& e)
{
    const auto h = grabAt (e.position);
    const char* tip = h.what == Grab::divider ? tipDivider : h.what == Grab::filter ? (h.index == 0 ? tipHpf : tipLpf)
                    : h.what == Grab::slope ? tipSlope : h.what == Grab::cut ? tipMaxCut : h.what == Grab::boost ? tipMaxBoost
                    : tipSpectrum;
    setTooltip (tipText (tip));
    setMouseCursor (h.what == Grab::divider || h.what == Grab::filter ? juce::MouseCursor::LeftRightResizeCursor
                    : h.what == Grab::slope ? juce::MouseCursor::DraggingHandCursor
                    : h.what == Grab::none  ? juce::MouseCursor::NormalCursor
                                            : juce::MouseCursor::UpDownResizeCursor);
}

void SpectrumView::mouseDown (const juce::MouseEvent& e)
{
    rightClick = ix::openOnRightClick (*this, paramFor (grabAt (e.position)), e);
    if (rightClick) { drag = {}; return; }
    drag = grabAt (e.position);
    if (auto* p = paramFor (drag))
    {
        p->beginChangeGesture();
        dragStartValue = valueOf (p);
        dragStartY = e.position.y;
        tagPos = e.position;
    }
}

void SpectrumView::mouseDrag (const juce::MouseEvent& e)
{
    auto* p = paramFor (drag);
    if (p == nullptr) return;
    tagPos = e.position;
    switch (drag.what)
    {
        case Grab::divider: setParamValue (*p, freqForX (e.position.x)); break;
        case Grab::cut:     setParamValue (*p, -dbAtY (e.position.y)); break;
        case Grab::boost:   setParamValue (*p, dbAtY (e.position.y)); break;
        case Grab::gain:    setParamValue (*p, dragStartValue + dbAtY (e.position.y) - dbAtY (dragStartY)); break;
        case Grab::filter:  setParamValue (*p, freqForX (e.position.x)); break;
        case Grab::slope:
        {
            // Angle of the mouse around the dot, on the roll-off side, snapped to the nearest slope step
            const auto d = e.position - filterDot (drag.index);
            const float dx = juce::jmax (1.0f, (drag.index == 0 ? -1.0f : 1.0f) * d.x);
            const float a = std::atan2 (juce::jmax (0.0f, d.y), dx);
            int best = 0;
            for (int k = 1; k <= 6; ++k)   // k = 0 is Off (horizontal)
                if (std::abs (slopeAngle (6.0f * (float) rc::orderForSlopeIndex (k)) - a)
                    < std::abs (slopeAngle (6.0f * (float) rc::orderForSlopeIndex (best)) - a))
                    best = k;
            setParamValue (*p, (float) best);
            break;
        }
        default: break;
    }
    repaint();
}

void SpectrumView::mouseUp (const juce::MouseEvent&)
{
    if (rightClick) { rightClick = false; return; }
    if (auto* p = paramFor (drag)) p->endChangeGesture();
    drag = {};
    repaint();
}

void SpectrumView::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (auto* p = paramFor (grabAt (e.position)))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->getDefaultValue());
        p->endChangeGesture();
    }
}

//==============================================================================
OutputStrip::OutputStrip (RelativeCompProcessor& p) : proc (p), ceilingP (p.apvts.getParameter ("ceiling"))
{
    addAndMakeVisible (limitButton);
    limitAtt = std::make_unique<ButtonAtt> (proc.apvts, "limit", limitButton);
    limitButton.setTooltip (u8 ("出力のピークが Ceiling を超えないように抑えます。音が 1 ms 遅れますが、DAW が補正します"));
    setTooltip (tipText ("白い棒は出力のピーク、色の棒はリミッターが下げた量です"));
    ceilingField.bind (ceilingP, "Ceiling", tipText ("出力の天井です"));
    ceilingField.setAccent (bandColour[0]);
    addAndMakeVisible (ceilingField);
    setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
}

float OutputStrip::yFor (float db) const
{
    const auto m = meterArea.toFloat();
    return m.getBottom() - (juce::jlimit (bottomDb, topDb, db) - bottomDb) / (topDb - bottomDb) * m.getHeight();
}

void OutputStrip::resized()
{
    auto r = getLocalBounds();
    limitButton.setBounds (r.removeFromBottom (22));
    r.removeFromBottom (4);
    ceilingField.setBounds (r.removeFromBottom (32));
    r.removeFromBottom (6);
    meterArea = r;
}

void OutputStrip::refresh()
{
    const float pk = proc.outPeak.exchange (0.0f), lg = proc.limiterGain.exchange (1.0f);
    const float pkDb = pk > 1.0e-6f ? 20.0f * std::log10 (pk) : -100.0f;
    peakDb = pkDb > peakDb ? pkDb : juce::jmax (pkDb, peakDb - 0.8f);
    const float g = 20.0f * std::log10 (juce::jmax (lg, 1.0e-6f));
    grDb = g < grDb ? g : juce::jmin (0.0f, grDb + 0.5f);
    ceilingField.refresh();
    repaint (meterArea);
}

void OutputStrip::paint (juce::Graphics& g)
{
    const auto m = meterArea.toFloat();
    g.setColour (well);
    g.fillRoundedRectangle (m, ix::corner);

    // Output peak (left part) and limiter gain reduction (right strip, from the top)
    auto bar = m.reduced (4.0f, 2.0f).withTrimmedRight (12.0f);
    g.setColour (textCol.withAlpha (0.6f));
    g.fillRect (bar.withTop (yFor (peakDb)));
    auto gr = m.reduced (4.0f, 2.0f).removeFromRight (8.0f);
    g.setColour (bandColour[0].withAlpha (0.85f));
    g.fillRect (gr.withHeight (juce::jlimit (0.0f, 1.0f, -grDb / 12.0f) * gr.getHeight()));

    // Scale marks
    g.setFont (juce::FontOptions (9.5f));
    for (float db : { 0.0f, -12.0f, -24.0f })
    {
        g.setColour (juce::Colours::white.withAlpha (0.12f));
        g.drawHorizontalLine ((int) yFor (db), m.getX() + 2, m.getRight() - 2);
    }

    // Ceiling marker
    const float y = yFor (ceilingP->convertFrom0to1 (ceilingP->getValue()));
    g.setColour (bandColour[0].withAlpha (limiterOn() ? 1.0f : 0.35f));
    g.fillRect (juce::Rectangle<float> (m.getX(), y - 1.0f, m.getWidth(), 2.0f));
    juce::Path tri;
    tri.addTriangle (m.getX(), y - 5.0f, m.getX(), y + 5.0f, m.getX() + 6.0f, y);
    g.fillPath (tri);
}

void OutputStrip::mouseDown (const juce::MouseEvent& e)
{
    rightClick = ix::openOnRightClick (*this, ceilingP, e);
    if (rightClick || ! meterArea.contains (e.getPosition())) return;
    ceilingP->beginChangeGesture();
    mouseDrag (e);
}

void OutputStrip::mouseDrag (const juce::MouseEvent& e)
{
    if (rightClick) return;
    const auto m = meterArea.toFloat();
    const float db = bottomDb + (m.getBottom() - (float) e.y) / m.getHeight() * (topDb - bottomDb);
    setParamValue (*ceilingP, db);
    repaint (meterArea);
}

void OutputStrip::mouseUp (const juce::MouseEvent& e)
{
    if (rightClick) { rightClick = false; return; }
    if (meterArea.contains (e.getMouseDownPosition())) ceilingP->endChangeGesture();
}

void OutputStrip::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (! meterArea.contains (e.getPosition())) return;
    ceilingP->beginChangeGesture();
    ceilingP->setValueNotifyingHost (ceilingP->getDefaultValue());
    ceilingP->endChangeGesture();
}

//==============================================================================
void CurveGraph::update (const rc::BandParams& bp, double now, bool nowOk, bool isActive)
{
    p = bp; x = now; xOk = nowOk; active = isActive;
    repaint();
}

void CurveGraph::paint (juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    g.setColour (well);
    g.fillRoundedRectangle (b, ix::corner);

    const bool comp = p.mode == rc::Comp;
    // Comp: input -60..0 against output -60..0. Duck, Ride: difference -24..24 against gain change -24..+12.
    const float xLo = comp ? -60.0f : -24.0f, xHi = comp ? 0.0f : 24.0f;
    const float yLo = comp ? -60.0f : -24.0f, yHi = comp ? 0.0f : 12.0f;
    const auto area = b.reduced (5.0f).withTrimmedBottom (14.0f);
    auto px = [&] (double v) { return area.getX() + (float) (v - xLo) / (xHi - xLo) * area.getWidth(); };
    auto py = [&] (double v) { return area.getBottom() - (juce::jlimit (yLo, yHi, (float) v) - yLo) / (yHi - yLo) * area.getHeight(); };
    auto yOf = [&] (double v) { const double gdb = rc::staticGainDb (p, v); return comp ? v + gdb : gdb; };

    const float dashes[] = { 3.0f, 3.0f };
    g.setColour (juce::Colours::white.withAlpha (0.16f));
    if (comp) g.drawDashedLine ({ px (xLo), py (yLo), px (xHi), py (yHi) }, dashes, 2, 1.0f);   // no change
    else      g.drawDashedLine ({ area.getX(), py (0), area.getRight(), py (0) }, dashes, 2, 1.0f);

    // The setting the curve turns at: Threshold (Comp), Duck Thr, Target
    const float at = comp ? p.threshDb : p.mode == rc::Duck ? p.duckThreshDb : p.targetDb;
    const juce::String atName = comp ? "Thr" : p.mode == rc::Duck ? "Thr" : "Target";
    g.setColour (colour.withAlpha (0.55f));
    g.drawDashedLine ({ px (at), area.getY(), px (at), area.getBottom() }, dashes, 2, 1.0f);
    g.setFont (juce::FontOptions (10.5f));
    g.setColour (dimText);
    const bool labelLeft = px (at) > area.getRight() - 44.0f;
    g.drawText (atName, juce::Rectangle<float> (labelLeft ? px (at) - 44.0f : px (at) + 4.0f, area.getY(), 40.0f, 12.0f),
                labelLeft ? juce::Justification::centredRight : juce::Justification::centredLeft);

    juce::Path line;
    constexpr int steps = 96;
    for (int i = 0; i <= steps; ++i)
    {
        const double v = xLo + (xHi - xLo) * i / steps;
        if (i == 0) line.startNewSubPath (px (v), py (yOf (v))); else line.lineTo (px (v), py (yOf (v)));
    }
    g.setColour (colour.withAlpha (active ? 1.0f : 0.35f));
    g.strokePath (line, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    if (xOk && active)
    {
        const double v = juce::jlimit ((double) xLo, (double) xHi, x);
        g.setColour (textCol);
        g.fillEllipse (juce::Rectangle<float> (8.0f, 8.0f).withCentre ({ px (v), py (yOf (v)) }));
    }

    // Axis names: across, then up
    g.setColour (dimText);
    const auto axes = b.reduced (5.0f, 2.0f).removeFromBottom (13.0f);
    const auto across = comp ? u8 ("入る音量") : p.mode == rc::Duck ? u8 ("Sidechain − 自分") : u8 ("自分 − Sidechain");
    const auto up = comp ? u8 ("出る音量") : u8 ("音量の変化");
    g.setFont (captionFont (across, 10.5f));
    g.drawText (across, axes, juce::Justification::centredLeft);
    g.drawText (up, axes, juce::Justification::centredRight);
}

//==============================================================================
BandColumn::BandColumn (RelativeCompProcessor& p, int setIndex)
    : proc (p), set (setIndex), colour (bandColour[setIndex]),
      modeSel (*p.apvts.getParameter (RelativeCompProcessor::setPrefix[(size_t) setIndex] + "mode"), { "Comp", "Duck", "Ride" }),
      source (setIndex)
{
    const auto& pre = RelativeCompProcessor::setPrefix[(size_t) set];
    onButton.setButtonText (RelativeCompProcessor::setName[(size_t) set]);
    addAndMakeVisible (onButton);
    onAtt = std::make_unique<ButtonAtt> (proc.apvts, pre + "on", onButton);
    curve.setColour (colour);
    addAndMakeVisible (curve);
    modeSel.setAccent (colour);
    modeSel.setTips ({ u8 (tipModes[0]), u8 (tipModes[1]), u8 (tipModes[2]) });
    onButton.setTooltip (u8 (tipOn));
    levelMeter.setTooltip (tipText (tipLevel));
    diffMeter.setTooltip (tipText (tipDiff));
    addAndMakeVisible (modeSel);
    knobs.create (*this, proc, set, colour);
    for (auto* m : { &levelMeter, &diffMeter }) addAndMakeVisible (*m);
    for (auto* f : { &levelField, &diffField, &gainField, &cutField, &boostField })
    {
        f->setAccent (colour);
        addAndMakeVisible (*f);
    }
    history.fill (0.0f);
    rebind();
    refresh();
}

void BandColumn::rebind()
{
    const auto& pre = RelativeCompProcessor::setPrefix[(size_t) source];
    auto prm = [&] (const char* id) { return proc.apvts.getParameter (pre + id); };
    gainParam = proc.apvts.getRawParameterValue (pre + "gain");
    const int mode = juce::jmax (0, shownMode);

    if (mode == rc::Comp)
    {
        levelMeter.bind (prm ("thresh"), colour, MarkerMeter::Shade::aboveMarker);
        levelField.bind (prm ("thresh"), "Threshold", tipText (tipThresh));
    }
    else
    {
        levelMeter.bind (prm ("floor"), colour, MarkerMeter::Shade::belowMarker);
        levelField.bind (prm ("floor"), "Floor", tipText (tipFloor));
    }
    levelMeter.setCaption ("Level");

    if (mode == rc::Duck)
    {
        diffMeter.bind (prm ("duckThresh"), colour, MarkerMeter::Shade::aboveMarker);
        diffMeter.setCaption (u8 ("Sidechain − 自分"));
        diffField.bind (prm ("duckThresh"), "Duck Thr", tipText (tipDuckThr));
    }
    else if (mode == rc::Ride)
    {
        diffMeter.bind (prm ("target"), colour, MarkerMeter::Shade::none);
        diffMeter.setCaption (u8 ("自分 − Sidechain"));
        diffField.bind (prm ("target"), "Target", tipText (tipTarget));
    }
    diffMeter.setVisible (mode != rc::Comp);
    diffField.setVisible (mode != rc::Comp);

    gainField.bind (prm ("gain"), "Gain", tipText (tipGain));
    cutField.bind (prm ("maxCut"), "Max Cut", tipText (tipMaxCut));
    boostField.bind (prm ("maxBoost"), "Max Boost", tipText (tipMaxBoost));
    boostField.setVisible (mode == rc::Ride);
}

void BandColumn::setParamSource (int s)
{
    if (s == source) return;
    source = s;
    rebind();
}

void BandColumn::setShowKnobs (bool show)
{
    if (show == showKnobs) return;
    showKnobs = show;
    resized();
    repaint();
}

void BandColumn::refresh()
{
    modeSel.refresh();
    const int mode = modeSel.getIndex();
    if (mode != shownMode)
    {
        shownMode = mode;
        rebind();
        resized();
        repaint();
    }

    const auto& m = proc.meters[(size_t) set];
    totalDb = m.gainDb.load() + gainParam->load();
    mainDb  = m.mainDb.load();
    keyDb   = m.keyDb.load();
    history[(size_t) histPos] = totalDb;
    histPos = (histPos + 1) % (int) history.size();

    const bool keyOk  = proc.keyConnected.load() && keyDb > -89.0f;
    const bool selfOk = mainDb > -89.0f;
    levelMeter.setValues (mainDb, selfOk, keyDb, keyOk, mode != rc::Comp);
    if (mode == rc::Duck)      diffMeter.setValues (keyDb - mainDb, keyOk && selfOk, 0, false, false);
    else if (mode == rc::Ride) diffMeter.setValues (mainDb - keyDb, keyOk && selfOk, 0, false, false);
    for (auto* f : { &levelField, &diffField, &gainField, &cutField, &boostField }) f->refresh();

    // The curve uses the values this column edits (Low's while linked) with the column's own mode
    auto bp = proc.readBand (source);
    bp.mode = mode;
    const double now = mode == rc::Comp ? mainDb : mode == rc::Duck ? keyDb - mainDb : mainDb - keyDb;
    curve.update (bp, now, mode == rc::Comp ? selfOk : keyOk && selfOk, isOn());
    curve.setTooltip (u8 (tipCurve[juce::jlimit (0, 2, mode)]));

    repaint (numberArea.getUnion (histArea));
}

void BandColumn::resized()
{
    knobs.hideAll();
    const bool wide = getWidth() > 600;     // Full: one band across the width, its knobs in a panel below
    topPanel = getLocalBounds();
    knobPanel = {};
    if (wide)
    {
        topPanel = topPanel.removeFromTop (topHeight);
        knobPanel = getLocalBounds().withTrimmedTop (topHeight + knobGap);
    }
    auto r = topPanel.reduced (10);
    r.removeFromTop (4);

    auto header = r.removeFromTop (26);
    modeSel.setBounds (header.removeFromRight (156));
    onButton.setBounds (header.removeFromLeft (90));
    r.removeFromTop (6);

    // Number, gain history and the curve
    const int fieldW = 98, rowH = 30;
    juce::Rectangle<int> rows;
    if (wide)
    {
        // Meters and fields at the left, the curve in the middle, the number and its history at the right
        auto right = r.removeFromRight (200);
        numberArea = right.removeFromTop (44);
        right.removeFromTop (6);
        histArea = right;
        r.removeFromRight (14);
        curve.setBounds (r.removeFromRight (260));
        r.removeFromRight (14);
        rows = r;
    }
    else
    {
        auto block = r.removeFromTop (100);
        auto left = block.removeFromLeft (128);
        numberArea = left.removeFromTop (44);
        histArea = left;
        block.removeFromLeft (10);
        curve.setBounds (block);
        r.removeFromTop (8);
        rows = r;
    }

    auto row = rows.removeFromTop (rowH);
    levelField.setBounds (row.removeFromRight (fieldW));
    row.removeFromRight (6);
    levelMeter.setBounds (row);
    rows.removeFromTop (6);

    row = rows.removeFromTop (rowH);
    diffField.setBounds (row.removeFromRight (fieldW));
    row.removeFromRight (6);
    diffMeter.setBounds (row);
    rows.removeFromTop (8);

    row = rows.removeFromTop (rowH);
    const int w = (row.getWidth() - 6 * 2) / 3;     // same width in every mode, so the fields line up across bands
    gainField.setBounds (row.removeFromLeft (w));
    row.removeFromLeft (6);
    cutField.setBounds (row.removeFromLeft (w));
    row.removeFromLeft (6);
    boostField.setBounds (row.removeFromLeft (w));
    rows.removeFromTop (8);

    if (showKnobs)
    {
        std::vector<KnobSet::Knob*> ks;
        for (const auto& id : knobIdsFor (juce::jmax (0, shownMode)))
            if (auto* k = knobs.find (id)) ks.push_back (k);
        placeRow (ks, wide ? knobPanel.reduced (12, 8) : rows, wide ? 104 : 110, 104);
    }
}

void BandColumn::paint (juce::Graphics& g)
{
    const bool on = isOn();
    drawPanel (g, topPanel, colour, on);
    if (! knobPanel.isEmpty()) drawPanel (g, knobPanel, colour, on);

    // Current gain change: the number to read first
    g.setColour (on ? textCol : dimText);
    g.setFont (juce::FontOptions (30.0f, juce::Font::bold));
    g.drawText (signedDb (totalDb), numberArea, juce::Justification::centredLeft);

    // Gain history, newest on the right, +/-24 dB
    const auto h = histArea.toFloat();
    g.setColour (well);
    g.fillRoundedRectangle (h, ix::corner);
    const float cy = h.getCentreY();
    juce::Path p;
    const int n = (int) history.size();
    p.startNewSubPath (h.getX(), cy);
    for (int i = 0; i < n; ++i)
    {
        const float v = history[(size_t) ((histPos + i) % n)];
        p.lineTo (h.getX() + h.getWidth() * (float) i / (float) (n - 1),
                  cy - juce::jlimit (-1.0f, 1.0f, v / 24.0f) * (h.getHeight() * 0.5f - 1.0f));
    }
    p.lineTo (h.getRight(), cy);
    p.closeSubPath();
    g.setColour (colour.withAlpha (on ? 0.85f : 0.35f));
    g.fillPath (p);
    g.setColour (juce::Colours::white.withAlpha (0.2f));
    g.drawHorizontalLine ((int) cy, h.getX(), h.getRight());
}

//==============================================================================
LinkedKnobs::LinkedKnobs (RelativeCompProcessor& p)
{
    knobs.create (*this, p, 1, shared);
    // The bands can use different modes while sharing these knobs, so name the mode a knob belongs to
    if (auto* k = knobs.find ("ratio"))  k->label.setText ("Comp Ratio", juce::dontSendNotification);
    if (auto* k = knobs.find ("amount")) k->label.setText ("Ride Amount", juce::dontSendNotification);
}

void LinkedKnobs::setModesInUse (const std::array<bool, 3>& used)
{
    if (used == modes) return;
    modes = used;
    resized();
}

void LinkedKnobs::resized()
{
    knobs.hideAll();
    auto r = getLocalBounds().reduced (12, 8);
    std::vector<KnobSet::Knob*> ks;
    for (const auto& d : knobDefs)
    {
        bool needed = false;
        for (int m = 0; m < 3; ++m)
            if (modes[(size_t) m])
                for (const auto& id : knobIdsFor (m)) needed = needed || id == d.id;
        if (needed)
            if (auto* k = knobs.find (d.id)) ks.push_back (k);
    }
    placeRow (ks, r, 120, 104);
}

void LinkedKnobs::paint (juce::Graphics& g)
{
    drawPanel (g, getLocalBounds(), shared, true);
}

//==============================================================================
RelativeCompEditor::RelativeCompEditor (RelativeCompProcessor& p)
    : AudioProcessorEditor (p), proc (p), spectrum (p), outputStrip (p), linkedKnobs (p),
      bandMode (*p.apvts.getParameter ("bandMode"), { "Full", "3 Band" })
{
    setLookAndFeel (&lnf);
    auto& apvts = proc.apvts;
    addChildComponent (valueEntry);
    bandMode.setTips ({ u8 (tipBandModes[0]), u8 (tipBandModes[1]) });

    addAndMakeVisible (spectrum);
    addAndMakeVisible (outputStrip);
    for (int s = 0; s < RelativeCompProcessor::numSets; ++s)
    {
        columns[(size_t) s] = std::make_unique<BandColumn> (proc, s);
        addChildComponent (*columns[(size_t) s]);
    }
    addChildComponent (linkedKnobs);

    addAndMakeVisible (bandMode);
    for (auto* b : { &linkButton, &lookaheadButton, &weightingButton }) addAndMakeVisible (*b);
    linkAtt      = std::make_unique<ButtonAtt> (apvts, "link", linkButton);
    lookaheadAtt = std::make_unique<ButtonAtt> (apvts, "lookahead", lookaheadButton);
    weightingAtt = std::make_unique<ButtonAtt> (apvts, "weighting", weightingButton);
    linkButton.setTooltip (u8 ("Mid と High の設定を Low と共通にします。On とモードはバンドごとに選べます"));
    lookaheadButton.setTooltip (u8 ("5 ms 先読みして、立ち上がりも逃さず抑えます。音が 5 ms 遅れますが、DAW が補正します"));
    weightingButton.setTooltip (u8 ("Full の Ride で、耳の感じ方に近い重みで音量を測ります"));

    output.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    output.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 76, 16);
    output.setColour (juce::Slider::rotarySliderFillColourId, ix::colour::arcValue);
    output.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    addAndMakeVisible (output);
    outputAtt = std::make_unique<SliderAtt> (apvts, "output", output);
    output.param = apvts.getParameter ("output");
    output.setTooltip (tipText (tipOutput));
    if (auto* prm = apvts.getParameter ("output"))
        output.setDoubleClickReturnValue (true, prm->convertFrom0to1 (prm->getDefaultValue()));
    outputLabel.setText ("Output", juce::dontSendNotification);
    outputLabel.setJustificationType (juce::Justification::centred);
    outputLabel.setFont (juce::FontOptions (12.5f));
    addAndMakeVisible (outputLabel);

    setSize (1080, 724);
    timerCallback();
    startTimerHz (30);
}

RelativeCompEditor::~RelativeCompEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

void RelativeCompEditor::resized()
{
    auto r = getLocalBounds().reduced (12);
    header = r.removeFromTop (28).withTrimmedTop (-12).reduced (4, 0);
    auto footer = r.removeFromBottom (40);
    r.removeFromBottom (8);

    // Right column: output meter with the limiter, then the Output knob
    auto right = r.removeFromRight (84);
    r.removeFromRight (8);
    constexpr int specH = 232;
    outputStrip.setBounds (right.removeFromTop (specH + 4 + 32 + 4 + 22).reduced (6, 0));
    right.removeFromTop (12);
    outputRule = right.removeFromTop (1);
    right.removeFromTop (10);
    outputLabel.setBounds (right.removeFromTop (16));
    output.setBounds (right.removeFromTop (76));

    spectrum.setBounds (r.removeFromTop (specH));
    r.removeFromTop (10);

    const int gap = 10;
    const int topH = BandColumn::topHeight, knobTop = topH + BandColumn::knobGap;
    if (! shownThreeBand)
    {
        columns[0]->setBounds (r);
    }
    else
    {
        auto colArea = shownLinked ? r.withHeight (topH) : r;
        const int w = (colArea.getWidth() - 2 * gap) / 3;
        for (int b = 0; b < 3; ++b)
            columns[(size_t) b + 1]->setBounds (colArea.getX() + b * (w + gap), colArea.getY(), w, colArea.getHeight());
        if (shownLinked)
            linkedKnobs.setBounds (r.withTrimmedTop (knobTop));
    }

    // Footer: global settings, left to right in order of use
    auto f = footer.withSizeKeepingCentre (footer.getWidth(), 26);
    bandMode.setBounds (f.removeFromLeft (150));
    f.removeFromLeft (16);
    linkButton.setBounds (f.removeFromLeft (64));
    lookaheadButton.setBounds (f.removeFromLeft (100));
    latencyArea = f.removeFromLeft (64);
    f.removeFromLeft (8);
    weightingButton.setBounds (f.removeFromLeft (136));
    lampArea = f.removeFromRight (96);
}

void RelativeCompEditor::paint (juce::Graphics& g)
{
    g.fillAll (face);
    ix::drawHeader (g, header, "RelativeComp");
    g.setColour (edge);
    g.drawHorizontalLine (getHeight() - 56, 12.0f, (float) getWidth() - 12.0f);
    g.fillRect (outputRule);

    g.setFont (juce::FontOptions (12.0f));
    if (shownLatency > 0)
    {
        g.setColour (dimText);
        g.drawText (juce::String (shownLatency) + " smp", latencyArea, juce::Justification::centredLeft);
    }

    // Sidechain lamp
    auto lamp = lampArea;
    const auto dot = lamp.removeFromLeft (14).withSizeKeepingCentre (10, 10).toFloat();
    g.setColour (keyConnected ? keyCol : juce::Colour (0xff4a4e55));
    g.fillEllipse (dot);
    lamp.removeFromLeft (6);
    g.setColour (keyConnected ? textCol : dimText);
    g.drawText ("Sidechain", lamp, juce::Justification::centredLeft);

}

void RelativeCompEditor::timerCallback()
{
    bandMode.refresh();
    const bool three  = bandMode.getIndex() == 1;
    const bool linked = three && linkButton.getToggleState();
    if (three != shownThreeBand || linked != shownLinked || ! layoutDone)
    {
        shownThreeBand = three;
        shownLinked = linked;
        layoutDone = true;
        columns[0]->setVisible (! three);
        for (int b = 1; b < 4; ++b)
        {
            columns[(size_t) b]->setVisible (three);
            columns[(size_t) b]->setShowKnobs (! linked);
        }
        columns[2]->setParamSource (linked ? 1 : 2);
        columns[3]->setParamSource (linked ? 1 : 3);
        linkedKnobs.setVisible (linked);
        linkButton.setEnabled (three);
        resized();
    }

    for (auto& c : columns)
        if (c->isVisible()) c->refresh();

    if (linked)
    {
        std::array<bool, 3> used {};
        for (int b = 1; b < 4; ++b) used[(size_t) columns[(size_t) b]->getMode()] = true;
        linkedKnobs.setModesInUse (used);
    }

    weightingButton.setEnabled (! three && columns[0]->getMode() == rc::Ride);

    std::array<float, 4> total {};
    std::array<bool, 4> on {};
    for (int s = 0; s < 4; ++s)
    {
        total[(size_t) s] = columns[(size_t) s]->getTotalDb();
        on[(size_t) s]    = columns[(size_t) s]->isOn();
    }
    spectrum.update (three, linked, total, on);
    outputStrip.refresh();

    const bool key = proc.keyConnected.load();
    const int lat = proc.getLatencySamples();
    if (key != keyConnected || lat != shownLatency) { keyConnected = key; shownLatency = lat; repaint(); }
}
