// PlainEQ's sound: the curves against the analogue ones, points on the centre or the sides, gains that follow the
// level, listening to one part, and settings that change while it plays.
#include "EqEngine.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#include <vector>

using namespace eq;

namespace {

int failures = 0;
void check(bool ok, const std::string& what)
{
    std::printf("[%s] %s\n", ok ? "PASS" : "FAIL", what.c_str());
    if (! ok) ++failures;
}
std::string fmt(const char* f, double a = 0, double b = 0, double c = 0)
{
    char s[256];
    std::snprintf(s, sizeof s, f, a, b, c);
    return s;
}

constexpr double kPi = 3.14159265358979323846;
using Signal = std::vector<float>;
struct Stereo { Signal l, r; };

Stereo tone(double hz, double seconds, double level, double right = 1.0, double fs = 48000.0)
{
    Stereo s { Signal((size_t) (seconds * fs)), Signal((size_t) (seconds * fs)) };
    for (size_t i = 0; i < s.l.size(); ++i)
    {
        s.l[i] = (float) (level * std::sin(2.0 * kPi * hz * (double) i / fs));
        s.r[i] = (float) (right * s.l[i]);
    }
    return s;
}
double rmsDb(const Signal& x, size_t from = 0)
{
    double sum = 0.0;
    for (size_t i = from; i < x.size(); ++i) sum += (double) x[i] * x[i];
    return 10.0 * std::log10(sum / (double) (x.size() - from) + 1e-20);
}
Point bell(double hz, double gain, double q = 1.0)
{
    Point p;
    p.on = true;
    p.hz = hz;
    p.gainDb = gain;
    p.q = q;
    return p;
}
Params with(std::vector<Point> points)
{
    Params p;
    for (size_t i = 0; i < points.size(); ++i) p.points[i] = points[i];
    return p;
}
void run(Engine& e, Stereo& s, int block = 128)
{
    for (size_t i = 0; i < s.l.size(); i += (size_t) block)
        e.process(s.l.data() + i, s.r.data() + i, (int) std::min((size_t) block, s.l.size() - i));
}
// What a tone gains, in dB, over the second half
double gainOf(const Params& p, double hz, double level = 0.1, double right = 1.0, double fs = 48000.0)
{
    auto s = tone(hz, 1.0, level, right, fs);
    const double before = rmsDb(s.l, s.l.size() / 2);
    Engine e;
    e.setParams(p);
    e.prepare(fs);
    run(e, s);
    return rmsDb(s.l, s.l.size() / 2) - before;
}

void testCurves()
{
    std::printf("Curves\n");
    for (double fs : { 44100.0, 48000.0, 96000.0, 192000.0 })
        for (Type type : { Type::bell, Type::lowShelf, Type::highShelf })
        {
            double worst = 0.0, usual = 0.0;
            bool sound = true;
            for (double hz : { 20.0, 100.0, 1000.0, 5000.0, 10000.0, 15000.0, 20000.0 })
                for (double g : { -18.0, -6.0, 0.0, 6.0, 18.0 })
                    for (double q : { 0.25, 0.7, 1.4, 4.0, 16.0 })
                    {
                        if (type != Type::bell && q > 2.0) continue;
                        auto p = bell(hz, g, q);
                        p.type = type;
                        std::array<Coeffs, kMaxSections> c;
                        design(p, g, fs, c);
                        for (double v : { c[0].b0, c[0].b1, c[0].b2, c[0].a1, c[0].a2 }) sound = sound && std::isfinite(v);
                        sound = sound && std::abs(c[0].a2) < 1.0 && std::abs(c[0].a1) < 1.0 + c[0].a2;
                        for (double f = 20.0; f < std::min(20000.0, fs * 0.45); f *= 1.06)
                        {
                            const double off = std::abs(magnitudeDb(c[0], f, fs) - 10.0 * std::log10(analogPower(type, f / hz, g, q)));
                            worst = std::max(worst, off);
                            if (std::abs(g) <= 6.0 && hz <= 10000.0) usual = std::max(usual, off);
                        }
                    }
            const char* names[] = { "low cut", "low shelf", "bell", "high shelf", "high cut" };
            check(sound && worst < 4.5 && usual < 0.8, fmt("%.0f Hz, ", fs) + names[(int) type]
                  + fmt(": off the analogue curve by %.2f dB at most, %.2f dB up to 10 kHz and 6 dB", worst, usual));
        }
    for (int order : kOrders)
        for (Type type : { Type::lowCut, Type::highCut })
        {
            auto p = bell(1000.0, 0.0);
            p.type = type;
            p.order = order;
            std::array<Coeffs, kMaxSections> c;
            const int n = design(p, 0.0, 48000.0, c);
            auto at = [&](double f) { double d = 0; for (int i = 0; i < n; ++i) d += magnitudeDb(c[(size_t) i], f, 48000.0); return d; };
            const bool low = type == Type::lowCut;
            const double octave = low ? at(250.0) - at(125.0) : at(2000.0) - at(4000.0);
            check(std::abs(at(1000.0) + 3.01) < 0.1 && std::abs(octave - 6.0 * order) < 1.5,
                  std::string(low ? "low" : "high") + fmt(" cut, %.0f dB/oct: %.2f dB at its frequency, %.1f dB in an octave", 6.0 * order, at(1000.0), octave));
        }
    // Against the analogue Butterworth, down to -40 dB
    double worst = 0.0, usual = 0.0;
    for (double fs : { 44100.0, 48000.0, 96000.0, 192000.0 })
        for (int order : kOrders)
            for (Type type : { Type::lowCut, Type::highCut })
                for (double hz : { 20.0, 100.0, 1000.0, 5000.0, 10000.0, 20000.0 })
                {
                    auto p = bell(hz, 0.0);
                    p.type = type;
                    p.order = order;
                    std::array<Coeffs, kMaxSections> c;
                    const int n = design(p, 0.0, fs, c);
                    for (double f = 20.0; f < std::min(20000.0, fs * 0.45); f *= 1.06)
                    {
                        const double want = -10.0 * std::log10(1.0 + std::pow(type == Type::lowCut ? hz / f : f / hz, 2.0 * order));
                        if (want < -40.0) continue;
                        double is = 0.0;
                        for (int i = 0; i < n; ++i) is += magnitudeDb(c[(size_t) i], f, fs);
                        worst = std::max(worst, std::abs(is - want));
                        if (hz <= 10000.0 && want > -12.0) usual = std::max(usual, std::abs(is - want));
                    }
                }
    check(worst < 5.5 && usual < 1.5, fmt("cuts are off the analogue curve by %.2f dB at most, %.2f dB up to 10 kHz while they take less than 12 dB", worst, usual));
}

void testPoints()
{
    std::printf("What a point does\n");
    {
        std::mt19937 rng(1);
        std::uniform_real_distribution<float> u(-1.0f, 1.0f);
        Stereo s { Signal(20000), Signal(20000) };
        for (auto* c : { &s.l, &s.r }) for (auto& v : *c) v = u(rng);
        const auto was = s;
        Engine e;
        e.prepare(48000.0);
        run(e, s);
        check(s.l == was.l && s.r == was.r, "with every point off the sound passes untouched");
    }
    check(std::abs(gainOf(with({ bell(1000, 6) }), 1000) - 6.0) < 0.05, fmt("+6 dB at 1 kHz: %.2f dB", gainOf(with({ bell(1000, 6) }), 1000)));
    check(std::abs(gainOf(with({ bell(1000, 6), bell(1000, -6) }), 1000)) < 0.01, "+6 and -6 dB in the same place cancel");
    {
        auto p = with({ bell(1000, 6) });
        p.outputDb = -4.0;
        check(std::abs(gainOf(p, 1000) - 2.0) < 0.05, "the output comes on top");
    }
    auto side = bell(1000, 12), centre = bell(1000, -12);
    side.place = Place::sides;
    centre.place = Place::centre;
    check(std::abs(gainOf(with({ side }), 1000)) < 0.001, "a point on the sides leaves the centre alone");
    check(std::abs(gainOf(with({ side }), 1000, 0.1, -1.0) - 12.0) < 0.05, "and lifts the sides");
    check(std::abs(gainOf(with({ centre }), 1000, 0.1, -1.0)) < 0.001, "a point on the centre leaves the sides alone");
    check(std::abs(gainOf(with({ centre }), 1000) + 12.0) < 0.05, "and lowers the centre");
}

void testDynamic()
{
    std::printf("Following the level\n");
    auto d = bell(1000, -12, 2.0);
    d.dynamic = true;
    d.thresholdDb = -30.0;
    auto at = [&](double db) { return gainOf(with({ d }), 1000, std::pow(10.0, db / 20.0)); };
    check(std::abs(at(-40)) < 0.05, fmt("10 dB under the threshold: %.2f dB", at(-40)));
    check(std::abs(at(-24) + 6.0) < 0.9, fmt("6 dB over it: %.2f dB", at(-24)));
    check(std::abs(at(-6) + 12.0) < 0.1, fmt("24 dB over it, no more than the point's own 12: %.2f dB", at(-6)));
    check(std::abs(gainOf(with({ d }), 6000, 0.5)) < 1.0, "a loud sound elsewhere does not set it off");
    d.gainDb = 9.0;
    check(std::abs(at(-6) - 9.0) < 0.1, "a boost follows too");
    d.gainDb = -12.0;
    d.place = Place::sides;
    check(std::abs(gainOf(with({ d }), 1000, 0.5)) < 0.001, "on the sides, a loud centre does nothing");
    d.place = Place::all;

    // Loud, then quiet: how long until it has let go
    double times[2];
    int k = 0;
    for (double release : { 50.0, 400.0 })
    {
        d.releaseMs = release;
        Engine e;
        e.setParams(with({ d }));
        e.prepare(48000.0);
        auto loud = tone(1000, 0.5, 0.5), quiet = tone(1000, 3.0, 0.001);
        run(e, loud);
        const double deep = e.activeGain(0);
        int samples = 0;
        for (; samples < (int) quiet.l.size() && e.activeGain(0) < -0.5; samples += 32) e.process(quiet.l.data() + samples, quiet.r.data() + samples, 32);
        times[k++] = deep < -11.9 ? samples / 48.0 : -1.0;
    }
    check(times[0] > 20.0 && times[1] > 5.0 * times[0], fmt("Release 50 and 400 ms let go after %.0f and %.0f ms", times[0], times[1]));
    d.type = Type::lowCut;
    check(std::abs(gainOf(with({ d }), 1000) + 3.01) < 0.1, "a cut does not follow: it is all there");
}

void testListen()
{
    std::printf("Listening to one part\n");
    auto p = with({ bell(1000, -18), bell(5000, 6) });
    p.listen = 0;
    check(std::abs(gainOf(p, 1000)) < 0.1, "the part itself is heard as it came in, without the gain");
    check(gainOf(p, 100) < -30.0 && gainOf(p, 10000) < -30.0, fmt("far away from it: %.0f and %.0f dB", gainOf(p, 100), gainOf(p, 10000)));
    p.outputDb = -12.0;
    check(std::abs(gainOf(p, 1000) + 12.0) < 0.1, "at the level the output is set to");
    p.outputDb = 0.0;
    p.points[0].place = Place::sides;
    check(gainOf(p, 1000) < -100.0, "on the sides, the centre is not heard");
    p.points[0].on = false;
    check(std::abs(gainOf(p, 1000) - gainOf(with({ bell(1000, 0), bell(5000, 6) }), 1000)) < 0.01, "a point that is off cannot be listened to");
}

void testChanges()
{
    std::printf("Changing while it plays\n");
    // A steady low tone; the second difference shows a step or a corner in it
    auto roughness = [](bool change, unsigned seed = 5) {
        Engine e;
        std::mt19937 rng(seed);
        std::uniform_real_distribution<double> u(0.0, 1.0);
        auto p = with({ bell(200, 0) });
        e.setParams(p);
        e.prepare(48000.0);
        auto s = tone(200, 6.0, 0.4);
        for (size_t i = 0, k = 0; i + 128 <= s.l.size(); i += 128, ++k)
        {
            if (change && k % 45 == 44)
            {
                const int n = (int) (u(rng) * 3);
                auto& q = p.points[(size_t) n];
                q.on = u(rng) < 0.75;
                q.type = (Type) (int) (u(rng) * 5);
                q.hz = 60.0 * std::pow(30.0, u(rng));
                q.gainDb = 36.0 * u(rng) - 18.0;
                q.q = 0.3 * std::pow(10.0, u(rng));
                q.order = kOrders[(size_t) (u(rng) * 6)];
                q.place = (Place) (int) (u(rng) * 3);
                q.dynamic = u(rng) < 0.4;
                e.setParams(p);
            }
            e.process(s.l.data() + i, s.r.data() + i, 128);
        }
        double most = 0.0, loudest = 1e-9;
        for (size_t i = 2; i < s.l.size() - 128; ++i)
        {
            most = std::max(most, std::abs((double) s.l[i] - 2.0 * s.l[i - 1] + s.l[i - 2]));
            loudest = std::max(loudest, std::abs((double) s.l[i]));
        }
        return most / loudest;
    };
    double moving = 0.0;
    const double still = roughness(false);
    for (unsigned seed = 1; seed <= 6; ++seed) moving = std::max(moving, roughness(true, seed));
    check(moving < 0.006, fmt("points thrown about: corners of %.4f of the level (%.4f when nothing moves)", moving, still));

    // The settings arrive: afterwards it sounds as if they had always been there
    Engine e;
    e.setParams(with({ bell(300, 12, 3.0) }));
    e.prepare(48000.0);
    auto s = tone(2000, 0.5, 0.1);
    run(e, s);
    auto to = bell(2000, -9, 0.8);
    to.type = Type::highShelf;
    to.place = Place::centre;
    e.setParams(with({ to }));
    auto t = tone(2000, 1.0, 0.1);
    run(e, t);
    check(std::abs(rmsDb(t.l, t.l.size() / 2) - rmsDb(tone(2000, 1.0, 0.1).l, 24000) - gainOf(with({ to }), 2000)) < 0.01, "a change of everything ends where it should");

    // Off and on again
    auto off = to;
    off.on = false;
    e.setParams(with({ off }));
    run(e, t);
    auto fresh = tone(500, 1.0, 0.1);
    const auto was = fresh;
    run(e, fresh);
    check(std::equal(fresh.l.begin(), fresh.l.end(), was.l.begin(), [](float a, float b) { return std::abs(a - b) < 1e-6f; }), "a point turned off leaves nothing behind");

    // The size of the blocks does not matter
    auto a = tone(700, 0.5, 0.3, 0.4), b = a;
    auto dyn = bell(700, -10);
    dyn.dynamic = true;
    Engine x, y;
    for (auto* n : { &x, &y }) { n->setParams(with({ dyn, to })); n->prepare(48000.0); }
    run(x, a, 480);
    run(y, b, 37);
    check(a.l == b.l && a.r == b.r, "blocks of 480 and of 37 give the same samples");
}

void testExtremes()
{
    std::printf("Extremes\n");
    std::mt19937 rng(9);
    std::uniform_real_distribution<double> u(0.0, 1.0);
    int bad = 0;
    for (int k = 0; k < 80; ++k)
    {
        Params p;
        for (auto& q : p.points)
        {
            q.on = true;
            q.type = (Type) (int) (u(rng) * 5);
            q.hz = kMinHz * std::pow(kMaxHz / kMinHz, u(rng));
            q.gainDb = kMaxGain * (2.0 * u(rng) - 1.0);
            q.q = kMinQ * std::pow(kMaxQ / kMinQ, u(rng));
            q.order = kOrders[(size_t) (u(rng) * 6)];
            q.place = (Place) (int) (u(rng) * 3);
            q.dynamic = u(rng) < 0.5;
            q.releaseMs = 20.0 + 980.0 * u(rng);
        }
        Engine e;
        e.setParams(p);
        e.prepare(k % 2 ? 44100.0 : 96000.0);
        Stereo s { Signal(96000), Signal(96000) };
        for (size_t i = 0; i < 24000; ++i) { s.l[i] = (float) (0.2 * u(rng) - 0.1); s.r[i] = (float) (0.2 * u(rng) - 0.1); }
        run(e, s);
        bool fine = rmsDb(s.l, 90000) < -60.0;
        for (float v : s.l) fine = fine && std::isfinite(v);
        bad += fine ? 0 : 1;
    }
    check(bad == 0, "80 sets of eight points at random: finite, and silent after the sound");

    Params p;
    for (int i = 0; i < kPoints; ++i) { p.points[(size_t) i] = bell(100.0 * std::pow(2.0, i), -9); p.points[(size_t) i].dynamic = true; p.points[(size_t) i].place = Place::sides; }
    Engine e;
    e.setParams(p);
    e.prepare(48000.0);
    auto s = tone(500, 10.0, 0.3, -0.5);
    const auto t0 = std::chrono::steady_clock::now();
    run(e, s, 480);
    std::printf("       eight points that all follow take %.2f %% of one core at 48 kHz\n",
                std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() * 10.0);
}

} // namespace

int main()
{
    testCurves();
    testPoints();
    testDynamic();
    testListen();
    testChanges();
    testExtremes();
    std::printf("\n%s (%d failed)\n", failures == 0 ? "ALL PASSED" : "FAILED", failures);
    return failures == 0 ? 0 : 1;
}
