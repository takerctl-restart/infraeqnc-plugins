#include "EqView.h"
#include "infraeqnc/Spectrum.h"

namespace {

const juce::Colour kAxisText { 0xff7f8286 };
constexpr double kTopDb = 21.0;      // the plot's top; the gains go to 18
constexpr double kDrawRate = 96000.0; // the curves are drawn as they are at a rate where the top of the range is free
constexpr float kDot = 10.0f, kReach = 15.0f, kBar = 40.0f;
const juce::Colour kAfter { 0xffd9a566 }; // the sound as it goes out

double octaves(double hz) { return std::log(hz / eq::kMinHz) / std::log(eq::kMaxHz / eq::kMinHz); }

} // namespace

juce::Colour placeColour(eq::Place p)
{
    return p == eq::Place::centre ? juce::Colour(0xffe59ab0) : p == eq::Place::sides ? juce::Colour(0xff7dbbe0) : ix::colour::text;
}

EqView::EqView(EqProcessor& p) : proc(p)
{
    setWantsKeyboardFocus(true);
    addAndMakeVisible(hear);
}

float EqView::xOf(double hz) const { return plot().getX() + plot().getWidth() * (float) octaves(hz); }
float EqView::yOf(double db) const { return plot().getCentreY() - (float) (db / kTopDb) * plot().getHeight() * 0.5f; }
double EqView::hzAt(float x) const
{
    return juce::jlimit(eq::kMinHz, eq::kMaxHz, eq::kMinHz * std::pow(eq::kMaxHz / eq::kMinHz, (double) ((x - plot().getX()) / plot().getWidth())));
}
double EqView::dbAt(float y) const
{
    const double v = juce::jlimit(-eq::kMaxGain, eq::kMaxGain, (double) ((plot().getCentreY() - y) / (plot().getHeight() * 0.5f)) * kTopDb);
    return std::abs(v) < 0.15 ? 0.0 : std::round(v * 10.0) / 10.0;
}

juce::Point<float> EqView::pointAt(int i) const
{
    const auto p = proc.points[(size_t) i].get();
    return { xOf(p.hz), yOf(eq::isCut(p.type) ? 0.0 : p.gainDb) };
}

juce::Rectangle<float> EqView::valueBox(int i) const
{
    const auto at = pointAt(i);
    constexpr float w = 142.0f;
    return { juce::jlimit(plot().getX() + 4.0f, plot().getRight() - w - 4.0f, at.x - w * 0.5f), at.y > plot().getY() + 40.0f ? at.y - 33.0f : at.y + 16.0f, w, 17.0f };
}

bool EqView::hasBar() const
{
    const auto p = proc.points[(size_t) selected()].get();
    return p.on && eq::isCut(p.type);
}
// As steep as the line the curve falls towards, which goes through the point
float EqView::barAngle(int order) const
{
    return std::atan2(yOf(-6.0 * order) - yOf(0.0), xOf(2000.0) - xOf(1000.0));
}
juce::Point<float> EqView::barReach() const
{
    const auto p = proc.points[(size_t) selected()].get();
    const float a = barAngle(p.order);
    return { (p.type == eq::Type::lowCut ? -kBar : kBar) * std::cos(a), kBar * std::sin(a) };
}
juce::Point<float> EqView::barEnd() const
{
    const auto to = pointAt(selected()) + barReach();
    return { juce::jlimit(8.0f, (float) getWidth() - 8.0f, to.x), to.y };
}
bool EqView::onBar(juce::Point<float> at) const { return hasBar() && barEnd().getDistanceFrom(at) < 10.0f; }

int EqView::hit(juce::Point<float> at) const
{
    int best = -1;
    float reach = kReach;
    auto look = [&](int i) {
        if (! PointParams::isOn(proc.points[(size_t) i].on)) return;
        if (const float d = pointAt(i).getDistanceFrom(at); d < reach) { reach = d; best = i; }
    };
    look(selected()); // the chosen one lies on top
    for (int i = 0; i < eq::kPoints; ++i) look(i);
    return best;
}

void EqView::set(juce::RangedAudioParameter* p, double value) { p->setValueNotifyingHost(p->convertTo0to1((float) value)); }

void EqView::select(int i)
{
    proc.selected = i;
    placeHear();
    repaint();
    if (onSelect) onSelect();
}

void EqView::turn(int i)
{
    auto* on = proc.points[(size_t) i].on;
    on->beginChangeGesture();
    on->setValueNotifyingHost(PointParams::isOn(on) ? 0.0f : 1.0f);
    on->endChangeGesture();
    select(i);
}

// A number that was never touched first, then one that is off
int EqView::freeSlot() const
{
    int off = -1;
    for (int i = 0; i < eq::kPoints; ++i)
    {
        const auto& p = proc.points[(size_t) i];
        if (PointParams::isOn(p.on)) continue;
        bool fresh = true;
        for (auto* prm : p.all()) fresh = fresh && std::abs(prm->getValue() - prm->getDefaultValue()) < 1e-5f;
        if (fresh) return i;
        if (off < 0) off = i;
    }
    return off;
}

void EqView::addAt(juce::Point<float> at)
{
    const int i = freeSlot();
    if (i < 0) return;
    const auto& p = proc.points[(size_t) i];
    const double hz = hzAt(at.x);
    const auto type = hz < 40.0 ? eq::Type::lowCut : hz < 110.0 ? eq::Type::lowShelf : hz > 16000.0 ? eq::Type::highCut
                    : hz > 9000.0 ? eq::Type::highShelf : eq::Type::bell;
    for (auto* prm : p.all()) prm->beginChangeGesture();
    for (auto* prm : p.all())
        if (prm != p.on) prm->setValueNotifyingHost(prm->getDefaultValue());
    set(p.type, (double) type);
    set(p.hz, hz);
    if (! eq::isCut(type)) set(p.gain, dbAt(at.y));
    if (type != eq::Type::bell) set(p.q, 0.7071);
    p.on->setValueNotifyingHost(1.0f);
    for (auto* prm : p.all()) prm->endChangeGesture();
    select(i);
}

void EqView::mouseDown(const juce::MouseEvent& e)
{
    const bool bar = onBar(e.position);
    const int i = bar ? selected() : hit(e.position);
    if (e.mods.isPopupMenu())
    {
        if (bar) { ix::openOnRightClick(*this, proc.points[(size_t) i].slope, e); return; }
        if (i >= 0) { select(i); ix::openOnRightClick(*this, proc.points[(size_t) i].hz, e); }
        return;
    }
    grabKeyboardFocus();
    if (bar)
    {
        turning = true;
        dragFrom = e.position;
        reachFrom = barReach();
        proc.points[(size_t) i].slope->beginChangeGesture();
        return;
    }
    if (e.getNumberOfClicks() == 2)
    {
        if (i >= 0) { turn(i); return; }
        addAt(e.position);
    }
    else if (i >= 0) select(i);
    dragging = e.getNumberOfClicks() == 2 ? hit(e.position) : i; // a new point can be dragged on at once
    if (dragging < 0) return;
    const auto p = proc.points[(size_t) dragging].get();
    dragFrom = e.position;
    startHz = p.hz;
    startDb = p.gainDb;
    moved = false;
}

void EqView::mouseDrag(const juce::MouseEvent& e)
{
    if (turning)
    {
        const auto to = reachFrom + e.position - dragFrom;
        const float a = std::atan2(juce::jmax(0.0f, to.y), juce::jmax(1.0f, reachFrom.x < 0.0f ? -to.x : to.x));
        int best = 0;
        for (int k = 1; k < (int) eq::kOrders.size(); ++k)
            if (std::abs(barAngle(eq::kOrders[(size_t) k]) - a) < std::abs(barAngle(eq::kOrders[(size_t) best]) - a)) best = k;
        set(proc.points[(size_t) selected()].slope, best);
        repaint();
        return;
    }
    if (dragging < 0 || (! moved && e.position.getDistanceFrom(dragFrom) < 3.0f)) return;
    const auto& p = proc.points[(size_t) dragging];
    if (! moved) { moved = true; p.hz->beginChangeGesture(); p.gain->beginChangeGesture(); }
    const auto by = (e.position - dragFrom) * (e.mods.isShiftDown() ? 0.2f : 1.0f);
    set(p.hz, hzAt(xOf(startHz) + by.x));
    if (! eq::isCut(p.get().type)) set(p.gain, dbAt(yOf(startDb) + by.y));
    placeHear();
    repaint();
}

void EqView::mouseUp(const juce::MouseEvent& e)
{
    if (turning)
    {
        turning = false;
        proc.points[(size_t) selected()].slope->endChangeGesture();
        showBar(onBar(e.position));
    }
    if (dragging >= 0 && moved)
    {
        proc.points[(size_t) dragging].hz->endChangeGesture();
        proc.points[(size_t) dragging].gain->endChangeGesture();
    }
    dragging = -1;
    moved = false;
}

void EqView::mouseMove(const juce::MouseEvent& e)
{
    showBar(onBar(e.position));
    const int i = overBar ? -1 : hit(e.position);
    if (i == hover) return;
    hover = i;
    setMouseCursor(i >= 0 || overBar ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
    repaint();
}
void EqView::mouseExit(const juce::MouseEvent&) { hover = -1; showBar(false); repaint(); }

void EqView::showBar(bool under)
{
    if (under == overBar) return;
    overBar = under;
    setTooltip(under ? juce::String(juce::CharPointer_UTF8(u8"音の消え方の急さです")) : juce::String());
    setMouseCursor(under ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
    repaint();
}

void EqView::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    int i = hit(e.position);
    if (i < 0) i = selected();
    const auto& p = proc.points[(size_t) i];
    if (! PointParams::isOn(p.on) || w.deltaY == 0.0f || dragging >= 0 || turning) return;
    if (i != selected()) select(i);
    const double up = w.deltaY > 0.0f ? 1.0 : -1.0;
    const auto now = p.get();
    auto* prm = eq::isCut(now.type) ? p.slope : p.q;
    prm->beginChangeGesture();
    if (eq::isCut(now.type)) set(prm, juce::jlimit(0.0, (double) eq::kOrders.size() - 1.0, prm->convertFrom0to1(prm->getValue()) + up));
    else set(prm, juce::jlimit(eq::kMinQ, eq::kMaxQ, now.q * std::pow(2.0, up * 0.15)));
    prm->endChangeGesture();
}

bool EqView::keyPressed(const juce::KeyPress& k)
{
    const int i = selected();
    const auto& p = proc.points[(size_t) i];
    if (! PointParams::isOn(p.on)) return false;
    if (k == juce::KeyPress::deleteKey || k == juce::KeyPress::backspaceKey) { turn(i); return true; }
    const auto now = p.get();
    const double fine = k.getModifiers().isShiftDown() ? 0.2 : 1.0;
    const int code = k.getKeyCode();
    auto change = [&](juce::RangedAudioParameter* prm, double v) { prm->beginChangeGesture(); set(prm, v); prm->endChangeGesture(); placeHear(); repaint(); return true; };
    if (code == juce::KeyPress::leftKey || code == juce::KeyPress::rightKey)
        return change(p.hz, juce::jlimit(eq::kMinHz, eq::kMaxHz, now.hz * std::pow(2.0, (code == juce::KeyPress::leftKey ? -fine : fine) / 12.0)));
    if ((code == juce::KeyPress::upKey || code == juce::KeyPress::downKey) && ! eq::isCut(now.type))
        return change(p.gain, juce::jlimit(-eq::kMaxGain, eq::kMaxGain, now.gainDb + (code == juce::KeyPress::upKey ? 0.5 : -0.5) * fine));
    return false;
}

// ---- hearing one part

void EqView::Hear::mouseDown(const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu()) return;
    point = view.selected();
    from = view.proc.points[(size_t) point].get().hz;
    at = e.getEventRelativeTo(&view).position.x;
    view.proc.points[(size_t) point].hz->beginChangeGesture();
    view.proc.listen = point;
    repaint();
}
void EqView::Hear::mouseDrag(const juce::MouseEvent& e)
{
    if (point < 0) return;
    const float by = (e.getEventRelativeTo(&view).position.x - at) * (e.mods.isShiftDown() ? 0.2f : 1.0f);
    view.set(view.proc.points[(size_t) point].hz, view.hzAt(view.xOf(from) + by));
    view.repaint();
}
void EqView::Hear::mouseUp(const juce::MouseEvent&)
{
    if (point < 0) return;
    view.proc.points[(size_t) point].hz->endChangeGesture();
    view.proc.listen = -1;
    point = -1;
    view.placeHear();
    repaint();
}
void EqView::Hear::paint(juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat().reduced(0.5f);
    const bool held = point >= 0;
    g.setColour(held ? ix::colour::text : isMouseOver() ? ix::colour::knobRim : ix::colour::button);
    g.fillRoundedRectangle(r, ix::corner);
    g.setColour(ix::colour::buttonRim);
    g.drawRoundedRectangle(r, ix::corner, 1.0f);
    juce::Path p; // headphones
    p.startNewSubPath(2.5f, 10.0f);
    p.lineTo(2.5f, 8.0f);
    p.addCentredArc(8.0f, 8.0f, 5.5f, 5.5f, 0.0f, -juce::MathConstants<float>::halfPi, juce::MathConstants<float>::halfPi);
    p.lineTo(13.5f, 10.0f);
    p.addRoundedRectangle(2.5f, 9.5f, 2.5f, 4.0f, 0.8f);
    p.addRoundedRectangle(11.0f, 9.5f, 2.5f, 4.0f, 0.8f);
    p.applyTransform(juce::AffineTransform::translation(r.getCentreX() - 8.0f, r.getCentreY() - 8.0f));
    g.setColour(held ? ix::colour::display : ix::colour::text);
    g.strokePath(p, juce::PathStrokeType(1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void EqView::placeHear()
{
    const int i = selected();
    hear.setVisible(PointParams::isOn(proc.points[(size_t) i].on));
    const auto at = pointAt(i);
    const auto type = proc.points[(size_t) i].get().type;
    const bool edge = at.x > plot().getRight() - 50.0f, onLeft = edge || type == eq::Type::highCut; // clear of the bar
    const float y = edge && type == eq::Type::lowCut ? valueBox(i).getY() - 27.0f : at.y - 12.0f;
    hear.setBounds(juce::jmax(1, juce::roundToInt(at.x) + (onLeft ? -42 : 16)), juce::roundToInt(juce::jlimit(4.0f, (float) getHeight() - 30.0f, y)), 26, 24);
}
void EqView::resized() { placeHear(); }

// ---- the picture

double EqView::curveGain(int i) const
{
    const auto p = proc.points[(size_t) i].get();
    return p.follows() ? (double) shownGain[(size_t) i] : p.gainDb;
}

void EqView::updateSpectrum(const ix::ScopeBuffer& sound, std::vector<float>& spectrum)
{
    sound.read(left, right, kFftSize);
    // Both sides in one transform, added as powers: a sum of the samples would lose what is only on the sides
    std::vector<std::complex<float>> a((size_t) kFftSize);
    for (int i = 0; i < kFftSize; ++i)
    {
        const float w = 0.5f - 0.5f * std::cos(juce::MathConstants<float>::twoPi * (float) i / (float) kFftSize);
        a[(size_t) i] = { left[(size_t) i] * w, right[(size_t) i] * w };
    }
    ix::fft(a);
    auto db = [&](int k) {
        const float power = (std::norm(a[(size_t) k]) + std::norm(a[(size_t) ((kFftSize - k) % kFftSize)])) * 0.25f;
        return 10.0f * std::log10(power * 16.0f / ((float) kFftSize * (float) kFftSize) + 1e-16f);
    };
    if (spectrum.size() != (size_t) kColumns) spectrum.assign((size_t) kColumns, -160.0f);
    const double fs = proc.getSampleRate() > 0.0 ? proc.getSampleRate() : 48000.0, bin = fs / kFftSize;
    for (int c = 0; c < kColumns; ++c)
    {
        const double lo = eq::kMinHz * std::pow(1000.0, c / (double) kColumns) / bin, hi = eq::kMinHz * std::pow(1000.0, (c + 1) / (double) kColumns) / bin;
        float v = -160.0f;
        if (hi < kFftSize / 2 - 1)
        {
            if (hi - lo < 1.0)
            {
                const double at = (lo + hi) * 0.5;
                const int k = (int) at;
                const float x = db(k), y = db(k + 1);
                v = x + (y - x) * (float) (at - k);
            }
            else
                for (int k = (int) std::ceil(lo); k <= (int) hi; ++k) v = juce::jmax(v, db(k));
            v += 3.0f * (float) std::log2(lo * bin / 1000.0 + 1e-9); // music falls by about 3 dB an octave: tilted level
        }
        spectrum[(size_t) c] = juce::jmax(v, spectrum[(size_t) c] - 1.5f, -160.0f);
    }
}

juce::Path EqView::spectrumPath(const std::vector<float>& spectrum) const
{
    const auto r = plot();
    juce::Path p;
    for (int c = 0; c < kColumns; ++c) // silence lies out of sight below
    {
        const juce::Point<float> at(r.getX() + r.getWidth() * ((float) c + 0.5f) / (float) kColumns,
                                    r.getBottom() - juce::jlimit(-0.02f, 1.0f, (spectrum[(size_t) c] + 96.0f) / 84.0f) * r.getHeight());
        c == 0 ? p.startNewSubPath(at) : p.lineTo(at);
    }
    return p;
}

void EqView::advance()
{
    updateSpectrum(proc.before, before);
    updateSpectrum(proc.after, after);
    for (size_t i = 0; i < shownGain.size(); ++i) shownGain[i] = proc.gainNow[i].load(std::memory_order_relaxed);
    if (! hear.isMouseButtonDown()) placeHear(); // the button stays under the pointer while it is held
    repaint();
}

void EqView::addResponse(std::vector<double>& to, const eq::Point& p, double gainDb) const
{
    std::array<eq::Coeffs, eq::kMaxSections> c;
    const int n = eq::design(p, gainDb, kDrawRate, c);
    for (size_t i = 0; i < to.size(); ++i)
    {
        const double hz = eq::kMinHz * std::pow(1000.0, (double) i / (double) (to.size() - 1));
        for (int k = 0; k < n; ++k) to[i] += eq::magnitudeDb(c[(size_t) k], hz, kDrawRate);
    }
}

void EqView::paint(juce::Graphics& g)
{
    using namespace ix::colour;
    const auto r = plot();
    g.setColour(display);
    g.fillRoundedRectangle(getLocalBounds().toFloat(), ix::corner);

    // Scales
    g.setFont(juce::FontOptions(11.0f));
    for (int decade = 10; decade <= 10000; decade *= 10)
        for (int m = 1; m <= 9; ++m)
        {
            const int hz = decade * m;
            if (hz < 20 || hz > 20000) continue;
            const bool main = m == 1 || m == 2 || m == 5;
            g.setColour(main ? grid : juce::Colour(0xff1d1e21));
            g.fillRect(juce::Rectangle<float>(std::round(xOf(hz)), r.getY(), 1.0f, r.getHeight()));
            if (! main || hz <= 20) continue;
            g.setColour(kAxisText);
            g.drawText(hz < 1000 ? juce::String(hz) : juce::String(hz / 1000) + "k",
                       juce::Rectangle<float>(juce::jmin(xOf(hz), r.getRight() - 4.0f) - 20.0f, r.getBottom() + 6.0f, 40.0f, 16.0f), juce::Justification::centred);
        }
    for (int db = -18; db <= 18; db += 6)
    {
        g.setColour(db == 0 ? knobRim : grid);
        g.fillRect(juce::Rectangle<float>(r.getX(), std::round(yOf(db)), r.getWidth(), 1.0f));
        g.setColour(kAxisText);
        g.drawText(db > 0 ? "+" + juce::String(db) : juce::String(db), juce::Rectangle<float>(0.0f, yOf(db) - 8.0f, r.getX() - 8.0f, 16.0f), juce::Justification::centredRight);
    }

    g.saveState();
    g.reduceClipRegion(r.toNearestInt());
    if (! before.empty()) // the sound as it comes in, filled, and as it goes out, a thin line
    {
        auto p = spectrumPath(before);
        p.lineTo(r.getRight(), r.getBottom() + 10.0f);
        p.lineTo(r.getX(), r.getBottom() + 10.0f);
        p.closeSubPath();
        g.setColour(juce::Colours::white.withAlpha(0.09f));
        g.fillPath(p);
        g.setColour(kAfter.withAlpha(0.6f));
        g.strokePath(spectrumPath(after), juce::PathStrokeType(1.0f));
    }

    // One curve for the centre and one for the sides, as they are now, and where they go when the sound is loud
    constexpr size_t columns = 408;
    std::vector<double> now[2], full[2], chosen(columns, 0.0);
    bool follows[2] {}, split = false;
    for (int k = 0; k < 2; ++k) { now[k].assign(columns, 0.0); full[k].assign(columns, 0.0); }
    for (int i = 0; i < eq::kPoints; ++i)
    {
        const auto p = proc.points[(size_t) i].get();
        if (! p.on) continue;
        split = split || p.place != eq::Place::all;
        std::vector<double> a(columns, 0.0), b;
        addResponse(a, p, curveGain(i));
        if (p.follows()) { b.assign(columns, 0.0); addResponse(b, p, p.gainDb); }
        const auto& goal = p.follows() ? b : a;
        for (int k = 0; k < 2; ++k)
        {
            if (p.place == (k == 0 ? eq::Place::sides : eq::Place::centre)) continue;
            for (size_t c = 0; c < columns; ++c) { now[k][c] += a[c]; full[k][c] += goal[c]; }
            follows[k] = follows[k] || p.follows();
        }
        if (i == selected()) chosen = goal;
    }
    auto pathOf = [&](const std::vector<double>& v) {
        juce::Path p;
        for (size_t c = 0; c < columns; ++c)
        {
            const juce::Point<float> at(r.getX() + r.getWidth() * (float) c / (float) (columns - 1), yOf(juce::jlimit(-60.0, 60.0, v[c])));
            c == 0 ? p.startNewSubPath(at) : p.lineTo(at);
        }
        return p;
    };
    const auto sel = proc.points[(size_t) selected()].get();
    if (sel.on)
    {
        auto p = pathOf(chosen);
        p.lineTo(r.getRight(), yOf(0));
        p.lineTo(r.getX(), yOf(0));
        p.closeSubPath();
        g.setColour(placeColour(sel.place).withAlpha(0.12f));
        g.fillPath(p);
    }
    for (int k = 1; k >= 0; --k) // the sides first, the centre over them
    {
        if (k == 1 && ! split) continue;
        const auto colour = ! split ? text : placeColour(k == 0 ? eq::Place::centre : eq::Place::sides);
        if (follows[k])
        {
            const float dots[] = { 1.5f, 4.0f };
            juce::Path dotted;
            juce::PathStrokeType(1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded).createDashedStroke(dotted, pathOf(full[k]), dots, 2);
            g.setColour(colour.withAlpha(0.7f));
            g.fillPath(dotted);
        }
        g.setColour(colour);
        g.strokePath(pathOf(now[k]), juce::PathStrokeType(2.2f, juce::PathStrokeType::curved));
    }
    if (split) // where both are the same, one white line
    {
        juce::Path both;
        bool open = false;
        for (size_t c = 0; c < columns; ++c)
        {
            const bool same = std::abs(now[0][c] - now[1][c]) < 0.12;
            const juce::Point<float> at(r.getX() + r.getWidth() * (float) c / (float) (columns - 1), yOf(juce::jlimit(-60.0, 60.0, now[0][c])));
            if (same) open ? both.lineTo(at) : both.startNewSubPath(at);
            open = same;
        }
        g.setColour(text);
        g.strokePath(both, juce::PathStrokeType(2.4f, juce::PathStrokeType::curved));
    }
    g.restoreState();

    if (split)
    {
        g.setFont(juce::FontOptions(12.5f, juce::Font::bold));
        g.setColour(placeColour(eq::Place::centre));
        g.drawText("Center", juce::Rectangle<float>(r.getX() + 10.0f, r.getY() + 6.0f, 54.0f, 16.0f), juce::Justification::centredLeft);
        g.setColour(placeColour(eq::Place::sides));
        g.drawText("Sides", juce::Rectangle<float>(r.getX() + 66.0f, r.getY() + 6.0f, 50.0f, 16.0f), juce::Justification::centredLeft);
    }

    bool any = false;
    auto drawPoint = [&](int i) {
        const auto p = proc.points[(size_t) i].get();
        if (! p.on) return;
        any = true;
        const auto at = pointAt(i);
        const bool me = i == selected();
        if (me && hasBar())
        {
            const auto end = barEnd();
            g.setColour(placeColour(p.place).withAlpha(turning || overBar ? 1.0f : 0.75f));
            g.drawLine({ at, end }, 2.0f);
            g.fillEllipse(juce::Rectangle<float>(10.0f, 10.0f).withCentre(end));
            g.setColour(display);
            g.fillEllipse(juce::Rectangle<float>(4.5f, 4.5f).withCentre(end));
        }
        const float d = i == hover ? kDot + 1.5f : kDot;
        const auto dot = juce::Rectangle<float>(2.0f * d, 2.0f * d).withCentre(at);
        g.setColour(me ? placeColour(p.place) : display);
        g.fillEllipse(dot);
        g.setColour(placeColour(p.place));
        g.drawEllipse(dot, 2.0f);
        g.setColour(me ? display : placeColour(p.place));
        g.setFont(juce::FontOptions(12.0f, juce::Font::bold));
        g.drawText(juce::String(i + 1), dot, juce::Justification::centred);
        if (! me) return;
        const auto box = valueBox(i);
        g.setColour(display.withAlpha(0.75f));
        g.fillRect(box);
        g.setColour(text);
        g.setFont(juce::FontOptions(12.5f));
        const auto& prm = proc.points[(size_t) i];
        g.drawText(prm.hz->getCurrentValueAsText() + "   " + (eq::isCut(p.type) ? prm.slope : prm.gain)->getCurrentValueAsText(), box, juce::Justification::centred);
    };
    for (int i = 0; i < eq::kPoints; ++i)
        if (i != selected()) drawPoint(i);
    drawPoint(selected());
    if (! any)
    {
        g.setColour(dim);
        g.setFont(juce::FontOptions(14.0f));
        g.drawText("Double-click to add a point", r.withHeight(r.getHeight() * 0.8f), juce::Justification::centred);
    }
}
