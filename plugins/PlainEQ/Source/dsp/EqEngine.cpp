#include "EqEngine.h"
#include <algorithm>

namespace eq {

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr int kStep = 8;               // samples between two looks at the settings
constexpr double kSlew = 0.75;         // dB a gain may move in one step: 18 dB take 4 ms at 48 kHz

double toDb(double gain) { return 20.0 * std::log10(std::max(gain, 1e-9)); }

Coeffs section(Type type, double hz, double gainDb, double q, double fs)
{
    // A cut is the exact inverse of the boost, and a high shelf is a low shelf turned over: their own poles would lie
    // past half the sampling rate
    if (type == Type::highShelf)
    {
        const auto c = section(Type::lowShelf, hz, -gainDb, q, fs);
        const double g = std::pow(10.0, gainDb / 20.0);
        return { c.b0 * g, c.b1 * g, c.b2 * g, c.a1, c.a2 };
    }
    if (gainDb < 0.0 && (type == Type::bell || type == Type::lowShelf))
    {
        const auto c = section(type, hz, -gainDb, q, fs);
        return { 1.0 / c.b0, c.a1 / c.b0, c.a2 / c.b0, c.b1 / c.b0, c.b2 / c.b0 };
    }

    const double a = std::pow(10.0, gainDb / 40.0), w0 = 2.0 * kPi * std::min(hz, fs * 0.49) / fs;
    double pole = w0, z = 1.0 / (2.0 * q);
    if (type == Type::bell) z /= a;
    if (type == Type::lowShelf) pole /= std::sqrt(a);
    const double e = std::exp(-z * pole);
    const double a1 = -2.0 * e * (z <= 1.0 ? std::cos(std::sqrt(1.0 - z * z) * pole) : std::cosh(std::sqrt(z * z - 1.0) * pole)), a2 = e * e;
    const double A0 = (1.0 + a1 + a2) * (1.0 + a1 + a2), A1 = (1.0 - a1 + a2) * (1.0 - a1 + a2), A2 = -4.0 * a2;
    struct At { double p0, p1, p2, den; };
    auto at = [&](double w) {
        const double s = std::sin(w / 2.0), p1 = s * s, p0 = 1.0 - p1, p2 = 4.0 * p0 * p1;
        return At { p0, p1, p2, A0 * p0 + A1 * p1 + A2 * p2 };
    };
    if (type == Type::lowCut)
    {
        const auto m = at(w0);
        const double b0 = q * std::sqrt(std::max(0.0, m.den)) / (4.0 * m.p1);
        return { b0, -2.0 * b0, b0, a1, a2 };
    }
    auto power = [&](double w) { return analogPower(type, w / w0, gainDb, q); };
    const double wm = std::min(w0, kPi * 0.85);
    const auto m = at(wm);
    const double B0 = power(0.0) * A0, B1 = power(kPi) * A1, B2 = (power(wm) * m.den - B0 * m.p0 - B1 * m.p1) / m.p2;
    const double r0 = std::sqrt(B0), r1 = std::sqrt(B1), w = (r0 + r1) / 2.0;
    const double b0 = (w + std::sqrt(std::max(0.0, w * w + B2))) / 2.0;
    return { b0, (r0 - r1) / 2.0, -B2 / (4.0 * b0), a1, a2 };
}

// Half a section, for the odd orders: the low one meets the analogue curve at 0 Hz and at half the sampling rate, the
// high one at its own frequency
Coeffs half(Type type, double hz, double fs)
{
    const double w = 2.0 * kPi * std::min(hz, fs * 0.49) / fs, p = std::exp(-w);
    if (type == Type::lowCut)
    {
        const double b = std::sqrt((1.0 - 2.0 * p * std::cos(w) + p * p) / 2.0) / (2.0 * std::sin(w / 2.0));
        return { b, -b, 0.0, -p, 0.0 };
    }
    const double top = (1.0 + p) / std::sqrt(1.0 + (kPi / w) * (kPi / w));
    return { (1.0 - p + top) / 2.0, (1.0 - p - top) / 2.0, 0.0, -p, 0.0 };
}

// Textbook band filters for the detector and for listening to one part of the sound
enum class Zone { low, band, high };
Zone zoneOf(Type t) { return t == Type::bell ? Zone::band : t == Type::lowShelf || t == Type::lowCut ? Zone::low : Zone::high; }

Coeffs plain(Zone zone, double hz, double q, double fs)
{
    const double w = 2.0 * kPi * std::min(hz, fs * 0.48) / fs, c = std::cos(w), alpha = std::sin(w) / (2.0 * q), a0 = 1.0 + alpha;
    const double a1 = -2.0 * c / a0, a2 = (1.0 - alpha) / a0;
    if (zone == Zone::band) return { alpha / a0, 0.0, -alpha / a0, a1, a2 };
    if (zone == Zone::low) return { (1.0 - c) / 2.0 / a0, (1.0 - c) / a0, (1.0 - c) / 2.0 / a0, a1, a2 };
    return { (1.0 + c) / 2.0 / a0, -(1.0 + c) / a0, (1.0 + c) / 2.0 / a0, a1, a2 };
}

// Close enough to glide there
bool near(const Point& a, const Point& b)
{
    if (! a.on && ! b.on) return true;
    return a.on == b.on && a.type == b.type && a.place == b.place && (! isCut(a.type) || a.order == b.order)
        && std::abs(std::log2(a.hz / b.hz)) < 0.34 && std::abs(std::log2(a.q / b.q)) < 1.0 && std::abs(a.gainDb - b.gainDb) < 4.0;
}

} // namespace

double analogPower(Type type, double x, double gainDb, double q)
{
    const double a = std::pow(10.0, gainDb / 40.0), x2 = x * x, k = a * x2 / (q * q);
    auto sq = [](double v) { return v * v; };
    switch (type)
    {
        case Type::bell: return (sq(1.0 - x2) + sq(x * a / q)) / (sq(1.0 - x2) + sq(x / (a * q)));
        case Type::lowShelf: return a * a * (sq(a - x2) + k) / (sq(1.0 - a * x2) + k);
        case Type::highShelf: return a * a * (sq(1.0 - a * x2) + k) / (sq(a - x2) + k);
        case Type::lowCut: return x2 * x2 / (sq(1.0 - x2) + x2 / (q * q));
        case Type::highCut: break;
    }
    return 1.0 / (sq(1.0 - x2) + x2 / (q * q));
}

int design(const Point& p, double gainDb, double fs, std::array<Coeffs, kMaxSections>& out)
{
    if (! isCut(p.type))
    {
        out[0] = section(p.type, p.hz, gainDb, p.q, fs);
        return 1;
    }
    // Butterworth, the flattest sections first
    const int order = std::clamp(p.order, 1, 2 * kMaxSections);
    int n = 0;
    if (order % 2 == 1) out[(size_t) n++] = half(p.type, p.hz, fs);
    for (int k = order / 2; k >= 1; --k)
        out[(size_t) n++] = section(p.type, p.hz, 0.0, 0.5 / std::sin((2 * k - 1) * kPi / (2.0 * order)), fs);
    return n;
}

double magnitudeDb(const Coeffs& c, double hz, double fs)
{
    const double w = 2.0 * kPi * hz / fs, c1 = std::cos(w), s1 = std::sin(w), c2 = std::cos(2.0 * w), s2 = std::sin(2.0 * w);
    const double nr = c.b0 + c.b1 * c1 + c.b2 * c2, ni = c.b1 * s1 + c.b2 * s2, dr = 1.0 + c.a1 * c1 + c.a2 * c2, di = c.a1 * s1 + c.a2 * s2;
    return 10.0 * std::log10(std::max(1e-12, (nr * nr + ni * ni) / (dr * dr + di * di)));
}

void Engine::Voice::run(double& l, double& r)
{
    if (! p.on) return;
    if (p.place == Place::all)
    {
        for (int i = 0; i < sections; ++i)
        {
            l = s[(size_t) i].run(l, 0);
            r = s[(size_t) i].run(r, 1);
        }
        return;
    }
    double mid = (l + r) / 2.0, side = (l - r) / 2.0;
    double& x = p.place == Place::centre ? mid : side;
    for (int i = 0; i < sections; ++i) x = s[(size_t) i].run(x, 0);
    l = mid + side;
    r = mid - side;
}

double Engine::levelDb(int point) const { return toDb(slots[(size_t) point].envelope); }

void Engine::prepare(double sampleRate)
{
    fs = sampleRate;
    glide = 1.0 - std::exp(-kStep / (fs * 0.008));
    outStep = 1.0 - std::exp(-1.0 / (fs * 0.01));
    heardStep = 1.0 / (fs * 0.006);
    settle = (int) (fs * 0.03);
    cross = (int) (fs * 0.02);
    reset();
}

void Engine::reset()
{
    for (int i = 0; i < kPoints; ++i)
    {
        auto& s = slots[(size_t) i];
        s = {};
        move(s.now, target.points[(size_t) i], s, true);
        step(s, target.points[(size_t) i]);
    }
    out = outTo = std::pow(10.0, target.outputDb / 20.0);
    heard = 0.0;
    for (auto& e : ears) e.clear();
    countdown = 0;
}

void Engine::move(Voice& v, const Point& t, const Slot& s, bool snap)
{
    if (snap) v.p = t;
    if (! v.p.on) { v.gainNow = 0.0; return; }
    v.p.hz *= std::pow(t.hz / v.p.hz, glide);
    v.p.q *= std::pow(t.q / v.p.q, glide);
    v.p.gainDb += (t.gainDb - v.p.gainDb) * glide;
    if (std::abs(t.hz / v.p.hz - 1.0) < 1e-5) v.p.hz = t.hz;
    if (std::abs(t.q / v.p.q - 1.0) < 1e-5) v.p.q = t.q;
    if (std::abs(t.gainDb - v.p.gainDb) < 1e-4) v.p.gainDb = t.gainDb;

    // One dB for every dB above the threshold, up to the point's own gain. Following comes in and goes out gradually.
    v.follow += ((t.follows() ? 1.0 : 0.0) - v.follow) * (snap ? 1.0 : glide);
    if (! t.follows() && v.follow < 1e-3) v.follow = 0.0;
    double gain = v.p.gainDb;
    if (v.follow > 0.0)
        gain += (std::copysign(std::min(std::abs(gain), std::max(0.0, toDb(s.envelope) - t.thresholdDb)), gain) - gain) * v.follow;
    v.gainNow = snap ? gain : v.gainNow + std::clamp(gain - v.gainNow, -kSlew, kSlew);
    if (v.tuned[0] == v.p.hz && v.tuned[1] == v.gainNow && v.tuned[2] == v.p.q) return;
    v.tuned[0] = v.p.hz;
    v.tuned[1] = v.gainNow;
    v.tuned[2] = v.p.q;
    std::array<Coeffs, kMaxSections> c;
    v.sections = design(v.p, v.gainNow, fs, c);
    for (int i = 0; i < v.sections; ++i) v.s[(size_t) i].c = c[(size_t) i];
}

void Engine::step(Slot& s, const Point& t)
{
    if (! t.follows() && s.active().follow <= 0.0) s.envelope = 0.0;
    if (! s.changing && ! near(s.now.p, t))
    {
        s.next = {};
        s.changing = true;
        s.fade = 0;
        move(s.next, t, s, true);
    }
    if (s.changing)
    {
        // Not heard yet, the new half keeps up with the settings; once it is, it stays as it is but for a gain that
        // follows. The old half does not move at all.
        if (s.fade < settle)
        {
            auto same = t;
            same.hz = s.next.p.hz;
            same.q = s.next.p.q;
            same.gainDb = s.next.p.gainDb;
            if (! near(s.next.p, same)) // another kind: from the start
            {
                s.next = {};
                s.fade = 0;
                move(s.next, t, s, true);
            }
        }
        auto stay = s.next.p;
        stay.thresholdDb = t.thresholdDb;
        move(s.next, s.fade < settle ? t : stay, s, false);
    }
    else
        move(s.now, t, s, false);

    const auto& p = s.active().p;
    if (! p.on) return;
    s.rise = 1.0 - std::exp(-1.0 / (fs * 0.002));
    s.fall = std::exp(-1.0 / (fs * t.releaseMs * 0.001));
    if (t.follows()) s.detector.c = plain(zoneOf(p.type), p.hz, p.type == Type::bell ? std::max(0.5, p.q) : 0.7071, fs);
}

void Engine::process(float* left, float* right, int n)
{
    outTo = std::pow(10.0, target.outputDb / 20.0);
    const bool listening = target.listen >= 0 && target.listen < kPoints && target.points[(size_t) target.listen].on;
    if (listening)
    {
        const auto& p = target.points[(size_t) target.listen];
        const auto zone = zoneOf(p.type);
        for (auto& e : ears) e.c = plain(zone, p.hz, zone == Zone::band ? std::max(1.0, p.q) : 0.7071, fs);
        heardPlace = p.place;
    }

    for (int i = 0; i < n; ++i)
    {
        if (--countdown < 0)
        {
            for (int k = 0; k < kPoints; ++k) step(slots[(size_t) k], target.points[(size_t) k]);
            countdown = kStep - 1;
        }
        const double x = left[i], y = right[i];
        double l = x, r = y;
        for (int k = 0; k < kPoints; ++k)
        {
            auto& s = slots[(size_t) k];
            if (! s.now.p.on && ! s.changing) continue;
            const auto& t = target.points[(size_t) k];
            if (t.on && t.follows()) // it listens to what comes in, so the points before it change nothing
            {
                double a;
                if (t.place == Place::all) a = std::max(std::abs(s.detector.run(x, 0)), std::abs(s.detector.run(y, 1)));
                else a = std::abs(s.detector.run(t.place == Place::centre ? (x + y) / 2.0 : (x - y) / 2.0, 0));
                s.envelope = a > s.envelope ? s.envelope + (a - s.envelope) * s.rise : s.envelope * s.fall;
            }
            if (! s.changing) { s.now.run(l, r); continue; }
            double nl = l, nr = r;
            s.now.run(l, r);
            s.next.run(nl, nr);
            const double f = std::clamp((double) (s.fade++ - settle) / cross, 0.0, 1.0);
            l += (nl - l) * f;
            r += (nr - r) * f;
            if (f >= 1.0) { s.now = s.next; s.changing = false; }
        }
        out += (outTo - out) * outStep;
        l *= out;
        r *= out;
        heard = std::clamp(heard + (listening ? heardStep : -heardStep), 0.0, 1.0);
        if (heard > 0.0)
        {
            double a = x, b = y;
            if (heardPlace == Place::centre) a = b = (x + y) / 2.0;
            if (heardPlace == Place::sides) { a = (x - y) / 2.0; b = -a; }
            for (auto& e : ears) { a = e.run(a, 0); b = e.run(b, 1); }
            l += (a * out - l) * heard; // at the output's level, so that pressing the button is no jump
            r += (b * out - r) * heard;
        }
        left[i] = (float) l;
        right[i] = (float) r;
    }
}

} // namespace eq
