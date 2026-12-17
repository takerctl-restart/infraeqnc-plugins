#include "PluginEditor.h"

namespace
{
// UTF-8 literal to juce::String (a plain const char* is read as ASCII)
inline juce::String U (const char* s) { return juce::String (juce::CharPointer_UTF8 (s)); }
// The infraeqnc palette: displays are dark windows on the grey face; amber marks the shift and the chosen division
const juce::Colour face    = ix::colour::face;
const juce::Colour well    = ix::colour::display;
const juce::Colour edge    = ix::colour::faceLine;
const juce::Colour textCol = ix::colour::text;
const juce::Colour dimText = ix::colour::dim;
const juce::Colour accent  = ix::colour::lampOn;

const juce::String tipRef      = U (u8"曲の基準にしたい A4 の高さです。440 Hz から離れたぶんだけ、音全体をずらします");
const juce::String tipSteps    = U (u8"選んだ分割数で、何段ずらすかです（12 なら半音の数）");
const juce::String tipFine     = U (u8"セント単位の微調整です");
const juce::String tipDivision = U (u8"よく使う分割数です。1 オクターブを何等分するかを選びます。24 は四分音。切り替えると、今に近い高さの段に置き直します");
const juce::String tipDivisionField = U (u8"1 オクターブを何等分するかです。1〜96 の好きな数にできます。ドラッグで変え、クリックで打ち込めます。切り替えると、今に近い高さの段に置き直します");
const juce::String tipOctave   = U (u8"音程の目盛りです。白い線が半音、色の線が選んだ分割の段。ドラッグで段を選びます。下のバーかホイールで上下 2 オクターブまで動かせます。ダブルクリックで 0 に戻ります");
const juce::String tipFineBar  = U (u8"いちばん近い半音からのずれ（セント）です。ドラッグで微調整、Shift で細かく動きます。ダブルクリックで 0 に戻ります");

juce::RangedAudioParameter& param (FineTuneProcessor& p, const char* id) { return *p.apvts.getParameter (id); }

void setParamValue (juce::RangedAudioParameter& p, float v)
{
    const auto& range = p.getNormalisableRange();
    p.setValueNotifyingHost (p.convertTo0to1 (juce::jlimit (range.start, range.end, v)));
}

void setNow (juce::RangedAudioParameter& p, float v)   // one-shot change wrapped in a gesture
{
    p.beginChangeGesture();
    setParamValue (p, v);
    p.endChangeGesture();
}

juce::String signedCents (double v)
{
    if (std::abs (v) < 0.005) v = 0;
    return (v > 0 ? "+" : v < 0 ? U (u8"−") : "") + juce::String (std::abs (v), 2) + U (u8" ¢");
}

void drawMarker (juce::Graphics& g, float x, float top, float bottom)
{
    g.setColour (accent);
    g.fillRect (x - 1.0f, top, 2.0f, bottom - top);
    juce::Path tri;
    tri.addTriangle (x - 6.0f, top - 1.0f, x + 6.0f, top - 1.0f, x, top + 8.0f);
    g.fillPath (tri);
}
} // namespace

//==============================================================================
FtLookAndFeel::FtLookAndFeel()
{
    setColour (juce::ResizableWindow::backgroundColourId, face);
    setColour (juce::Label::textColourId, dimText);
    setColour (juce::Label::textWhenEditingColourId, textCol);
    setColour (juce::Label::backgroundWhenEditingColourId, well);
    setColour (juce::Label::outlineWhenEditingColourId, edge);
    setColour (juce::TextEditor::backgroundColourId, well);
    setColour (juce::TextEditor::textColourId, textCol);
    setColour (juce::TextEditor::highlightColourId, juce::Colour (0xff5a6070));
    setColour (juce::TextEditor::focusedOutlineColourId, edge);
    setColour (juce::CaretComponent::caretColourId, textCol);
}

//==============================================================================
Segmented::Segmented (juce::RangedAudioParameter& p, std::vector<int> v) : param (p), picks (std::move (v)) {}

int Segmented::getIndex() const
{
    const int now = juce::roundToInt (param.convertFrom0to1 (param.getValue()));
    for (size_t i = 0; i < picks.size(); ++i)
        if (picks[i] == now) return (int) i;
    return -1;
}

void Segmented::refresh()
{
    const int i = getIndex();
    if (i != shown) { shown = i; repaint(); }
}

void Segmented::paint (juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    g.setColour (well);
    g.fillRoundedRectangle (b, ix::corner);
    const int n = (int) picks.size();
    const float w = b.getWidth() / (float) n;
    g.setFont (juce::FontOptions (12.5f, juce::Font::bold));
    for (int i = 0; i < n; ++i)
    {
        auto seg = juce::Rectangle<float> (b.getX() + w * (float) i, b.getY(), w, b.getHeight());
        const bool sel = i == getIndex();
        if (sel)
        {
            g.setColour (accent);
            g.fillRoundedRectangle (seg.reduced (2.0f), ix::corner);
        }
        g.setColour (sel ? well : dimText);
        g.drawText (juce::String (picks[(size_t) i]), seg, juce::Justification::centred);
    }
}

void Segmented::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu()) { if (onRightClick) onRightClick(); return; }
    const int n = (int) picks.size();
    const int i = juce::jlimit (0, n - 1, e.x * n / juce::jmax (1, getWidth()));
    if (i != getIndex() && onPick) onPick (picks[(size_t) i]);
    refresh();
}

//==============================================================================
NumberField::NumberField()
{
    value.setJustificationType (juce::Justification::centredLeft);
    value.setFont (juce::FontOptions (15.0f, juce::Font::bold));
    value.setColour (juce::Label::textColourId, textCol);
    value.setInterceptsMouseClicks (false, true);   // the field handles drags; the editor child still gets clicks
    value.addListener (this);
    addAndMakeVisible (value);
    setMouseCursor (juce::MouseCursor::LeftRightResizeCursor);
}

void NumberField::bind (juce::RangedAudioParameter* p, const juce::String& n, const juce::String& tip, float pixels)
{
    param = p;
    name = n;
    dragPixels = pixels;
    setTooltip (tip);
    refresh();
}

void NumberField::refresh()
{
    if (param == nullptr || value.isBeingEdited()) return;
    const auto t = param->getCurrentValueAsText();
    if (t != value.getText()) value.setText (t, juce::dontSendNotification);
}

void NumberField::resized() { value.setBounds (getLocalBounds().withTrimmedTop (15).reduced (4, 0)); }

void NumberField::paint (juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    g.setColour (well);
    g.fillRoundedRectangle (b, ix::corner);
    g.setColour (dimText);
    g.setFont (juce::FontOptions (11.5f));
    g.drawText (name, b.withTrimmedLeft (8.0f).withHeight (17.0f).translated (0, 2.0f), juce::Justification::centredLeft);
}

void NumberField::mouseDown (const juce::MouseEvent& e)
{
    // With applyValue the right-click types here, so the owner's rule applies to typed values too
    rightClick = e.mods.isPopupMenu();
    if (rightClick) { if (applyValue) startTyping(); else ix::openOnRightClick (*this, param, e); return; }
    if (param == nullptr) return;
    dragStart = param->getValue();
    dragged = false;
    if (onBegin) onBegin();
    param->beginChangeGesture();
}

void NumberField::mouseDrag (const juce::MouseEvent& e)
{
    if (param == nullptr || rightClick) return;
    if (std::abs (e.getDistanceFromDragStartX()) > 2) dragged = true;
    if (! dragged) return;
    const float speed = dragPixels * (e.mods.isShiftDown() ? 4.0f : 1.0f);   // shift = fine
    const float norm = juce::jlimit (0.0f, 1.0f, dragStart + (float) e.getDistanceFromDragStartX() / speed);
    if (applyValue) applyValue (param->convertFrom0to1 (norm));
    else param->setValueNotifyingHost (norm);
    refresh();
}

void NumberField::mouseUp (const juce::MouseEvent& e)
{
    if (param == nullptr || rightClick) return;
    param->endChangeGesture();
    if (! dragged && e.getNumberOfClicks() == 1) value.showEditor();
}

void NumberField::mouseDoubleClick (const juce::MouseEvent&)
{
    if (param == nullptr) return;
    value.hideEditor (true);
    set (param->convertFrom0to1 (param->getDefaultValue()));
    refresh();
}

void NumberField::labelTextChanged (juce::Label*)
{
    if (param == nullptr) return;
    if (auto v = ix::valueFromText (*param, value.getText())) set (*v);
    value.setText ({}, juce::dontSendNotification);
    refresh();
}

void NumberField::set (float v)
{
    if (! applyValue) { setNow (*param, v); return; }
    if (onBegin) onBegin();
    param->beginChangeGesture();
    applyValue (v);
    param->endChangeGesture();
}

//==============================================================================
// A window one octave wide on ±2 octaves of pitch, scrolled with the bar underneath (or the mouse wheel).
// It starts centred on 0 and follows the marker when the shift moves out of view.
OctaveRuler::OctaveRuler (FineTuneProcessor& p) : proc (p)
{
    setTooltip (tipOctave);
    setMouseCursor (juce::MouseCursor::LeftRightResizeCursor);
}

juce::Rectangle<float> OctaveRuler::scale() const
{
    return getLocalBounds().toFloat().reduced (18.0f, 0.0f).withTrimmedTop (14.0f).withTrimmedBottom (24.0f + barH);
}

juce::Rectangle<float> OctaveRuler::bar() const
{
    return getLocalBounds().toFloat().reduced (18.0f, 0.0f).removeFromBottom (barH).withTrimmedBottom (6.0f);
}

juce::Rectangle<float> OctaveRuler::thumb() const
{
    const auto t = bar();
    const float w = t.getWidth() * (float) (span / (rangeHi - rangeLo));
    return t.withWidth (w).withX (t.getX() + (t.getWidth() - w) * (float) ((viewStart - rangeLo) / (rangeHi - rangeLo - span)));
}

void OctaveRuler::scrollTo (double start)
{
    viewStart = juce::jlimit (rangeLo, rangeHi - span, start);
    repaint();
}

void OctaveRuler::follow()
{
    const double total = ft::totalCents (proc.currentParams());
    if (total == lastTotal) return;   // only when the shift itself moved, so a look elsewhere is left alone
    lastTotal = total;
    if (total < viewStart + 25.0 || total > viewStart + span - 25.0)
        scrollTo (total - span * 0.5);
}

void OctaveRuler::paint (juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    g.setColour (well);
    g.fillRoundedRectangle (b, ix::corner);

    const auto s = scale();
    const auto p = proc.currentParams();
    const double total = ft::totalCents (p);
    auto xOf = [&] (double cents) { return s.getX() + (float) ((cents - viewStart) / span) * s.getWidth(); };
    auto signedInt = [] (int v) { return v == 0 ? juce::String ("0") : (v > 0 ? "+" : U (u8"−")) + juce::String (std::abs (v)); };

    // Chosen division: coloured ticks rising from the bottom
    if (p.division != 12)
    {
        g.setColour (accent.withAlpha (0.55f));
        const double stepC = 1200.0 / p.division;
        for (int j = (int) std::ceil (viewStart / stepC); j * stepC <= viewStart + span + 1e-6; ++j)
            g.fillRect (xOf (j * stepC) - 0.75f, s.getBottom() - s.getHeight() * 0.42f, 1.5f, s.getHeight() * 0.42f);
    }

    // 12-TET semitones, numbered from 0; octave lines are stronger and named
    for (int k = (int) std::ceil (viewStart / 100.0); k * 100.0 <= viewStart + span + 1e-6; ++k)
    {
        const float x = xOf (100.0 * k);
        const bool octaveLine = k % 12 == 0;
        g.setColour (octaveLine ? textCol.withAlpha (0.7f) : edge.brighter (0.25f));
        g.fillRect (x - (octaveLine ? 1.0f : 0.5f), s.getY(), octaveLine ? 2.0f : 1.0f, s.getHeight());
        g.setColour (dimText);
        g.setFont (juce::FontOptions (11.5f));
        g.drawText (signedInt (k), juce::Rectangle<float> (x - 15.0f, s.getBottom() + 4.0f, 30.0f, 16.0f), juce::Justification::centred);
        if (octaveLine && k != 0)
        {
            g.setColour (textCol.withAlpha (0.8f));
            g.setFont (juce::FontOptions (11.5f, juce::Font::bold));
            g.drawText (signedInt (k / 12) + " oct", juce::Rectangle<float> (x + 4.0f, s.getY(), 50.0f, 14.0f), juce::Justification::centredLeft);
        }
    }

    // The shift: a marker in view, or an arrow at the edge pointing to where it is
    if (total >= viewStart && total <= viewStart + span)
        drawMarker (g, xOf (total), s.getY() - 6.0f, s.getBottom());
    else
    {
        const bool right = total > viewStart + span;
        const float x = right ? s.getRight() - 2.0f : s.getX() + 2.0f, y = s.getCentreY();
        juce::Path tri;
        tri.addTriangle (x, y, right ? x - 10.0f : x + 10.0f, y - 7.0f, right ? x - 10.0f : x + 10.0f, y + 7.0f);
        g.setColour (accent);
        g.fillPath (tri);
    }

    // Scroll bar: the whole ±2 octaves, the thumb is the part in view, the dot is the shift
    const auto t = bar();
    g.setColour (edge);
    g.fillRoundedRectangle (t, ix::corner);
    g.setColour (dimText.withAlpha (draggingBar ? 0.9f : 0.6f));
    g.fillRoundedRectangle (thumb(), ix::corner);
    g.setColour (accent);
    const float dx = t.getX() + t.getWidth() * (float) ((total - rangeLo) / (rangeHi - rangeLo));
    g.fillRect (dx - 1.0f, t.getY() - 2.0f, 2.0f, t.getHeight() + 4.0f);
}

void OctaveRuler::setFromX (float x)
{
    const auto s = scale();
    const auto p = proc.currentParams();
    const double stepC = 1200.0 / p.division;
    const double refFine = ft::refCents (p.refHz) + p.fineCents;
    const double cents = viewStart + juce::jlimit (0.0, 1.0, (double) (x - s.getX()) / s.getWidth()) * span;
    const int st = juce::jlimit (-2 * p.division, 2 * p.division, (int) std::lround ((cents - refFine) / stepC));
    setParamValue (param (proc, "steps"), (float) st);
    lastTotal = ft::totalCents (proc.currentParams());   // moved by hand: no following
}

void OctaveRuler::mouseDown (const juce::MouseEvent& e)
{
    if (ix::openOnRightClick (*this, &param (proc, "steps"), e)) { ignoreDrag = true; return; }
    ignoreDrag = false;
    const auto t = bar().expanded (0.0f, 6.0f);
    draggingBar = t.contains (e.position);
    if (draggingBar)
    {
        if (! thumb().contains (e.position))   // click on the track: centre the view there
            scrollTo (rangeLo + (double) ((e.position.x - t.getX()) / t.getWidth()) * (rangeHi - rangeLo) - span * 0.5);
        barGrab = viewStart;
        return;
    }
    param (proc, "steps").beginChangeGesture();
    setFromX ((float) e.x);
}

void OctaveRuler::mouseDrag (const juce::MouseEvent& e)
{
    if (ignoreDrag) return;
    if (draggingBar)
        scrollTo (barGrab + (double) e.getDistanceFromDragStartX() / bar().getWidth() * (rangeHi - rangeLo));
    else
        setFromX ((float) e.x);
}

void OctaveRuler::mouseUp (const juce::MouseEvent&)
{
    if (ignoreDrag) return;
    if (draggingBar) { draggingBar = false; repaint(); return; }
    param (proc, "steps").endChangeGesture();
}

void OctaveRuler::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (bar().expanded (0.0f, 6.0f).contains (e.position)) { scrollTo (-span * 0.5); return; }
    setNow (param (proc, "steps"), 0.0f);
}

void OctaveRuler::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w)
{
    const float d = std::abs (w.deltaX) > std::abs (w.deltaY) ? w.deltaX : w.deltaY;
    scrollTo (viewStart - d * 600.0);
}

//==============================================================================
FineRuler::FineRuler (FineTuneProcessor& p) : proc (p)
{
    setTooltip (tipFineBar);
    setMouseCursor (juce::MouseCursor::LeftRightResizeCursor);
}

juce::Rectangle<float> FineRuler::scale() const
{
    return getLocalBounds().toFloat().reduced (18.0f, 0.0f).withTrimmedTop (12.0f).withTrimmedBottom (22.0f);
}

void FineRuler::paint (juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    g.setColour (well);
    g.fillRoundedRectangle (b, ix::corner);

    const auto s = scale();
    auto xOf = [&] (double c) { return s.getCentreX() + (float) (c / 100.0) * s.getWidth(); };
    g.setFont (juce::FontOptions (11.5f));
    for (int c = -50; c <= 50; c += 5)
    {
        const bool zero = c == 0, major = c % 25 == 0;
        const float h = zero ? s.getHeight() : major ? s.getHeight() * 0.6f : c % 10 == 0 ? s.getHeight() * 0.35f : s.getHeight() * 0.2f;
        g.setColour (zero ? dimText : edge.brighter (0.25f));
        g.fillRect (xOf (c) - (zero ? 1.0f : 0.5f), s.getBottom() - h, zero ? 2.0f : 1.0f, h);
        if (major)
        {
            g.setColour (dimText);
            const auto txt = c == 0 ? juce::String ("0") : (c > 0 ? "+" : U (u8"−")) + juce::String (std::abs (c));
            g.drawText (txt, juce::Rectangle<float> (xOf (c) - 18.0f, s.getBottom() + 3.0f, 36.0f, 16.0f), juce::Justification::centred);
        }
    }

    const double total = ft::totalCents (proc.currentParams());
    const double dev = total - std::round (total / 100.0) * 100.0;
    drawMarker (g, xOf (dev), s.getY() - 6.0f, s.getBottom());
}

void FineRuler::mouseDown (const juce::MouseEvent& e)
{
    ignoreDrag = ix::openOnRightClick (*this, &param (proc, "fine"), e);
    if (ignoreDrag) return;
    startFine = (float) proc.currentParams().fineCents;
    param (proc, "fine").beginChangeGesture();
}

void FineRuler::mouseDrag (const juce::MouseEvent& e)
{
    if (ignoreDrag) return;
    const float perPixel = 100.0f / scale().getWidth() * (e.mods.isShiftDown() ? 0.2f : 1.0f);
    setParamValue (param (proc, "fine"), startFine + (float) e.getDistanceFromDragStartX() * perPixel);
}

void FineRuler::mouseUp (const juce::MouseEvent&) { if (! ignoreDrag) param (proc, "fine").endChangeGesture(); }
void FineRuler::mouseDoubleClick (const juce::MouseEvent&) { setNow (param (proc, "fine"), 0.0f); }

//==============================================================================
FineTuneEditor::FineTuneEditor (FineTuneProcessor& p)
    : AudioProcessorEditor (p), proc (p),
      division (param (p, "division"), { ft::commonDivisions.begin(), ft::commonDivisions.end() }),
      octave (p), fine (p)
{
    setLookAndFeel (&lnf);
    refField.bind (&param (p, "ref"), "A4", tipRef, 800.0f);
    stepsField.bind (&param (p, "steps"), "Steps", tipSteps, 1200.0f);
    fineField.bind (&param (p, "fine"), "Fine", tipFine, 400.0f);
    divisionField.bind (&param (p, "division"), "Division", tipDivisionField, 1200.0f);
    divisionField.onBegin = [this] { setAnchor(); };
    divisionField.applyValue = [this] (float v) { setDivision (juce::roundToInt (v)); };
    division.setTooltip (tipDivision);
    division.onPick = [this] (int to)
    {
        setAnchor();
        auto& d = param (proc, "division");
        d.beginChangeGesture();
        setDivision (to);
        d.endChangeGesture();
    };
    division.onRightClick = [this] { divisionField.startTyping(); };
    for (juce::Component* c : { (juce::Component*) &refField, (juce::Component*) &stepsField, (juce::Component*) &fineField,
                                (juce::Component*) &divisionField,
                                (juce::Component*) &division, (juce::Component*) &octave, (juce::Component*) &fine })
        addAndMakeVisible (c);
    addChildComponent (valueEntry);
    setSize (600, 400);
    startTimerHz (30);
}

FineTuneEditor::~FineTuneEditor() { setLookAndFeel (nullptr); }

void FineTuneEditor::setAnchor()
{
    const auto p = proc.currentParams();
    anchor = { p.division, p.steps };
}

void FineTuneEditor::setDivision (int to)
{
    to = juce::jlimit (ft::minDivision, ft::maxDivision, to);
    setParamValue (param (proc, "division"), (float) to);
    // From the anchor, not the last value, so dragging through divisions does not pile up rounding
    const int st = juce::jlimit (-2 * to, 2 * to, (int) std::lround ((double) anchor.steps * to / anchor.division));
    setNow (param (proc, "steps"), (float) st);
}

void FineTuneEditor::tick()
{
    octave.follow();
    refField.refresh();
    stepsField.refresh();
    fineField.refresh();
    divisionField.refresh();
    division.refresh();
    const auto p = proc.currentParams();
    const double total = ft::totalCents (p);
    const auto key = juce::String (p.division) + "/" + juce::String (p.steps);
    if (total != shownTotal || key != shownKey)
    {
        shownTotal = total;
        shownKey = key;
        octave.repaint();
        fine.repaint();
        repaint (readoutArea);
    }
}

void FineTuneEditor::paint (juce::Graphics& g)
{
    g.fillAll (face);
    ix::drawHeader (g, header, "FineTune");
    const double total = ft::totalCents (proc.currentParams());
    auto r = readoutArea.toFloat();
    g.setColour (textCol);
    g.setFont (juce::FontOptions (32.0f, juce::Font::bold));
    g.drawText (signedCents (total), r.removeFromTop (38.0f), juce::Justification::bottomLeft);
    g.setColour (dimText);
    g.setFont (juce::FontOptions (13.5f));
    g.drawText (U (u8"A4 440 Hz → ") + juce::String (440.0 * std::pow (2.0, total / 1200.0), 2) + " Hz", r, juce::Justification::topLeft);

    // Latency note, bottom right
    const double ms = proc.getLatencySamples() * 1000.0 / juce::jmax (1.0, proc.currentSampleRate());
    g.setFont (juce::FontOptions (11.5f));
    g.drawText ("Latency " + juce::String (juce::roundToInt (ms)) + " ms", getLocalBounds().reduced (18, 8).removeFromBottom (14),
                juce::Justification::centredRight);
}

void FineTuneEditor::resized()
{
    auto r = getLocalBounds().reduced (16, 0);
    header = r.removeFromTop (40);
    r.removeFromBottom (14);
    auto top = r.removeFromTop (58);
    fineField.setBounds (top.removeFromRight (104).withSizeKeepingCentre (104, 42));
    top.removeFromRight (8);
    stepsField.setBounds (top.removeFromRight (84).withSizeKeepingCentre (84, 42));
    top.removeFromRight (8);
    refField.setBounds (top.removeFromRight (104).withSizeKeepingCentre (104, 42));
    readoutArea = top;

    r.removeFromTop (8);
    auto divRow = r.removeFromTop (42);
    divisionField.setBounds (divRow.removeFromRight (104));
    divRow.removeFromRight (8);
    division.setBounds (divRow.withSizeKeepingCentre (divRow.getWidth(), 26));
    r.removeFromTop (8);
    octave.setBounds (r.removeFromTop (112 + (int) OctaveRuler::barH));
    r.removeFromTop (8);
    fine.setBounds (r.removeFromTop (64));
}
