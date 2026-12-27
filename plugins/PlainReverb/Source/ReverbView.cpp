#include "ReverbView.h"
#include "infraeqnc/Spectrum.h"
#include "infraeqnc/ValueEntry.h"

namespace {

inline juce::String U(const char* s) { return juce::String(juce::CharPointer_UTF8(s)); }

const juce::Colour kAxisText { 0xff7f8286 };
constexpr float kFlowDepthDb = 58.0f; // how far below the brightest level the flow is still visible
constexpr int kOutputPoints = 160;
constexpr float kOutputFloorDb = -72.0f, kOutputSpanDb = 66.0f, kOutputWidth = 230.0f, kOutputFallPerSecond = 60.0f;
constexpr double kOctaves = 9.965784284662087; // 20 Hz to 20 kHz

int windowFor(double rate) { return rate <= 50000.0 ? 2048 : rate <= 100000.0 ? 4096 : 8192; }
int hopFor(double rate) { return juce::jmax(1, juce::roundToInt(rate / 100.0)); }
float hann(int i, int n) { return 0.5f - 0.5f * std::cos(juce::MathConstants<float>::twoPi * (float) i / (float) n); }
float tilt(double hz) { return 3.0f * (float) std::log2(hz / 1000.0); } // music falls off by about this much
double rowHz(int row, int rows) { return 20.0 * std::exp2(kOctaves * (rows - row - 0.5) / rows); }

juce::String inSeconds(double s) { return juce::String(s, s < 1.0 ? 2 : s < 10.0 ? 1 : 0) + " s"; }

} // namespace

ReverbView::ReverbView(ReverbProcessor& p) : proc(p)
{
    outputDb.assign((size_t) kOutputPoints, kOutputFloorDb);
    updateShape();
    startTimerHz(60);
}

juce::Rectangle<float> ReverbView::plot() const
{
    return getLocalBounds().toFloat().withTrimmedLeft(52).withTrimmedRight(20).withTrimmedTop(22).withTrimmedBottom(46);
}

float ReverbView::xOf(double s) const
{
    const auto r = plot();
    return r.getX() + r.getWidth() * (float) ((1.0 - std::exp2(-s / kHalf)) / (1.0 - std::exp2(-kLongest / kHalf)));
}

double ReverbView::secondsAt(float x) const
{
    const auto r = plot();
    const double u = juce::jlimit(0.0, 1.0, (double) ((x - r.getX()) / r.getWidth()));
    return -kHalf * std::log2(1.0 - u * (1.0 - std::exp2(-kLongest / kHalf)));
}

float ReverbView::yOf(double hz) const
{
    const auto r = plot();
    return r.getBottom() - r.getHeight() * (float) (std::log2(hz / kMinHz) / kOctaves);
}

// ---------------------------------------------------------------- what is playing

void ReverbView::takeInput()
{
    const double rate = proc.rate.load();
    const auto total = proc.input.total();
    if (rate != historyRate)
    {
        historyRate = rate;
        std::fill(history.begin(), history.end(), (juce::uint8) 0);
        lastHeard = -1;
        nextSample = juce::jmax((juce::int64) 0, total - InputTap::size / 2);
    }
    if (shown.freeze)
    {
        nextSample = total; // nothing gets in
        return;
    }
    const int hop = hopFor(rate), n = windowFor(rate);
    if (total - nextSample > InputTap::size - n - 4096)
        nextSample = total - InputTap::size / 2; // the message thread was held up: go on from what is still there

    work.resize((size_t) n);
    while (nextSample + hop <= total)
    {
        nextSample += hop;
        for (int i = 0; i < n; ++i)
        {
            const auto at = nextSample - n + i;
            work[(size_t) i] = { at >= 0 ? proc.input.at(at) * hann(i, n) : 0.0f, 0.0f };
        }
        ix::fft(work);
        auto* column = history.data() + (size_t) (columns % kColumns) * kRows;
        const float norm = 4.0f / (float) n; // a full-scale sine reads 0 dB
        float loudest = -200.0f;
        for (int row = 0; row < kRows; ++row)
        {
            // Between two bins, or the loudest of the bins the row covers
            const double hz = rowHz(row, kRows), q = hz * n / rate, half = q * (std::exp2(kOctaves / kRows / 2) - 1.0);
            const int k = juce::jlimit(0, n / 2 - 2, (int) q);
            const float t = juce::jlimit(0.0f, 1.0f, (float) (q - k));
            float power = std::norm(work[(size_t) k]) * (1.0f - t) + std::norm(work[(size_t) k + 1]) * t;
            for (int b = (int) std::ceil(q - half); b <= (int) (q + half) && b < n / 2; ++b)
                power = juce::jmax(power, std::norm(work[(size_t) b]));
            const float db = 10.0f * std::log10(power * norm * norm + 1e-20f) + tilt(hz);
            loudest = juce::jmax(loudest, db);
            column[row] = (juce::uint8) juce::jlimit(0, 255, juce::roundToInt((db + 100.0f) * 2.0f));
        }
        topDb = juce::jmax(-50.0f, loudest, topDb - 0.01f);
        if (loudest > topDb - kFlowDepthDb)
            lastHeard = columns;
        ++columns;
    }
    // A column's sound sits around the middle of its window
    newest = ((double) columns * hop - 0.5 * n) / rate;
}

bool ReverbView::updateOutput(double dt)
{
    constexpr int n = ix::ScopeBuffer::size;
    proc.output.read(scopeL, scopeR, n);
    work.resize((size_t) n);
    for (int i = 0; i < n; ++i)
        work[(size_t) i] = { 0.5f * (scopeL[(size_t) i] + scopeR[(size_t) i]) * hann(i, n), 0.0f };
    ix::fft(work);
    const double perHz = n / proc.rate.load();
    const float norm = 4.0f / (float) n;
    bool moved = false;
    for (int i = 0; i < kOutputPoints; ++i)
    {
        const double f0 = kMinHz * std::exp2(kOctaves * i / kOutputPoints), f1 = f0 * std::exp2(kOctaves / kOutputPoints);
        const int k0 = juce::jlimit(1, n / 2 - 1, (int) (f0 * perHz)), k1 = juce::jlimit(k0, n / 2 - 1, (int) std::ceil(f1 * perHz));
        float power = 0.0f;
        for (int k = k0; k <= k1; ++k)
            power = juce::jmax(power, std::norm(work[(size_t) k]));
        const float db = 10.0f * std::log10(power * norm * norm + 1e-20f) + tilt(f0);
        auto& level = outputDb[(size_t) i];
        const float next = juce::jmax(kOutputFloorDb, db, level - kOutputFallPerSecond * (float) dt);
        moved = moved || std::abs(next - level) > 0.05f;
        level = next;
    }
    return moved;
}

void ReverbView::updateShape()
{
    const auto p = proc.params(120.0);
    if (shapeValid && p.type == shown.type && p.decay == shown.decay && p.size == shown.size && p.lowRatio == shown.lowRatio
        && p.lowHz == shown.lowHz && p.highRatio == shown.highRatio && p.highHz == shown.highHz
        && p.rangeLowHz == shown.rangeLowHz && p.rangeHighHz == shown.rangeHighHz && p.freeze == shown.freeze)
        return;
    shown = p;
    for (int row = 0; row < kRows; ++row)
        life[(size_t) row] = reverb::Engine::decayAt(p, rowHz(row, kRows));
    shapeValid = true;
    repaint();
}

void ReverbView::timerCallback()
{
    const double now = juce::Time::getMillisecondCounterHiRes() * 0.001;
    const double dt = lastTick > 0.0 ? juce::jlimit(0.0, 0.1, now - lastTick) : 0.0;
    lastTick = now;
    advance(dt);
}

void ReverbView::advance(double dt)
{
    updateShape();
    takeInput();
    // Sound arrives in blocks; the flow runs on the clock between them and is held close to what has arrived
    constexpr double lag = 0.02;
    const double before = flow;
    if (std::abs(newest - flow) > 0.25)
        flow = newest;
    else if (! shown.freeze)
        flow = juce::jmax(flow, juce::jmin(newest, flow + dt + 0.1 * (newest - lag - flow - dt)));
    const bool visible = lastHeard >= 0 && columns - lastHeard < kColumns;
    const bool lineMoved = updateOutput(dt);
    if (lineMoved || (visible && std::abs(flow - before) > 1e-5))
        repaint();
}

// ---------------------------------------------------------------- drawing

void ReverbView::drawFlow()
{
    const auto r = plot();
    const int w = juce::jmax(1, juce::roundToInt(r.getWidth()));
    if (picture.getWidth() != w)
        picture = juce::Image(juce::Image::ARGB, w, kRows, true);
    juce::Image::BitmapData px(picture, juce::Image::BitmapData::writeOnly);
    juce::PixelARGB shades[256];
    for (int i = 0; i < 256; ++i)
        shades[i] = ix::colour::text.withAlpha((juce::uint8) i).getPixelARGB();

    // Where in the history each column of the picture looks
    struct Look
    {
        float age = 0;
        const juce::uint8* a = nullptr; // the two columns around the moment, null where nothing was played
        const juce::uint8* b = nullptr;
        float t = 0;
        juce::int64 from = 0, to = -1; // more columns under the same pixel, far to the right
    };
    std::vector<Look> looks((size_t) w);
    const double rate = historyRate > 0.0 ? historyRate : 48000.0;
    const double hop = hopFor(rate) / rate, middle = 0.5 * windowFor(rate) / rate;
    const auto oldest = juce::jmax((juce::int64) 0, columns - kColumns);
    auto columnAt = [this](juce::int64 c) { return history.data() + (size_t) (c % kColumns) * kRows; };
    for (int x = 0; x < w; ++x)
    {
        auto& l = looks[(size_t) x];
        const float left = r.getX() + (float) x;
        l.age = (float) secondsAt(left + 0.5f);
        const double q = (flow - l.age + middle) / hop - 1.0, span = 0.5 * (secondsAt(left + 1.0f) - secondsAt(left)) / hop;
        const auto c = (juce::int64) std::floor(q);
        if (c < oldest || columns == 0)
            continue;
        l.a = columnAt(juce::jmin(c, columns - 1));
        l.b = columnAt(juce::jmin(c + 1, columns - 1));
        l.t = (float) (q - (double) c);
        l.from = juce::jmax(oldest, (juce::int64) std::ceil(q - span));
        l.to = juce::jmin(columns - 1, (juce::int64) std::floor(q + span));
    }

    const float floorDb = topDb - kFlowDepthDb;
    for (int row = 0; row < kRows; ++row)
    {
        auto* line = reinterpret_cast<juce::PixelARGB*>(px.getLinePointer(row));
        const float lives = (float) life[(size_t) row];
        const float end = juce::jmax(1.0f, xOf(lives) - r.getX());
        for (int x = 0; x < w; ++x)
        {
            // The effect itself, faint
            float alpha = shown.freeze ? 16.0f : juce::jmax(0.0f, 26.0f * (1.0f - (float) x / end));
            const auto& l = looks[(size_t) x];
            if (l.a != nullptr && l.age < lives)
            {
                float v = (float) l.a[row] * (1.0f - l.t) + (float) l.b[row] * l.t;
                for (auto c = l.from; c <= l.to; ++c) // the loudest counts, so that nothing flickers
                    v = juce::jmax(v, (float) columnAt(c)[row]);
                const float level = (v * 0.5f - 100.0f - floorDb) / kFlowDepthDb;
                if (level > 0.0f)
                    alpha += 250.0f * std::pow(juce::jmin(1.0f, level) * (1.0f - l.age / lives), 1.15f);
            }
            line[x] = shades[juce::jlimit(0, 255, (int) alpha)];
        }
    }
}

void ReverbView::drawAxes(juce::Graphics& g) const
{
    // A line every second for as long as they stay apart, a number where it fits
    const auto r = plot();
    const auto grid = juce::Colours::white.withAlpha(0.07f);
    g.setFont(juce::FontOptions(11.0f));
    float line = -99.0f, number = -99.0f;
    for (int t = 0; t <= 30; ++t)
    {
        const float x = xOf(t);
        if (x - line < 9.0f)
            continue;
        line = x;
        g.setColour(grid);
        g.drawVerticalLine(juce::roundToInt(x), r.getY(), r.getBottom());
        if (x - number < 36.0f)
            continue;
        number = x;
        g.setColour(kAxisText);
        g.drawText(juce::String(t) + " s", juce::Rectangle<float>(x - 25.0f, r.getBottom() + 9.0f, 50.0f, 14.0f), juce::Justification::centred);
    }
    auto left = [&](const juce::String& s, float y) {
        g.setColour(kAxisText);
        g.drawText(s, juce::Rectangle<float>(0.0f, y - 7.0f, r.getX() - 8.0f, 14.0f), juce::Justification::centredRight);
    };
    for (int f : { 50, 100, 200, 500, 1000, 2000, 5000, 10000 })
    {
        g.setColour(grid);
        g.drawHorizontalLine(juce::roundToInt(yOf(f)), r.getX(), r.getRight());
        left(f >= 1000 ? juce::String(f / 1000) + "k" : juce::String(f), yOf(f));
    }
    left("Hz", r.getY() + 2.0f);
}

void ReverbView::drawRange(juce::Graphics& g) const
{
    const auto r = plot();
    const float yHigh = yOf(shown.rangeHighHz), yLow = yOf(shown.rangeLowHz);
    auto hot = [this](Item i) { return hover == i || grab == i || hover == Item::Range || grab == Item::Range; };
    g.setColour(hot(Item::Range) ? juce::Colours::white : ix::colour::text);
    if (yHigh < yLow)
        g.fillRect(juce::Rectangle<float>::leftTopRightBottom(r.getX() - 1.0f, yHigh, r.getX() + 5.0f, yLow));
    g.setFont(juce::FontOptions(11.5f));
    for (Item i : { Item::RangeHigh, Item::RangeLow })
    {
        const bool high = i == Item::RangeHigh;
        const float y = high ? yHigh : yLow;
        g.setColour(hot(i) ? ix::colour::text : juce::Colour(0xffa5a7ab));
        g.drawHorizontalLine(juce::roundToInt(y), r.getX(), r.getRight());
        g.setColour(hot(i) ? juce::Colours::white : ix::colour::text);
        g.fillRect(juce::Rectangle<float>(r.getX() - 1.0f, y - 4.0f, 22.0f, 8.0f));
        const float ty = y + 20.0f > r.getBottom() ? y - 18.0f : y + 5.0f;
        g.drawText((high ? "High Range  " : "Low Range  ") + proc.state.getParameter(high ? ParamId::rangeHigh : ParamId::rangeLow)->getCurrentValueAsText(),
                   juce::Rectangle<float>(r.getRight() - 208.0f, ty, 200.0f, 14.0f), juce::Justification::centredRight);
    }
}

juce::Point<float> ReverbView::pointOf(Item item) const
{
    const double hz = item == Item::Low ? shown.lowHz / 1.25 : item == Item::High ? juce::jmin(18000.0, shown.highHz * 1.5)
                                                                                 : std::sqrt(shown.lowHz * shown.highHz);
    return { xOf(juce::jmin(kLongest, reverb::Engine::decayAt(shown, hz))), yOf(hz) };
}

void ReverbView::drawPoints(juce::Graphics& g) const
{
    const auto r = plot();
    const float strength = shown.freeze ? 0.45f : 1.0f;
    for (Item i : { Item::Low, Item::High, Item::Decay })
    {
        const auto at = pointOf(i);
        const bool main = i == Item::Decay, hot = hover == i || grab == i;
        const float radius = (main ? 8.0f : 6.0f) + (hot ? 1.0f : 0.0f);
        const auto dot = juce::Rectangle<float>(2 * radius, 2 * radius).withCentre(at);
        g.setColour(hot ? ix::colour::text : ix::colour::display);
        g.fillEllipse(dot);
        g.setColour(ix::colour::text.withAlpha(strength));
        g.drawEllipse(dot, 2.2f);
        auto text = (main ? "Decay  " : i == Item::Low ? "Low  " : "High  ")
                    + inSeconds(shown.decay * (main ? 1.0 : i == Item::Low ? shown.lowRatio : shown.highRatio));
        if (hot && ! main)
            text << "  " << proc.state.getParameter(i == Item::Low ? ParamId::lowFreq : ParamId::highFreq)->getCurrentValueAsText();
        g.setFont(main ? juce::FontOptions(15.5f, juce::Font::bold) : juce::FontOptions(12.5f));
        const bool toLeft = at.x > r.getRight() - 150.0f;
        const float away = radius + 8.0f;
        g.drawText(text, juce::Rectangle<float>(toLeft ? at.x - away - 200.0f : at.x + away, at.y - 10.0f, 200.0f, 20.0f),
                   toLeft ? juce::Justification::centredRight : juce::Justification::centredLeft);
    }
}

void ReverbView::paint(juce::Graphics& g)
{
    const auto r = plot();
    g.setColour(ix::colour::display);
    g.fillRoundedRectangle(getLocalBounds().toFloat(), ix::corner);

    drawFlow();
    if (shown.rangeLowHz < shown.rangeHighHz) // the host's automation can cross them; then nothing gets reverb
    {
        juce::Graphics::ScopedSaveState save(g);
        g.reduceClipRegion(juce::Rectangle<float>::leftTopRightBottom(r.getX(), yOf(shown.rangeHighHz), r.getRight(), yOf(shown.rangeLowHz)).toNearestInt());
        g.setImageResamplingQuality(juce::Graphics::mediumResamplingQuality);
        g.drawImage(picture, r);
    }
    drawAxes(g);

    // What comes out now
    juce::Path out;
    for (int i = 0; i < kOutputPoints; ++i)
    {
        const float level = juce::jlimit(0.0f, 1.0f, (outputDb[(size_t) i] - kOutputFloorDb) / kOutputSpanDb);
        const juce::Point<float> at(r.getX() + level * kOutputWidth, r.getBottom() - r.getHeight() * ((float) i + 0.5f) / kOutputPoints);
        if (i == 0)
            out.startNewSubPath(at);
        else
            out.lineTo(at);
    }
    g.setColour(juce::Colour(0xffd5d6d8));
    g.strokePath(out, juce::PathStrokeType(1.3f, juce::PathStrokeType::curved));

    // How long each pitch lasts
    {
        juce::Graphics::ScopedSaveState save(g);
        g.reduceClipRegion(r.expanded(2.0f, 0.0f).toNearestInt());
        juce::Path curve;
        curve.startNewSubPath(xOf(life.front()), r.getY());
        for (int row = 0; row < kRows; ++row)
            curve.lineTo(xOf(life[(size_t) row]), r.getY() + r.getHeight() * ((float) row + 0.5f) / kRows);
        curve.lineTo(xOf(life.back()), r.getBottom());
        g.setColour(ix::colour::text.withAlpha(shown.freeze ? 0.45f : 1.0f));
        g.strokePath(curve, juce::PathStrokeType(2.2f, juce::PathStrokeType::curved));
    }

    drawRange(g);
    if (shown.freeze)
    {
        g.setColour(ix::colour::lampOn);
        g.fillRect(juce::Rectangle<float>(r.getRight() - 1.5f, r.getY(), 3.0f, r.getHeight()));
        g.setFont(juce::FontOptions(12.0f));
        g.drawText("Freeze", juce::Rectangle<float>(r.getRight() - 90.0f, r.getBottom() - 20.0f, 80.0f, 14.0f), juce::Justification::centredRight);
    }
    drawPoints(g);
}

// ---------------------------------------------------------------- moving things

std::vector<juce::RangedAudioParameter*> ReverbView::paramsFor(Item item) const
{
    auto get = [this](const char* id) { return proc.state.getParameter(id); };
    switch (item)
    {
        case Item::Decay:     return { get(ParamId::decay) };
        case Item::Low:       return { get(ParamId::lowDecay), get(ParamId::lowFreq) };
        case Item::High:      return { get(ParamId::highDecay), get(ParamId::highFreq) };
        case Item::RangeLow:  return { get(ParamId::rangeLow) };
        case Item::RangeHigh: return { get(ParamId::rangeHigh) };
        case Item::Range:     return { get(ParamId::rangeLow), get(ParamId::rangeHigh) };
        case Item::None:      break;
    }
    return {};
}

ReverbView::Item ReverbView::hitTest(juce::Point<float> p) const
{
    const auto r = plot();
    Item best = Item::None;
    float nearest = 13.0f;
    for (Item i : { Item::Decay, Item::Low, Item::High })
        if (const float d = pointOf(i).getDistanceFrom(p); d < nearest)
        {
            nearest = d;
            best = i;
        }
    if (best != Item::None)
        return best;
    if (p.x < r.getX() - 6.0f || p.x > r.getRight())
        return Item::None;
    const float yHigh = yOf(shown.rangeHighHz), yLow = yOf(shown.rangeLowHz);
    const float reach = p.x < r.getX() + 24.0f ? 8.0f : 5.0f;
    if (std::abs(p.y - yHigh) <= reach)
        return Item::RangeHigh;
    if (std::abs(p.y - yLow) <= reach)
        return Item::RangeLow;
    return p.x <= r.getX() + 9.0f && p.y > yHigh && p.y < yLow ? Item::Range : Item::None;
}

juce::String ReverbView::getTooltip()
{
    switch (hover)
    {
        case Item::Decay:     return U(u8"響きが消えるまでの長さです。図の全体が一緒に動きます");
        case Item::Low:       return U(u8"低い音の響きの長さと、その境目です。響きがこもるときは短くします");
        case Item::High:      return U(u8"高い音の響きの長さと、その境目です。短いほど柔らかく、長いほど明るく響きます");
        case Item::RangeLow:
        case Item::RangeHigh:
        case Item::Range:     return U(u8"リバーブを掛ける音の範囲です。範囲の外の音は響かず、元のまま鳴ります");
        case Item::None:      break;
    }
    return U(u8"入った音が右へ流れ、白い曲線の所で消えます。細い線は今出ている音です");
}

void ReverbView::mouseMove(const juce::MouseEvent& e)
{
    const auto h = hitTest(e.position);
    if (h == hover)
        return;
    hover = h;
    using C = juce::MouseCursor;
    setMouseCursor(h == Item::None ? C::NormalCursor : h == Item::Decay ? C::LeftRightResizeCursor
                   : h == Item::Low || h == Item::High ? C::UpDownLeftRightResizeCursor : C::UpDownResizeCursor);
    repaint();
}

void ReverbView::mouseExit(const juce::MouseEvent&)
{
    if (grab == Item::None && hover != Item::None)
    {
        hover = Item::None;
        repaint();
    }
}

void ReverbView::mouseDown(const juce::MouseEvent& e)
{
    const auto hit = hitTest(e.position);
    if (e.mods.isPopupMenu())
    {
        const auto ps = paramsFor(hit);
        ix::openOnRightClick(*this, ps.empty() ? nullptr : ps.front(), e);
        return;
    }
    grab = hit;
    downAt = e.position;
    downValues.clear();
    for (auto* p : paramsFor(grab))
    {
        downValues.push_back(p->convertFrom0to1(p->getValue()));
        p->beginChangeGesture();
    }
    repaint();
}

void ReverbView::mouseDrag(const juce::MouseEvent& e)
{
    if (grab == Item::None)
        return;
    const double octaves = kOctaves * (downAt.y - e.position.y) / plot().getHeight();
    auto set = [](juce::RangedAudioParameter* p, double v) {
        const auto& range = p->getNormalisableRange();
        p->setValueNotifyingHost(p->convertTo0to1(range.snapToLegalValue((float) juce::jlimit((double) range.start, (double) range.end, v))));
    };
    // The press keeps its distance to the point; the time changes by the ratio of the two places
    auto longer = [&](double wasSeconds) {
        const double was = juce::jlimit(0.05, kLongest, wasSeconds);
        return juce::jmax(0.02, secondsAt(xOf(was) + e.position.x - downAt.x)) / was;
    };
    constexpr double narrowest = 2.0; // the range is at least an octave wide
    const auto ps = paramsFor(grab);
    switch (grab)
    {
        case Item::Decay:
            set(ps[0], downValues[0] * longer(downValues[0]));
            break;
        case Item::Low:
        case Item::High:
            set(ps[0], downValues[0] * longer(downValues[0] * value(ParamId::decay)));
            set(ps[1], downValues[1] * std::exp2(octaves));
            break;
        case Item::RangeLow:
            set(ps[0], juce::jmin(downValues[0] * std::exp2(octaves), value(ParamId::rangeHigh) / narrowest));
            break;
        case Item::RangeHigh:
            set(ps[0], juce::jmax(downValues[0] * std::exp2(octaves), value(ParamId::rangeLow) * narrowest));
            break;
        case Item::Range:
        {
            // Both ends together, until the first of them meets the edge
            const double up = juce::jlimit(juce::jmin(0.0, std::log2(kMinHz / downValues[0])), juce::jmax(0.0, std::log2(kMaxHz / downValues[1])), octaves);
            set(ps[0], downValues[0] * std::exp2(up));
            set(ps[1], downValues[1] * std::exp2(up));
            break;
        }
        case Item::None:
            break;
    }
    updateShape();
}

void ReverbView::mouseUp(const juce::MouseEvent& e)
{
    for (auto* p : paramsFor(grab))
        p->endChangeGesture();
    grab = Item::None;
    hover = hitTest(e.position);
    repaint();
}

void ReverbView::mouseDoubleClick(const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
        return;
    for (auto* p : paramsFor(hitTest(e.position)))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost(p->getDefaultValue());
        p->endChangeGesture();
    }
}
