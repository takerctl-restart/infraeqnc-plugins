// Measures the reverb the way a room is measured: from its impulse response.
//   PlainReverbTests [names | --except names]   the checks
//   PlainReverbTests --measure              the figures for every type
//   PlainReverbTests --render <out.wav> <in.wav> [name=value ...]   a listening example

#include "ReverbEngine.h"
#include "SpatialEngine.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <complex>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <random>
#include <string>
#include <vector>
#if defined(_M_X64) || defined(__SSE2__)
 #include <xmmintrin.h>
#endif

using namespace reverb;
using Signal = std::vector<float>;

namespace {

constexpr double kPi = 3.14159265358979323846;
const char* const kNames[kNumTypes] = { "Room", "Hall", "Plate", "Vast" };
int failures = 0;

void check(bool ok, const std::string& what)
{
    std::printf("  %s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
    if (! ok)
        ++failures;
}

std::string fmt(const char* f, double a, double b = 0, double c = 0)
{
    char s[200];
    std::snprintf(s, sizeof s, f, a, b, c);
    return s;
}

struct Stereo { Signal l, r; };

Params wetOnly(Type t)
{
    Params p;
    p.type = t;
    p.mix = 1.0;
    return p;
}

Stereo run(Engine& e, Stereo x, int block = 512)
{
    for (size_t i = 0; i < x.l.size(); i += (size_t) block)
        e.process(x.l.data() + i, x.r.data() + i, (int) std::min((size_t) block, x.l.size() - i));
    return x;
}

Stereo impulse(const Params& p, double fs, double seconds)
{
    Engine e;
    e.setParams(p);
    e.prepare(fs);
    Stereo x { Signal((size_t) (seconds * fs)), Signal((size_t) (seconds * fs)) };
    x.l[0] = x.r[0] = 1.0f;
    return run(e, x);
}

Stereo noise(size_t n, float level, unsigned seed = 1)
{
    std::mt19937 g(seed);
    std::normal_distribution<float> d(0.0f, level);
    Stereo x { Signal(n), Signal(n) };
    for (size_t i = 0; i < n; ++i)
    {
        x.l[i] = d(g);
        x.r[i] = d(g);
    }
    return x;
}

double energy(const Signal& x, size_t a, size_t b)
{
    double e = 0;
    for (size_t i = a; i < std::min(b, x.size()); ++i)
        e += (double) x[i] * x[i];
    return e;
}

double rmsDb(const Signal& x, size_t a, size_t b) { return 10.0 * std::log10(energy(x, a, b) / (double) (b - a) + 1e-30); }

// Fourth-order band pass one octave wide (two RBJ band passes)
Signal octave(const Signal& x, double hz, double fs)
{
    Signal y = x;
    const double w = 2 * kPi * hz / fs, alpha = std::sin(w) / (2 * 1.1), a0 = 1 + alpha;
    for (int pass = 0; pass < 2; ++pass)
    {
        double z1 = 0, z2 = 0;
        for (auto& s : y)
        {
            const double in = s, out = alpha / a0 * in + z1;
            z1 = 2 * std::cos(w) / a0 * out + z2;
            z2 = -alpha / a0 * in - (1 - alpha) / a0 * out;
            s = (float) out;
        }
    }
    return y;
}

// Decay time from the backward integral of the energy, fitted between -5 and -35 dB
double decayTime(const Signal& ir, double fs)
{
    std::vector<double> sum(ir.size() + 1, 0.0);
    for (size_t i = ir.size(); i-- > 0;)
        sum[i] = sum[i + 1] + (double) ir[i] * ir[i];
    double sx = 0, sy = 0, sxx = 0, sxy = 0, n = 0;
    for (size_t i = 0; i < ir.size(); i += 16)
    {
        const double db = 10 * std::log10(sum[i] / sum[0] + 1e-30);
        if (db > -5 || db < -35)
            continue;
        const double t = (double) i / fs;
        sx += t; sy += db; sxx += t * t; sxy += t * db; n += 1;
    }
    return -60.0 / ((n * sxy - sx * sy) / (n * sxx - sx * sx));
}

// Echo density (Abel and Huang): share of samples outside one standard deviation, 1 for Gaussian noise.
// Returns the time at which it reaches 0.9.
double mixingTime(const Signal& ir, double fs)
{
    const int half = (int) (0.010 * fs);
    for (size_t c = (size_t) half; c + (size_t) half < ir.size(); c += (size_t) (0.001 * fs))
    {
        double e = 0;
        for (size_t i = c - (size_t) half; i < c + (size_t) half; ++i)
            e += (double) ir[i] * ir[i];
        const double dev = std::sqrt(e / (2 * half));
        if (dev < 1e-9)
            continue;
        int out = 0;
        for (size_t i = c - (size_t) half; i < c + (size_t) half; ++i)
            out += std::abs(ir[i]) > dev;
        if (out / (2.0 * half) / 0.3173 > 0.9)
            return (double) c / fs;
    }
    return 99.0;
}

void fft(std::vector<std::complex<double>>& a)
{
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i)
    {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j)
            std::swap(a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1)
    {
        const std::complex<double> w = std::polar(1.0, -2 * kPi / (double) len);
        for (size_t i = 0; i < n; i += len)
        {
            std::complex<double> k = 1;
            for (size_t j = 0; j < len / 2; ++j, k *= w)
            {
                const auto u = a[i + j], v = a[i + j + len / 2] * k;
                a[i + j] = u + v;
                a[i + j + len / 2] = u - v;
            }
        }
    }
}

// Ringing: how unevenly the energy is spread over neighbouring frequencies, 200 Hz to 6 kHz, in a stretch of
// the tail. dB levels of a random response vary with a standard deviation of 5.6 dB and top out about 9 to
// 11 dB above their surroundings; tones that stand out push both up.
struct Ringing { double deviation, peak; };

Ringing ringing(const Signal& ir, double fs, double from, double decay)
{
    const size_t n = 1u << 16;
    std::vector<std::complex<double>> a(n);
    const size_t start = (size_t) (from * fs);
    for (size_t i = 0; i < n && start + i < ir.size(); ++i)
    {
        const double undo = std::pow(10.0, 3.0 * (double) i / fs / decay); // level the decay out
        a[i] = ir[start + i] * undo * (0.5 - 0.5 * std::cos(2 * kPi * (double) i / (double) n));
    }
    fft(a);
    const size_t lo = (size_t) (200.0 / fs * (double) n), hi = (size_t) (6000.0 / fs * (double) n);
    std::vector<double> p(hi + 400);
    for (size_t i = 0; i < p.size(); ++i)
        p[i] = std::norm(a[i]) + 1e-30;
    double sum = 0, sq = 0, count = 0, peak = 0;
    for (size_t i = lo; i < hi; ++i)
    {
        double around = 0;
        const size_t w = 100;
        for (size_t j = i - w; j <= i + w; ++j)
            around += p[j];
        const double db = 10 * std::log10(p[i] / (around / (2.0 * w + 1)));
        sum += db; sq += db * db; ++count;
        peak = std::max(peak, db);
    }
    return { std::sqrt(sq / count - sum * sum / count / count), peak };
}

double correlation(const Stereo& x, size_t from)
{
    double lr = 0, ll = 0, rr = 0;
    for (size_t i = from; i < x.l.size(); ++i)
    {
        lr += (double) x.l[i] * x.r[i];
        ll += (double) x.l[i] * x.l[i];
        rr += (double) x.r[i] * x.r[i];
    }
    return lr / std::sqrt(ll * rr + 1e-30);
}

// Highest correlation of the two sides within 1 ms either way: 1 is a point, 0 is all around
double earsAlike(const Stereo& x, size_t from, size_t to)
{
    double best = 0;
    const double norm = std::sqrt(energy(x.l, from, to) * energy(x.r, from, to)) + 1e-30;
    for (int lag = -48; lag <= 48; ++lag)
    {
        double c = 0;
        for (size_t i = from + 48; i + 48 < to; ++i)
            c += (double) x.l[i] * x.r[(size_t) ((long long) i + lag)];
        best = std::max(best, std::abs(c) / norm);
    }
    return best;
}

Params roomLikeSpacePan()
{
    Params p = wetOnly(Type::room);
    p.decay = 0.5;
    p.lowRatio = 1.0;
    p.highRatio = 0.25;
    p.highHz = 5500;
    p.rangeLowHz = 100;
    return p;
}

Stereo throughSpacePan(const Stereo& x, double fs, double mix)
{
    space::Params p;
    p.mix = mix;
    space::SpatialEngine e;
    e.setParams(p);
    e.prepare(fs);
    Stereo y { Signal(x.l.size()), Signal(x.l.size()) };
    e.process(x.l.data(), x.r.data(), y.l.data(), y.r.data(), (int) x.l.size());
    return y;
}

void measureRooms()
{
    const double fs = 48000;
    Stereo click { Signal(96000), Signal(96000) };
    click.l[0] = click.r[0] = 1;
    const Stereo rooms[2] = { throughSpacePan(click, fs, 1.0), impulse(roomLikeSpacePan(), fs, 2.0) };
    for (int k = 0; k < 2; ++k)
    {
        const Stereo& ir = rooms[k];
        const double all = energy(ir.l, 0, 96000);
        std::printf("%s\n  level every 5 ms: ", k == 0 ? "SpacePan" : "Room");
        for (size_t i = 0; i < 20; ++i)
            std::printf("%.0f ", 10 * std::log10(energy(ir.l, i * 240, (i + 1) * 240) / all + 1e-9));
        std::printf("\n  bands, first 80 ms / after: ");
        for (double hz : { 125.0, 250.0, 500.0, 1000.0, 2000.0, 4000.0, 8000.0, 14000.0 })
        {
            const Signal b = octave(ir.l, hz, fs);
            std::printf("%.0f/%.0f ", 10 * std::log10(energy(b, 0, 3840) / all), 10 * std::log10(energy(b, 3840, 96000) / all));
        }
        std::printf("\n  ears alike: first 80 ms %.2f, after %.2f, energy %.1f dB\n", earsAlike(ir, 0, 3840), earsAlike(ir, 3840, 48000), 10 * std::log10(all));
    }
}

void measure()
{
    measureRooms();
    const double fs = 48000;
    std::printf("gaussian noise through the ringing measure: ");
    const auto g = ringing(noise(1u << 17, 0.1f).l, fs, 0, 1e9);
    std::printf("deviation %.2f dB, peak %.1f dB\n", g.deviation, g.peak);
    for (int t = 0; t < kNumTypes; ++t)
        for (double decay : { 0.6, 2.4, 8.0 })
        {
            Params p = wetOnly((Type) t);
            p.decay = decay;
            const Stereo ir = impulse(p, fs, std::max(3.0, decay * 1.6));
            std::printf("%-5s %4.1f s | decay ", kNames[t], decay);
            for (double hz : { 125.0, 500.0, 1000.0, 4000.0, 8000.0 })
                std::printf("%.2f/%.2f ", decayTime(octave(ir.l, hz, fs), fs), Engine::decayAt(p, hz));
            const auto early = ringing(ir.l, fs, 0.15 * decay, decay), late = ringing(ir.l, fs, 0.5 * decay, decay);
            std::printf("| mixed at %3.0f ms | ringing %.2f/%.1f then %.2f/%.1f | corr %+.2f | energy %+.1f dB\n",
                        1000 * mixingTime(ir.l, fs), early.deviation, early.peak, late.deviation, late.peak,
                        correlation(ir, 0), 10 * std::log10(energy(ir.l, 0, ir.l.size())));
        }
    for (int t = 0; t < kNumTypes; ++t)
    {
        const Stereo ir = impulse(wetOnly((Type) t), fs, 2.0);
        std::printf("%-5s level every 10 ms, dB: ", kNames[t]);
        for (size_t i = 0; i < 24; ++i)
            std::printf("%.0f ", 10 * std::log10(energy(ir.l, i * 480, (i + 1) * 480) + 1e-9));
        std::printf("\n");
    }
    for (double rate : { 48000.0, 96000.0 })
    {
        Engine e;
        e.setParams(wetOnly(Type::hall));
        e.prepare(rate);
        Stereo x = noise((size_t) (rate * 10), 0.1f);
        const auto t0 = std::chrono::steady_clock::now();
        run(e, x);
        std::printf("load at %.0f Hz: %.2f %% of one core\n", rate,
                    std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() * 10.0);
    }
}

// --- checks ---------------------------------------------------------------------------------------------------

void decayTimes()
{
    std::printf("Decay times are the ones asked for\n");
    for (double fs : { 44100.0, 96000.0 })
        for (int t = 0; t < kNumTypes; ++t)
        {
            Params p = wetOnly((Type) t);
            p.decay = 2.0;
            p.lowRatio = 1.5;
            p.highRatio = 0.3;
            const Stereo ir = impulse(p, fs, 5.0);
            double worst = 0;
            for (double hz : { 125.0, 500.0, 1000.0, 2000.0, 4000.0 })
                worst = std::max(worst, std::abs(decayTime(octave(ir.l, hz, fs), fs) / Engine::decayAt(p, hz) - 1.0));
            check(worst < 0.12, fmt("off by at most %.0f %% ", 100 * worst) + kNames[t] + fmt(" at %.0f Hz", fs));
        }
}

void tailQuality()
{
    std::printf("Dense, even tails, unrelated left and right\n");
    const double limitMs[kNumTypes] = { 80, 90, 45, 140 }; // Room's tail waits for its reflections first
    for (int t = 0; t < kNumTypes; ++t)
    {
        Params p = wetOnly((Type) t);
        p.decay = 4.0;
        const Stereo ir = impulse(p, 48000, 6.0);
        const double ms = 1000 * mixingTime(ir.l, 48000);
        const auto r = ringing(ir.l, 48000, 1.0, p.decay);
        const double c = correlation(ir, 4800);
        check(ms < limitMs[t], std::string(kNames[t]) + fmt(" is dense after %.0f ms", ms));
        check(r.deviation < 6.6 && r.peak < 15.0, std::string(kNames[t]) + fmt(" ringing %.2f dB, peak %.1f dB", r.deviation, r.peak));
        check(std::abs(c) < 0.15, std::string(kNames[t]) + fmt(" left/right correlation %.2f", c));
    }
}

void levels()
{
    std::printf("A steady sound keeps its level whatever the type and the decay time\n");
    for (int t = 0; t < kNumTypes; ++t)
        for (double decay : { 0.5, 3.0, 12.0 })
        {
            Params p = wetOnly((Type) t);
            p.decay = decay;
            p.lowRatio = p.highRatio = 1.0;
            Engine e;
            e.setParams(p);
            e.prepare(48000);
            const size_t n = (size_t) (48000 * (2 + decay * 1.5));
            const Stereo y = run(e, noise(n, 0.1f));
            const Signal in = octave(noise(n, 0.1f).l, 1000, 48000), out = octave(y.l, 1000, 48000);
            const double db = rmsDb(out, n - 48000, n) - rmsDb(in, n - 48000, n);
            check(std::abs(db) < 1.5, std::string(kNames[t]) + fmt(" %.1f s: %+.1f dB", decay, db));
        }
}

void longest()
{
    std::printf("Extremes stay finite and die away\n");
    for (int t = 0; t < kNumTypes; ++t)
        for (double size : { 0.0, 1.0 })
        {
            Params p = wetOnly((Type) t);
            p.decay = 30;
            p.size = size;
            p.lowRatio = 4.0;
            p.highRatio = 2.0;
            p.lowHz = 1000;
            p.highHz = 1000;
            p.modulation = 1;
            p.width = 1.5;
            Engine e;
            e.setParams(p);
            e.prepare(48000);
            Stereo x = noise(48000 * 40, 0.3f);
            std::fill(x.l.begin() + 48000 * 5, x.l.end(), 0.0f);
            std::fill(x.r.begin() + 48000 * 5, x.r.end(), 0.0f);
            const Stereo y = run(e, x);
            const double early = rmsDb(y.l, 48000 * 6, 48000 * 7), late = rmsDb(y.l, 48000 * 39, 48000 * 40);
            check(std::isfinite(late) && late < early && early < 6.0, std::string(kNames[t]) + fmt(" size %.0f: %.1f dB, 33 s later %.1f dB", size, early, late));
        }
}

void freezeHolds()
{
    std::printf("Freeze holds the sound and lets nothing in\n");
    for (int t = 0; t < kNumTypes; ++t)
    {
        Params p = wetOnly((Type) t);
        Engine e;
        e.setParams(p);
        e.prepare(48000);
        Stereo x = noise(48000 * 32, 0.1f);
        std::fill(x.l.begin() + 48000, x.l.begin() + 48000 * 20, 0.0f);
        std::fill(x.r.begin() + 48000, x.r.begin() + 48000 * 20, 0.0f);
        const size_t at = 48000;
        for (size_t i = 0; i < x.l.size(); i += 480)
        {
            p.freeze = i >= at;
            e.setParams(p);
            e.process(x.l.data() + i, x.r.data() + i, 480);
        }
        const double a = rmsDb(x.l, 48000 * 3, 48000 * 6), b = rmsDb(x.l, 48000 * 16, 48000 * 19), c = rmsDb(x.l, 48000 * 28, 48000 * 31);
        check(a > -40 && std::abs(b - a) < 1.0, std::string(kNames[t]) + fmt(" held: %.1f dB, 13 s later %.1f dB", a, b));
        check(std::abs(c - a) < 1.0, std::string(kNames[t]) + fmt(" while new sound plays: %.1f dB", c));
    }
}

// Held sound: other settings may change meanwhile; letting go must not jump
void freezeLetsGo()
{
    std::printf("Letting go of a held sound\n");
    struct Case { const char* name; std::function<void(Params&)> change; bool frozenFromStart; };
    const Case cases[] = { { "nothing changed", [](Params&) {}, false },
                           { "Decay 0.3 to 20 s meanwhile", [](Params& p) { p.decay = 20; }, false },
                           { "size and type changed meanwhile", [](Params& p) { p.size = 0.9; p.type = Type::plate; }, false },
                           { "opened frozen", [](Params&) {}, true } };
    double drift = 0;
    for (const auto& c : cases)
    {
        Params p = wetOnly(Type::hall);
        p.decay = 0.3;
        p.modulation = 0;
        p.freeze = c.frozenFromStart;
        Engine e;
        e.setParams(p);
        e.prepare(48000);
        Stereo x { Signal(48000 * 8), Signal(48000 * 8) };
        for (size_t i = 0; i < x.l.size(); ++i)
            x.l[i] = x.r[i] = (float) (0.2 * std::sin(2 * kPi * 220 * (double) i / 48000) * std::min(1.0, (double) i / 24000));
        for (size_t i = 0; i < x.l.size(); i += 480)
        {
            if (i == 48000 * 2) p.freeze = true;
            if (i == 48000 * 3) c.change(p);
            if (i == 48000 * 5) p.freeze = false;
            e.setParams(p);
            e.process(x.l.data() + i, x.r.data() + i, 480);
        }
        const double held = rmsDb(x.l, 48000 * 5 / 2, 48000 * 3), later = rmsDb(x.l, 48000 * 9 / 2, 48000 * 5);
        // Above 6 kHz there is nothing but clicks
        Signal y = x.l;
        const double w = 2 * kPi * 6000 / 48000, cw = std::cos(w), al = std::sin(w) / std::sqrt(2.0), a0 = 1 + al;
        for (int pass = 0; pass < 3; ++pass)
        {
            double z1 = 0, z2 = 0;
            for (auto& s : y)
            {
                const double in = s, b = (1 + cw) / 2 / a0, out = b * in + z1;
                z1 = -2 * b * in + 2 * cw / a0 * out + z2;
                z2 = b * in - (1 - al) / a0 * out;
                s = (float) out;
            }
        }
        double peak = 0;
        for (size_t i = 48000 * 4; i < y.size(); ++i)
            peak = std::max(peak, (double) std::abs(y[i]));
        const double click = 20 * std::log10(peak + 1e-9) + 17.0; // the tone is at -17 dB
        check(click < -40, std::string(c.name) + fmt(": click %.0f dB", click));
        if (! c.frozenFromStart)
        {
            // A single tone drifts a little by itself; the settings must not add to that
            if (&c == cases)
                drift = later - held;
            check(std::abs(later - held - drift) < 0.1 && std::abs(drift) < 2.0, std::string(c.name) + fmt(": held level moved %+.1f dB", later - held));
        }
        const double after = rmsDb(x.l, 48000 * 7, 48000 * 8);
        check(after > -30 && after < -10, std::string(c.name) + fmt(": %.1f dB two seconds after", after));
    }
}

void dryAndDuck()
{
    std::printf("Mix, ducking and pre-delay\n");
    Params p;
    p.mix = 0;
    Engine e;
    e.setParams(p);
    e.prepare(48000);
    const Stereo x = noise(48000, 0.2f);
    const Stereo y = run(e, x);
    check(x.l == y.l && x.r == y.r, "Mix 0 returns the input untouched");

    p = wetOnly(Type::hall);
    p.preDelay = 0.1;
    const Stereo ir = impulse(p, 48000, 1.0);
    check(energy(ir.l, 0, 4799) == 0.0 && energy(ir.l, 4800, 9600) > 0.0, "nothing before the pre-delay is over");

    double level[2][2];
    for (int duck = 0; duck < 2; ++duck)
    {
        Params q = wetOnly(Type::hall);
        q.ducking = duck;
        Engine d;
        d.setParams(q);
        d.prepare(48000);
        Stereo z = noise(48000 * 5, 0.1f);
        std::fill(z.l.begin() + 48000 * 3, z.l.end(), 0.0f);
        std::fill(z.r.begin() + 48000 * 3, z.r.end(), 0.0f);
        z = run(d, z);
        level[duck][0] = rmsDb(z.l, 48000 * 2, 48000 * 3);
        level[duck][1] = rmsDb(z.l, 48000 * 4, 48000 * 5);
    }
    check(level[1][0] < level[0][0] - 10, fmt("ducking while the input plays: %.1f dB", level[1][0] - level[0][0]));
    check(level[1][1] > level[0][1] - 3, fmt("and after it stops: %.1f dB", level[1][1] - level[0][1]));
}

void rangeIsKept()
{
    std::printf("Outside the range there is no reverb, and the dry sound is left alone\n");
    Params p = wetOnly(Type::hall);
    p.lowRatio = p.highRatio = 1.0;
    Params cut = p;
    cut.rangeLowHz = 400;
    cut.rangeHighHz = 3000;
    // A steady tone, so nothing from inside the range leaks into the measurement
    auto change = [&](double hz) {
        double db[2];
        for (int k = 0; k < 2; ++k)
        {
            Engine e;
            e.setParams(k == 0 ? p : cut);
            e.prepare(48000);
            Stereo x { Signal(48000 * 6), Signal(48000 * 6) };
            for (size_t i = 0; i < x.l.size(); ++i)
                x.l[i] = x.r[i] = (float) (0.2 * std::sin(2 * kPi * hz * (double) i / 48000) * std::min(1.0, (double) i / 48000));
            db[k] = rmsDb(run(e, x).l, 48000 * 4, 48000 * 6);
        }
        return db[1] - db[0];
    };
    check(std::abs(change(1000)) < 0.5, fmt("1 kHz, inside: %+.1f dB", change(1000)));
    check(change(100) < -40, fmt("100 Hz, two octaves below: %.1f dB", change(100)));
    check(change(12000) < -40, fmt("12 kHz, two octaves above: %.1f dB", change(12000)));
    cut.mix = 0;
    Engine e;
    e.setParams(cut);
    e.prepare(48000);
    const Stereo x = noise(4800, 0.1f);
    check(run(e, x).l == x.l, "the dry sound passes untouched");
}

// Peak above 6 kHz relative to the sound, while a 220 Hz tone plays and one thing changes
double clickDb(const std::function<void(Params&)>& change, Type from = Type::hall)
{
    const double fs = 48000;
    Params p = wetOnly(from);
    p.mix = 0.6;
    p.modulation = 0;
    Engine e;
    e.setParams(p);
    e.prepare(fs);
    Stereo x { Signal(48000 * 5), Signal(48000 * 5) };
    for (size_t i = 0; i < x.l.size(); ++i)
        x.l[i] = x.r[i] = (float) (0.25 * std::sin(2 * kPi * 220 * (double) i / fs) * std::min(1.0, (double) i / 24000));
    for (size_t i = 0; i < x.l.size(); i += 480)
    {
        if (i == 48000 * 3)
            change(p);
        e.setParams(p);
        e.process(x.l.data() + i, x.r.data() + i, 480);
    }
    const double w = 2 * kPi * 6000 / fs, cw = std::cos(w), al = std::sin(w) / std::sqrt(2.0), a0 = 1 + al;
    Signal y = x.l;
    for (int pass = 0; pass < 3; ++pass)
    {
        double z1 = 0, z2 = 0;
        for (auto& s : y)
        {
            const double in = s, b = (1 + cw) / 2 / a0, out = b * in + z1;
            z1 = -2 * b * in + 2 * cw / a0 * out + z2;
            z2 = b * in - (1 - al) / a0 * out;
            s = (float) out;
        }
    }
    double peak = 0;
    for (size_t i = 48000 * 2; i < y.size(); ++i)
        peak = std::max(peak, (double) std::abs(y[i]));
    return 20 * std::log10(peak + 1e-9) - rmsDb(x.l, 48000 * 2, 48000 * 3);
}

void noClicks()
{
    std::printf("No clicks while things change\n");
    const std::pair<const char*, std::function<void(Params&)>> changes[] = {
        { "nothing", [](Params&) {} },
        { "type", [](Params& p) { p.type = Type::room; } },
        { "size", [](Params& p) { p.size = 0.9; } },
        { "type to room, then its size", [](Params& p) { p.type = Type::room; p.size = 0.2; } },
        { "decay", [](Params& p) { p.decay = 20; } },
        { "pre-delay", [](Params& p) { p.preDelay = 0.2; } },
        { "diffusion", [](Params& p) { p.diffusion = 0; } },
        { "modulation", [](Params& p) { p.modulation = 1; } },
        { "decay ratios", [](Params& p) { p.lowRatio = 0.2; p.highRatio = 0.1; } },
        { "range low", [](Params& p) { p.rangeLowHz = 400; } },
        { "range high", [](Params& p) { p.rangeHighHz = 1500; } },
        { "range low, just past its end", [](Params& p) { p.rangeLowHz = 21; } },
        { "ducking", [](Params& p) { p.ducking = 1; } },
        { "width", [](Params& p) { p.width = 0; } },
        { "mix", [](Params& p) { p.mix = 0; } },
        { "freeze", [](Params& p) { p.freeze = true; } },
    };
    for (const auto& c : changes)
    {
        const double db = clickDb(c.second);
        check(db < -40, std::string(c.first) + fmt(": %.0f dB", db));
    }
    for (double size : { 0.0, 1.0 })
    {
        const double db = clickDb([size](Params& p) { p.size = size; }, Type::room);
        check(db < -40, fmt("Room to size %.0f: %.0f dB", size, db));
    }
}

void blocksAndReset()
{
    std::printf("Block sizes, reset, mono\n");
    Params p;
    p.modulation = 1;
    p.mix = 0.5;
    const Stereo x = noise(48000, 0.1f);
    Stereo out[2];
    int i = 0;
    for (int block : { 32, 1024 })
    {
        Engine e;
        e.setParams(p);
        e.prepare(48000);
        out[i++] = run(e, x, block);
    }
    check(out[0].l == out[1].l && out[0].r == out[1].r, "blocks of 32 and 1024 give the same output");

    Engine e;
    e.setParams(p);
    e.prepare(48000);
    const Stereo a = run(e, x);
    e.reset();
    const Stereo b = run(e, x);
    check(a.l == b.l && a.r == b.r, "after reset the same input gives the same output");
    e.reset();
    const Stereo silent = run(e, { Signal(48000), Signal(48000) });
    check(energy(silent.l, 0, 48000) == 0.0, "after reset silence stays silent");

    for (int odd : { 1, 7, 333 })
    {
        e.reset();
        const Stereo y = run(e, x, odd);
        check(std::abs(rmsDb(y.l, 24000, 48000) - rmsDb(a.l, 24000, 48000)) < 0.5, fmt("blocks of %.0f are as loud", odd));
    }
}

// --- listening examples ---------------------------------------------------------------------------------------

Stereo readWav(const char* path, double& fs)
{
    std::ifstream f(path, std::ios::binary);
    std::vector<char> d((std::istreambuf_iterator<char>(f)), {});
    Stereo x;
    uint16_t format = 0, channels = 0, bits = 0;
    for (size_t p = 12; p + 8 <= d.size();)
    {
        uint32_t size;
        std::memcpy(&size, d.data() + p + 4, 4);
        const char* body = d.data() + p + 8;
        if (std::memcmp(d.data() + p, "fmt ", 4) == 0)
        {
            uint32_t rate;
            std::memcpy(&format, body, 2);
            std::memcpy(&channels, body + 2, 2);
            std::memcpy(&rate, body + 4, 4);
            std::memcpy(&bits, body + 14, 2);
            fs = rate;
        }
        else if (std::memcmp(d.data() + p, "data", 4) == 0)
        {
            size = (uint32_t) std::min((size_t) size, d.size() - p - 8);
            const size_t bytes = bits / 8u, frames = size / (bytes * channels);
            for (size_t i = 0; i < frames; ++i)
                for (size_t c = 0; c < 2; ++c)
                {
                    const char* s = body + (i * channels + std::min<size_t>(c, channels - 1u)) * bytes;
                    float v = 0;
                    if (bits == 32 && format != 1)
                        std::memcpy(&v, s, 4);
                    else
                    {
                        int32_t k = 0;
                        std::memcpy((char*) &k + 4 - bytes, s, bytes);
                        v = (float) (k / 2147483648.0);
                    }
                    (c == 0 ? x.l : x.r).push_back(v);
                }
        }
        p += 8 + size + (size & 1);
    }
    return x;
}

void writeWav(const std::string& path, const Stereo& x, double fs)
{
    std::ofstream f(path, std::ios::binary);
    auto u32 = [&f](uint32_t v) { f.write((const char*) &v, 4); };
    auto u16 = [&f](uint16_t v) { f.write((const char*) &v, 2); };
    const uint32_t bytes = (uint32_t) x.l.size() * 6;
    f << "RIFF"; u32(36 + bytes); f << "WAVEfmt "; u32(16); u16(1); u16(2);
    u32((uint32_t) fs); u32((uint32_t) fs * 6); u16(6); u16(24); f << "data"; u32(bytes);
    for (size_t i = 0; i < x.l.size(); ++i)
        for (float v : { x.l[i], x.r[i] })
        {
            const int32_t k = (int32_t) std::lround(std::clamp(v, -1.0f, 1.0f) * 8388607.0f);
            f.write((const char*) &k, 3);
        }
}

// PlainReverbTests --render <out.wav> <in.wav> [name=value ...]: names are those of Params; seconds=, tail=, gain=
int render(int argc, char** argv)
{
    double fs = 48000, seconds = 1e9, tail = 4, gain = 1, freezeAt = -1, spacePan = -1;
    Stereo x = readWav(argv[3], fs);
    Params p;
    for (int i = 4; i < argc; ++i)
    {
        const std::string a = argv[i];
        const auto eq = a.find('=');
        const std::string k = a.substr(0, eq);
        const double v = std::atof(a.c_str() + eq + 1);
        if (k == "type") p.type = (Type) (int) v;
        else if (k == "decay") p.decay = v;
        else if (k == "size") p.size = v;
        else if (k == "preDelay") p.preDelay = v;
        else if (k == "diffusion") p.diffusion = v;
        else if (k == "modulation") p.modulation = v;
        else if (k == "width") p.width = v;
        else if (k == "lowRatio") p.lowRatio = v;
        else if (k == "lowHz") p.lowHz = v;
        else if (k == "highRatio") p.highRatio = v;
        else if (k == "highHz") p.highHz = v;
        else if (k == "rangeLow") p.rangeLowHz = v;
        else if (k == "rangeHigh") p.rangeHighHz = v;
        else if (k == "ducking") p.ducking = v;
        else if (k == "mix") p.mix = v;
        else if (k == "freezeAt") freezeAt = v;
        else if (k == "spacePan") spacePan = v; // SpacePan's own settings instead, at this mix
        else if (k == "seconds") seconds = v;
        else if (k == "tail") tail = v;
        else if (k == "gain") gain = v;
        else { std::printf("unknown: %s\n", k.c_str()); return 1; }
    }
    const size_t keep = std::min(x.l.size(), (size_t) (seconds * fs)), fade = (size_t) (0.02 * fs);
    for (auto* c : { &x.l, &x.r })
    {
        c->resize(keep);
        for (size_t i = 0; i < std::min(fade, keep); ++i)
            (*c)[keep - 1 - i] *= (float) i / (float) fade;
        c->resize(keep + (size_t) (tail * fs), 0.0f);
    }
    Engine e;
    e.setParams(p);
    e.prepare(fs);
    float peak = 0;
    if (spacePan >= 0)
        x = throughSpacePan(x, fs, spacePan);
    else
    for (size_t i = 0; i < x.l.size(); i += 256)
    {
        p.freeze = freezeAt >= 0 && (double) i / fs >= freezeAt;
        e.setParams(p);
        e.process(x.l.data() + i, x.r.data() + i, (int) std::min<size_t>(256, x.l.size() - i));
    }
    for (size_t i = 0; i < x.l.size(); ++i)
    {
        const float out = (float) (gain * std::min(1.0, (double) (x.l.size() - i) / (0.5 * fs)));
        x.l[i] *= out;
        x.r[i] *= out;
        peak = std::max({ peak, std::abs(x.l[i]), std::abs(x.r[i]) });
    }
    writeWav(argv[2], x, fs);
    std::printf("%s  %.0f Hz  %.1f s  peak %.1f dB\n", argv[2], fs, (double) x.l.size() / fs, 20 * std::log10(peak + 1e-9));
    return 0;
}

} // namespace

int main(int argc, char** argv)
{
#if defined(_M_X64) || defined(__SSE2__)
    _mm_setcsr(_mm_getcsr() | 0x8040); // denormals to zero, as in a host
#endif
    if (argc > 1 && std::strcmp(argv[1], "--measure") == 0)
    {
        measure();
        return 0;
    }
    if (argc > 3 && std::strcmp(argv[1], "--render") == 0)
        return render(argc, argv);

    // Named tests only, or every test but the named ones after --except
    const std::pair<const char*, void (*)()> tests[] = {
        { "DecayTimes", decayTimes }, { "TailQuality", tailQuality }, { "Levels", levels }, { "Longest", longest }, { "FreezeHolds", freezeHolds },
        { "FreezeLetsGo", freezeLetsGo }, { "DryAndDuck", dryAndDuck }, { "Range", rangeIsKept }, { "NoClicks", noClicks }, { "BlocksAndReset", blocksAndReset },
    };
    const bool except = argc > 1 && std::strcmp(argv[1], "--except") == 0;
    int ran = 0;
    for (const auto& t : tests)
    {
        bool named = false;
        for (int i = except ? 2 : 1; i < argc; ++i)
            named = named || std::strcmp(argv[i], t.first) == 0;
        if (argc == 1 || named != except)
        {
            t.second();
            ++ran;
        }
    }
    if (ran == 0)
    {
        std::puts("no such test");
        return 1;
    }
    std::printf(failures == 0 ? "\nAll checks passed\n" : "\n%d checks FAILED\n", failures);
    return failures != 0;
}
