#include "DelayView.h"
#include "infraeqnc/ValueEntry.h"

namespace {

inline juce::String U(const char* s) { return juce::String(juce::CharPointer_UTF8(s)); }

const juce::Colour kAxisText { 0xff7f8286 };
constexpr double kOctaves = 9.965784284662087; // 20 Hz to 20 kHz
constexpr double kBeatSpans[] = { 0.25, 0.5, 1, 2, 4, 8, 16, 32, 64 };
constexpr double kSecondSpans[] = { 0.01, 0.02, 0.05, 0.1, 0.2, 0.5, 1, 2, 5, 10, 20, 40 };

void setParam(juce::RangedAudioParameter* p, double v)
{
    const auto& range = p->getNormalisableRange();
    p->setValueNotifyingHost(p->convertTo0to1(range.snapToLegalValue((float) juce::jlimit((double) range.start, (double) range.end, v))));
}

void backToDefault(juce::RangedAudioParameter* p)
{
    p->beginChangeGesture();
    p->setValueNotifyingHost(p->getDefaultValue());
    p->endChangeGesture();
}

} // namespace

DelayView::DelayView(DelayProcessor& p) : proc(p)
{
    updateShape();
    startTimerHz(60);
}

juce::Rectangle<float> DelayView::plot() const
{
    return getLocalBounds().toFloat().withTrimmedLeft(40).withTrimmedRight(34).withTrimmedTop(30).withTrimmedBottom(52);
}

float DelayView::yOf(const Repeat& r) const
{
    const float h = half() * (float) juce::jmin(1.0, r.level);
    return plot().getCentreY() + (r.side == 0 ? -2.0f - h : 2.0f + h);
}

// ---------------------------------------------------------------- the settings as repeats

void DelayView::updateShape()
{
    bpm = proc.bpm.load();
    shown = proc.params(bpm);
    sync = on(ParamId::sync);

    // The scale rests while a point is held, or the point would run away from under the pointer
    if (span <= 0.0)
        span = wantedSpan();

    repeats.clear();
    const bool ping = shown.routing == delay::Routing::pingPong;
    for (int side = 0; side < (ping ? 1 : 2); ++side)
    {
        double at = 0.0, level = 1.0;
        for (int n = 0; n < 400; ++n, level *= shown.feedback)
        {
            const int s = ping ? (n + (shown.rightFirst ? 1 : 0)) % 2 : side;
            at += s == 0 ? shown.timeL : shown.timeR;
            if (n > 0 && (at > juce::jmax(span, wantedSpan()) || level < 0.004))
                break;
            repeats.push_back({ at, s, n, level });
        }
    }
}

double DelayView::wantedSpan() const
{
    const bool ping = shown.routing == delay::Routing::pingPong;
    const double least = ping ? 3.0 * (shown.timeL + shown.timeR) : 5.0 * juce::jmax(shown.timeL, shown.timeR);
    if (sync)
    {
        for (double beats : kBeatSpans)
            if (beats * 60.0 / bpm >= least * 0.999)
                return beats * 60.0 / bpm;
        return std::end(kBeatSpans)[-1] * 60.0 / bpm;
    }
    for (double s : kSecondSpans)
        if (s >= least * 0.999)
            return s;
    return std::end(kSecondSpans)[-1];
}

void DelayView::timerCallback()
{
    const double now = juce::Time::getMillisecondCounterHiRes() * 0.001;
    const double dt = lastTick > 0.0 ? juce::jlimit(0.0, 0.1, now - lastTick) : 0.0;
    lastTick = now;
    advance(dt);
}

void DelayView::advance(double dt)
{
    updateShape();
    if (grab != Item::TimeL && grab != Item::TimeR)
    {
        const double wanted = wantedSpan();
        span = std::abs(std::log(wanted / span)) < 0.002 ? wanted : span * std::pow(wanted / span, 1.0 - std::exp(-dt / 0.07));
        gridSpan = sync ? wanted * bpm / 60.0 : wanted;
    }
    repaint();
}

float DelayView::glow(const Repeat& r) const
{
    // What sounds in a repeat now went in that long ago; ping-pong takes both sides in on one
    const int age = juce::roundToInt(r.at * LevelHistory::perSecond);
    float level = proc.levels.peak(r.side, age - 2, age + 2);
    if (shown.routing == delay::Routing::pingPong)
        level = juce::jmax(level, proc.levels.peak(1 - r.side, age - 2, age + 2));
    return juce::jlimit(0.0f, 1.0f, (juce::Decibels::gainToDecibels(level, -100.0f) + 46.0f) / 40.0f);
}

// ---------------------------------------------------------------- painting

void DelayView::paint(juce::Graphics& g)
{
    g.setColour(ix::colour::display);
    g.fillRoundedRectangle(getLocalBounds().toFloat(), ix::corner);
    drawGrid(g);
    drawRepeats(g);
    drawPoints(g);
}

void DelayView::drawGrid(juce::Graphics& g) const
{
    const auto r = plot();
    const double lead = gridSpan / std::pow(10.0, std::floor(std::log10(gridSpan) + 1.0e-9));
    const int mains = sync || std::abs(lead - 2.0) < 0.01 ? 4 : 5;
    const double unit = sync ? 60.0 / bpm : 1.0, step = gridSpan / mains;
    g.setFont(juce::FontOptions(11.5f));
    for (int i = 0; i < 1000; ++i)
    {
        const double value = step * i / 4.0;
        const float x = xOf(value * unit);
        if (x > r.getRight() + 0.5f)
            break;
        const bool main = i % 4 == 0;
        g.setColour(juce::Colours::white.withAlpha(main ? 0.13f : 0.05f));
        g.fillRect(x - 0.5f, r.getY(), 1.0f, r.getHeight());
        if (! main)
            continue;
        // As many digits as the steps need: 0.25 beat, 1.5 beats, 20 ms, 0.5 s
        const bool millis = ! sync && gridSpan < 0.99;
        const double shownValue = millis ? value * 1000.0 : value;
        juce::String t(shownValue, 4);
        t = t.trimCharactersAtEnd("0").trimCharactersAtEnd(".");
        if (i > 0 || ! sync)
            t << (sync ? (value > 1.0 ? " beats" : " beat") : millis ? " ms" : " s");
        g.setColour(kAxisText);
        g.drawText(i == 0 ? "0" : t, juce::Rectangle<float>(80.0f, 16.0f).withCentre({ x, r.getBottom() + 26.0f }), juce::Justification::centred, false);
    }
    g.setColour(ix::colour::dim);
    g.setFont(juce::FontOptions(14.0f, juce::Font::bold));
    g.drawText("L", juce::Rectangle<float>(20.0f, 20.0f).withCentre({ r.getX() - 16.0f, r.getY() + r.getHeight() * 0.25f }), juce::Justification::centred);
    g.drawText("R", juce::Rectangle<float>(20.0f, 20.0f).withCentre({ r.getX() - 16.0f, r.getY() + r.getHeight() * 0.75f }), juce::Justification::centred);
}

void DelayView::drawRepeats(juce::Graphics& g) const
{
    const auto r = plot();
    const auto ink = ix::colour::text;
    const float middle = r.getCentreY();
    {
        juce::Graphics::ScopedSaveState clip(g);
        g.reduceClipRegion(r.toNearestInt().expanded(0, 12));
        juce::Path fall[2];
        bool begun[2] {}; // Path::isEmpty stays true until there is a line
        const float spacing = r.getWidth() * (float) (juce::jmin(shown.timeL, shown.timeR) / span);
        const float body = juce::jlimit(1.5f, 9.0f, spacing * 0.5f);
        for (const auto& rep : repeats)
        {
            const float x = xOf(rep.at), y = yOf(rep), at = glow(rep);
            if (x > r.getRight() + 40.0f)
                continue;
            const float top = juce::jmin(y, rep.side == 0 ? middle - 2.0f : middle + 2.0f);
            const float height = std::abs(y - middle) - 2.0f;
            const auto box = juce::Rectangle<float>(x - body * 0.5f, top, body, height);
            const float outer = y, inner = rep.side == 0 ? middle : middle + 2.0f;
            g.setGradientFill(juce::ColourGradient(ink.withAlpha(0.16f + 0.72f * at), x, outer, ink.withAlpha(0.16f + 0.22f * at), x, inner, false));
            g.fillRect(box);
            // Smear blurs a repeat into its neighbours, more with every pass
            const float blur = juce::jmin(spacing * 0.7f, (float) shown.smear * (6.0f + 5.0f * (float) rep.count));
            if (blur > 0.5f)
                for (float way : { -1.0f, 1.0f })
                {
                    const float edge = x + way * body * 0.5f;
                    g.setGradientFill(juce::ColourGradient(ink.withAlpha(0.16f + 0.47f * at), edge, 0, ink.withAlpha(0.0f), edge + way * blur, 0, false));
                    g.fillRect(juce::Rectangle<float>::leftTopRightBottom(juce::jmin(edge, edge + way * blur), top, juce::jmax(edge, edge + way * blur), top + height));
                }
            auto& path = fall[rep.side];
            begun[rep.side] ? path.lineTo(x, y) : path.startNewSubPath(x, y);
            begun[rep.side] = true;
        }
        g.setColour(ink.withAlpha(0.7f));
        for (const auto& path : fall)
        {
            if (path.isEmpty())
                continue;
            juce::Path dotted;
            const float dashes[] = { 1.5f, 4.0f };
            juce::PathStrokeType(1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded).createDashedStroke(dotted, path, dashes, 2);
            g.fillPath(dotted);
        }
    }
    g.setColour(juce::Colour(0xffa5a7ab));
    g.fillRect(r.getX(), middle - 0.5f, r.getWidth(), 1.0f);
    // What goes in now
    for (int side = 0; side < 2; ++side)
    {
        const float in = juce::jlimit(0.0f, 1.0f, (juce::Decibels::gainToDecibels(proc.levels.peak(side, 0, 3), -100.0f) + 46.0f) / 40.0f);
        g.setColour(ink.withAlpha(0.45f + 0.55f * in));
        g.fillRect(r.getX() - 2.0f, side == 0 ? middle - half() : middle, 4.0f, half());
    }
}

void DelayView::drawPoints(juce::Graphics& g) const
{
    const auto r = plot();
    for (Item i : { Item::Feedback, Item::TimeR, Item::TimeL })
    {
        if (! shows(i))
            continue;
        const auto rep = repeatOf(i);
        const auto at = pointOf(i);
        const bool main = i != Item::Feedback, hot = hover == i || grab == i;
        const float radius = (main ? 8.0f : 6.0f) + (hot ? 1.0f : 0.0f);
        const auto dot = juce::Rectangle<float>(2 * radius, 2 * radius).withCentre(at);
        g.setColour(hot ? ix::colour::text : ix::colour::display);
        g.fillEllipse(dot);
        g.setColour(ix::colour::text);
        g.drawEllipse(dot, 2.2f);

        const auto name = i == Item::Feedback ? "Feedback  " : i == Item::TimeR ? "Time R  " : on(ParamId::link) ? "Time  " : "Time L  ";
        g.setFont(main ? juce::FontOptions(15.0f, juce::Font::bold) : juce::FontOptions(12.5f));
        // Outside the line of falling levels; Feedback moves inside where Time's words are
        const bool outside = main || rep.level < 0.85;
        const float away = (rep.side == 0) == outside ? -11.0f : 12.0f;
        const bool toLeft = at.x > r.getRight() - 130.0f;
        g.drawText(name + paramFor(i)->getCurrentValueAsText(),
                   juce::Rectangle<float>(toLeft ? at.x - 213.0f : at.x + 13.0f, at.y + away - 10.0f, 200.0f, 20.0f),
                   toLeft ? juce::Justification::centredRight : juce::Justification::centredLeft, false);
    }
}

// ---------------------------------------------------------------- moving things

juce::RangedAudioParameter* DelayView::paramFor(Item i) const
{
    switch (i)
    {
        case Item::TimeL:    return proc.state.getParameter(sync ? ParamId::noteL : ParamId::timeL);
        case Item::TimeR:    return proc.state.getParameter(sync ? ParamId::noteR : ParamId::timeR);
        case Item::Feedback: return proc.state.getParameter(ParamId::feedback);
        case Item::None:     break;
    }
    return nullptr;
}

bool DelayView::shows(Item i) const { return i != Item::None && (i != Item::TimeR || ! on(ParamId::link)); }

DelayView::Repeat DelayView::repeatOf(Item i) const
{
    const bool ping = shown.routing == delay::Routing::pingPong;
    const double l = shown.timeL, r = shown.timeR, fb = shown.feedback;
    if (! ping)
        return i == Item::TimeL ? Repeat { l, 0, 0, 1.0 } : i == Item::TimeR ? Repeat { r, 1, 0, 1.0 } : Repeat { 2.0 * l, 0, 1, fb }; // the left side's second
    const int lead = shown.rightFirst ? 1 : 0;
    if (i == Item::Feedback)
        return { l + r + (lead == 1 ? r : l), lead, 2, fb * fb }; // the first side's second
    // Linked there is one point for both times, on the first repeat
    const int side = on(ParamId::link) ? lead : i == Item::TimeR ? 1 : 0;
    return side == lead ? Repeat { lead == 1 ? r : l, side, 0, 1.0 } : Repeat { l + r, side, 1, fb };
}

juce::Point<float> DelayView::pointOf(Item i) const
{
    const auto rep = repeatOf(i);
    return { juce::jmin(xOf(rep.at), plot().getRight()), yOf(rep) };
}

DelayView::Item DelayView::hitTest(juce::Point<float> p) const
{
    Item best = Item::None;
    float nearest = 14.0f;
    for (Item i : { Item::TimeL, Item::TimeR, Item::Feedback })
        if (const float d = pointOf(i).getDistanceFrom(p); shows(i) && d < nearest)
        {
            nearest = d;
            best = i;
        }
    return best;
}

juce::String DelayView::getTooltip()
{
    switch (hover)
    {
        case Item::TimeL:    return on(ParamId::link) ? U(u8"音が出てから、最初に繰り返すまでの時間です") : U(u8"左側で繰り返すまでの時間です");
        case Item::TimeR:    return U(u8"右側で繰り返すまでの時間です。左とずらすと、左右に広がります");
        case Item::Feedback: return U(u8"次の繰り返しに残る音の大きさです。100 % を超えると、膨らみ続けます");
        case Item::None:     break;
    }
    return U(u8"繰り返す音を時間の順に並べた図です。上が左、下が右で、鳴っているものほど明るくなります");
}

void DelayView::mouseMove(const juce::MouseEvent& e)
{
    const auto h = hitTest(e.position);
    if (h == hover)
        return;
    hover = h;
    using C = juce::MouseCursor;
    setMouseCursor(h == Item::None ? C::NormalCursor : h == Item::Feedback ? C::UpDownResizeCursor : C::LeftRightResizeCursor);
    repaint();
}

void DelayView::mouseExit(const juce::MouseEvent&)
{
    if (grab == Item::None)
        hover = Item::None;
    repaint();
}

void DelayView::mouseDown(const juce::MouseEvent& e)
{
    updateShape();
    const auto hit = hitTest(e.position);
    if (e.mods.isPopupMenu())
    {
        ix::openOnRightClick(*this, hit == Item::None ? nullptr : paramFor(hit), e);
        return;
    }
    grab = hit;
    downAt = e.position;
    downSeconds = grab == Item::TimeR ? shown.timeR : shown.timeL;
    downLevel = repeatOf(Item::Feedback).level;
    held = paramFor(grab);
    if (held != nullptr)
        held->beginChangeGesture();
    repaint();
}

void DelayView::mouseDrag(const juce::MouseEvent& e)
{
    if (held == nullptr || held != paramFor(grab)) // Sync may be switched by the host meanwhile
        return;
    if (grab == Item::Feedback)
    {
        const float outwards = (downAt.y - e.position.y) * (repeatOf(grab).side == 0 ? 1.0f : -1.0f);
        const double level = juce::jmax(0.0, downLevel + outwards / half());
        setParam(held, shown.routing == delay::Routing::pingPong ? std::sqrt(level) : level); // there it is two passes on
    }
    else
    {
        const double seconds = juce::jmax(0.001, downSeconds + span * (e.position.x - downAt.x) / plot().getWidth());
        if (sync)
        {
            int best = 0;
            for (int n = 1; n < (int) std::size(kNotes); ++n)
                if (std::abs(delay::noteSeconds(n, bpm) - seconds) < std::abs(delay::noteSeconds(best, bpm) - seconds) - 1.0e-9)
                    best = n;
            setParam(held, best);
        }
        else
            setParam(held, seconds * 1000.0);
    }
    updateShape();
    repaint();
}

void DelayView::mouseUp(const juce::MouseEvent& e)
{
    if (held != nullptr)
        held->endChangeGesture();
    held = nullptr;
    grab = Item::None;
    hover = hitTest(e.position);
    repaint();
}

void DelayView::mouseDoubleClick(const juce::MouseEvent& e)
{
    if (const auto hit = hitTest(e.position); hit != Item::None && ! e.mods.isPopupMenu())
        backToDefault(paramFor(hit));
}

// ---------------------------------------------------------------- the range

RangeBar::RangeBar(DelayProcessor& p) : proc(p)
{
    setTooltip(U(u8"繰り返しに残す音の範囲です。狭めるほど、繰り返すたびに音が細くなって奥へ下がります"));
    startTimerHz(30);
}

float RangeBar::xOf(double hz) const
{
    return bar().getX() + bar().getWidth() * (float) (std::log2(juce::jlimit(20.0, 20000.0, hz) / 20.0) / kOctaves);
}

void RangeBar::timerCallback()
{
    if (low() != shownLow || high() != shownHigh)
        repaint();
}

void RangeBar::paint(juce::Graphics& g)
{
    shownLow = low();
    shownHigh = high();
    const auto b = bar();
    g.setColour(ix::colour::dim);
    g.setFont(juce::FontOptions(12.0f, juce::Font::bold));
    g.drawText("Range", juce::Rectangle<float>(0.0f, b.getY(), 60.0f, b.getHeight()), juce::Justification::centredLeft);
    g.setColour(ix::colour::display);
    g.fillRoundedRectangle(b, ix::corner);
    const float x0 = xOf(juce::jmin(shownLow, shownHigh)), x1 = xOf(juce::jmax(shownLow, shownHigh));
    const bool all = hover == Item::Both || grab == Item::Both;
    g.setColour(ix::colour::text.withAlpha(all ? 0.38f : 0.3f));
    g.fillRect(x0, b.getY(), x1 - x0, b.getHeight());
    for (Item i : { Item::Low, Item::High })
    {
        const float x = i == Item::Low ? xOf(shownLow) : xOf(shownHigh);
        const bool hot = all || hover == i || grab == i;
        g.setColour(hot ? juce::Colours::white : ix::colour::text);
        g.fillRoundedRectangle(juce::Rectangle<float>(hot ? 10.0f : 8.0f, 24.0f).withCentre({ x, b.getCentreY() }), 1.0f);
    }
    // The values inside the bar; outside where they would not fit
    g.setFont(juce::FontOptions(12.0f));
    const bool roomy = x1 - x0 > 130.0f;
    auto words = [&](const char* id) { return proc.state.getParameter(id)->getCurrentValueAsText(); };
    const bool lowInside = roomy || x0 < b.getX() + 66.0f, highInside = roomy || x1 > b.getRight() - 66.0f;
    g.setColour(ix::colour::text);
    if (lowInside == highInside || lowInside == false || x1 - x0 > 66.0f)
        g.drawText(words(ParamId::rangeLow), juce::Rectangle<float>(lowInside ? x0 + 9.0f : x0 - 69.0f, b.getY(), 60.0f, b.getHeight()),
                   lowInside ? juce::Justification::centredLeft : juce::Justification::centredRight, false);
    if (lowInside == highInside || highInside == false || x1 - x0 > 66.0f)
        g.drawText(words(ParamId::rangeHigh), juce::Rectangle<float>(highInside ? x1 - 69.0f : x1 + 9.0f, b.getY(), 60.0f, b.getHeight()),
                   highInside ? juce::Justification::centredRight : juce::Justification::centredLeft, false);
    g.setColour(kAxisText);
    g.setFont(juce::FontOptions(11.0f));
    for (int hz : { 50, 100, 200, 500, 1000, 2000, 5000, 10000 })
        g.drawText(hz >= 1000 ? juce::String(hz / 1000) + "k" : juce::String(hz),
                   juce::Rectangle<float>(40.0f, 14.0f).withCentre({ xOf(hz), b.getBottom() + 14.0f }), juce::Justification::centred, false);
}

std::vector<juce::RangedAudioParameter*> RangeBar::paramsFor(Item i) const
{
    auto* l = proc.state.getParameter(ParamId::rangeLow);
    auto* h = proc.state.getParameter(ParamId::rangeHigh);
    if (i == Item::None)
        return {};
    return i == Item::Low ? std::vector<juce::RangedAudioParameter*> { l } : i == Item::High ? std::vector<juce::RangedAudioParameter*> { h }
                                                                                           : std::vector<juce::RangedAudioParameter*> { l, h };
}

RangeBar::Item RangeBar::hitTest(juce::Point<float> p) const
{
    if (p.y > bar().getBottom() + 6.0f)
        return Item::None;
    const float toLow = std::abs(p.x - xOf(low())), toHigh = std::abs(p.x - xOf(high()));
    if (juce::jmin(toLow, toHigh) < 9.0f)
        return toLow < toHigh ? Item::Low : Item::High;
    return p.x > xOf(low()) && p.x < xOf(high()) ? Item::Both : Item::None;
}

void RangeBar::mouseMove(const juce::MouseEvent& e)
{
    const auto h = hitTest(e.position);
    if (h == hover)
        return;
    hover = h;
    setMouseCursor(h == Item::None ? juce::MouseCursor::NormalCursor : juce::MouseCursor::LeftRightResizeCursor);
    repaint();
}

void RangeBar::mouseExit(const juce::MouseEvent&)
{
    if (grab == Item::None)
        hover = Item::None;
    repaint();
}

void RangeBar::mouseDown(const juce::MouseEvent& e)
{
    const auto hit = hitTest(e.position);
    if (e.mods.isPopupMenu())
    {
        const auto ps = paramsFor(hit); // between the ends, the nearer one
        const bool nearLow = std::abs(e.position.x - xOf(low())) < std::abs(e.position.x - xOf(high()));
        ix::openOnRightClick(*this, ps.empty() ? nullptr : nearLow ? ps.front() : ps.back(), e);
        return;
    }
    grab = hit;
    downX = e.position.x;
    downValues = { low(), high() };
    for (auto* p : paramsFor(grab))
        p->beginChangeGesture();
    repaint();
}

void RangeBar::mouseDrag(const juce::MouseEvent& e)
{
    if (grab == Item::None)
        return;
    const double octaves = kOctaves * (e.position.x - downX) / bar().getWidth();
    constexpr double narrowest = 2.0; // the range is at least an octave wide
    const auto ps = paramsFor(grab);
    if (grab == Item::Low)
        setParam(ps[0], juce::jmin(downValues[0] * std::exp2(octaves), high() / narrowest));
    else if (grab == Item::High)
        setParam(ps[0], juce::jmax(downValues[1] * std::exp2(octaves), low() * narrowest));
    else
    {
        // Both ends together, until the first of them meets the edge
        const double by = juce::jlimit(juce::jmin(0.0, std::log2(20.0 / downValues[0])), juce::jmax(0.0, std::log2(20000.0 / downValues[1])), octaves);
        setParam(ps[0], downValues[0] * std::exp2(by));
        setParam(ps[1], downValues[1] * std::exp2(by));
    }
    repaint();
}

void RangeBar::mouseUp(const juce::MouseEvent& e)
{
    for (auto* p : paramsFor(grab))
        p->endChangeGesture();
    grab = Item::None;
    hover = hitTest(e.position);
    repaint();
}

void RangeBar::mouseDoubleClick(const juce::MouseEvent& e)
{
    if (! e.mods.isPopupMenu())
        for (auto* p : paramsFor(hitTest(e.position)))
            backToDefault(p);
}
