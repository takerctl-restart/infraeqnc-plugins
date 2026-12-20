// Checks the engine against the behaviour the plugin promises:
//  - the pre-emphasis before the clippers and the de-emphasis after them
//    cancel exactly,
//  - the 16x oversampling filter passes up to 20 kHz and stops what could fold
//    back into the audible band,
//  - the cabinet keeps the top end: 8 kHz no more than 4 dB below 1 kHz,
//    10 kHz at -3 dB +-1 dB,
//  - full gain gives at least 20 % THD,
//  - a 5 kHz tone folds back less than -80 dB,
//  - splitting into three bands lowers the intermodulation of two notes by at
//    least 6 dB compared with clipping the whole band at once,
//  - a power chord has its non-harmonic content in 5..12 kHz at least 40 dB
//    below the harmonics there, also with Lead Boost at +12 dB,
//  - Lead Boost lifts its centre by 1.5 times its value when nothing clips,
//    and by at least 8 dB of +12 dB at Gain 36 dB,
//  - Width never changes left plus right, so the mono sum below 150 Hz stays
//    within 0.5 dB, Width 0 gives identical channels and Width 100 % pulls
//    them apart (correlation below 0.9),
//  - the gate silences noise below its threshold, lets a played note through
//    unchanged, and opens without a click when it is turned off while closed,
//  - random automation stays finite.
//
// Every measurement uses tones on exact FFT bins and a rectangular window over
// a steady-state stretch, so harmonics, intermodulation and aliases each land
// on known bins without leakage.
//
// Run with --render <folder> to also write listening examples as WAV files.

#include "DriveEngine.h"

#include <chrono>
#include <complex>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#include <vector>

using namespace drive;

namespace {

int failures = 0;
constexpr double kFs = 48000.0;

void check(bool ok, const char* name, const std::string& detail)
{
    std::printf("[%s] %s  %s\n", ok ? "PASS" : "FAIL", name, detail.c_str());
    if (!ok)
        ++failures;
}

std::string fmt(const char* f, double a, double b = 0, double c = 0, double d = 0)
{
    char buf[256];
    std::snprintf(buf, sizeof buf, f, a, b, c, d);
    return buf;
}

double toDb(double power) { return 10.0 * std::log10(std::max(power, 1e-30)); }

struct Stereo
{
    std::vector<float> l, r;
};

Stereo run(const Params& p, const std::vector<float>& in, int block = 256)
{
    DriveEngine eng;
    eng.prepare(kFs);
    eng.setParams(p);
    const size_t n = in.size();
    Stereo out { std::vector<float>(n), std::vector<float>(n) };
    for (size_t pos = 0; pos < n; pos += (size_t) block)
    {
        const int len = (int) std::min((size_t) block, n - pos);
        eng.process(in.data() + pos, nullptr, out.l.data() + pos, out.r.data() + pos, len);
    }
    return out;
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
        const std::complex<double> wl = std::polar(1.0, -2.0 * kPi / (double) len);
        for (size_t i = 0; i < n; i += len)
        {
            std::complex<double> w = 1.0;
            for (size_t k = 0; k < len / 2; ++k)
            {
                const auto u = a[i + k], v = a[i + k + len / 2] * w;
                a[i + k] = u + v;
                a[i + k + len / 2] = u - v;
                w *= wl;
            }
        }
    }
}

// Power per bin of x[start .. start + n), rectangular window.
std::vector<double> spectrum(const std::vector<float>& x, size_t start, size_t n)
{
    std::vector<std::complex<double>> a(n);
    for (size_t i = 0; i < n; ++i)
        a[i] = x[start + i];
    fft(a);
    std::vector<double> p(n / 2);
    for (size_t i = 0; i < n / 2; ++i)
        p[i] = std::norm(a[i]);
    return p;
}

// Sum of tones on exact bins, constant for the whole signal.
std::vector<float> tones(const std::vector<std::pair<size_t, double>>& binsAmp, size_t fftSize, size_t len)
{
    std::vector<float> x(len);
    for (size_t i = 0; i < len; ++i)
    {
        double s = 0.0;
        for (auto [bin, amp] : binsAmp)
            s += amp * std::sin(2.0 * kPi * (double) bin * (double) (i % fftSize) / (double) fftSize + 0.3 * (double) bin);
        x[i] = (float) s;
    }
    return x;
}

double binHz(size_t bin, size_t n) { return (double) bin * kFs / (double) n; }

std::complex<double> response(const std::vector<double>& ir, double f)
{
    std::complex<double> sum = 0;
    const double w = -2.0 * kPi * f / kFs;
    for (size_t i = 0; i < ir.size(); ++i)
        sum += ir[i] * std::polar(1.0, w * (double) i);
    return sum;
}

double rms(const std::vector<float>& x, size_t from)
{
    double s = 0.0;
    for (size_t i = from; i < x.size(); ++i)
        s += (double) x[i] * x[i];
    return std::sqrt(s / (double) (x.size() - from));
}

// ------------------------------------------------------------ guitar source

// Karplus-Strong plucked string with a pick attack and optional palm mute.
void pluck(std::vector<float>& out, double hz, double startSec, double durSec, double amp, bool muted, std::mt19937& rng)
{
    std::uniform_real_distribution<double> uni(-1.0, 1.0);
    const double period = kFs / hz;
    const int len = (int) period + 3;
    std::vector<double> buf((size_t) len * 2 + 8, 0.0);
    const size_t size = buf.size();
    // Pick: noise, softened by a one-pole low-pass.
    double lp = 0.0;
    for (int i = 0; i < len; ++i)
    {
        lp += 0.5 * (uni(rng) - lp);
        buf[(size_t) i] = lp * amp;
    }
    const double decay = muted ? 0.985 : 0.9985;
    const double damp = muted ? 0.35 : 0.5; // weight of the newer sample in the loop filter
    const size_t s0 = (size_t) (startSec * kFs);
    const size_t n = (size_t) (durSec * kFs);
    size_t w = (size_t) len;
    // The two-tap loop filter adds (1 - damp) samples of delay.
    const double loop = period - (1.0 - damp);
    const double frac = loop - std::floor(loop);
    const size_t ip = (size_t) std::floor(loop);
    for (size_t i = 0; i < n && s0 + i < out.size(); ++i)
    {
        const double a = buf[(w + size - ip) % size];
        const double b = buf[(w + size - ip - 1) % size];
        const double c = buf[(w + size - ip - 2) % size];
        const double d = a + frac * (b - a);
        const double e = b + frac * (c - b);
        const double y = decay * (damp * d + (1.0 - damp) * e);
        buf[w % size] = y;
        w = (w + 1) % size;
        // Fade out at the end of the note.
        const double fade = i + 2000 > n ? (double) (n - i) / 2000.0 : 1.0;
        out[s0 + i] += (float) (y * fade);
    }
}

std::vector<float> guitarDi()
{
    std::mt19937 rng(7);
    std::vector<float> x((size_t) (14.0 * kFs), 0.0f);
    auto midi = [](int note) { return 440.0 * std::pow(2.0, (note - 69) / 12.0); };
    // 1. Palm-muted E5 power chord, eighth notes at 120 bpm, then let it ring.
    for (int i = 0; i < 12; ++i)
        for (int s : { 40, 47, 52 })
            pluck(x, midi(s), i * 0.25 + (s - 40) * 0.002, 0.24, 0.5, true, rng);
    for (int s : { 40, 47, 52 })
        pluck(x, midi(s), 3.0 + (s - 40) * 0.003, 1.9, 0.5, false, rng);
    // 2. Open E major, then A major, strummed 12 ms per string.
    int k = 0;
    for (int s : { 40, 47, 52, 56, 59, 64 })
        pluck(x, midi(s), 5.0 + 0.012 * k++, 2.4, 0.4, false, rng);
    k = 0;
    for (int s : { 45, 52, 57, 61, 64 })
        pluck(x, midi(s), 7.5 + 0.012 * k++, 2.4, 0.4, false, rng);
    // 3. Single-note line on the high strings.
    const int line[] = { 64, 67, 69, 71, 74, 76, 74, 71 };
    for (int i = 0; i < 8; ++i)
        pluck(x, midi(line[i]), 10.0 + i * 0.4, i == 7 ? 1.8 : 0.42, 0.55, false, rng);
    float peak = 0.0f;
    for (float v : x)
        peak = std::max(peak, std::abs(v));
    for (float& v : x)
        v *= 0.5f / peak; // -6 dBFS peak
    return x;
}

void writeWav(const std::string& path, const Stereo& s)
{
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f)
    {
        std::printf("cannot write %s\n", path.c_str());
        return;
    }
    const uint32_t frames = (uint32_t) s.l.size();
    const uint32_t dataBytes = frames * 2 * 3;
    auto u32 = [f](uint32_t v) { std::fwrite(&v, 4, 1, f); };
    auto u16 = [f](uint16_t v) { std::fwrite(&v, 2, 1, f); };
    std::fwrite("RIFF", 1, 4, f);
    u32(36 + dataBytes);
    std::fwrite("WAVEfmt ", 1, 8, f);
    u32(16);
    u16(1);
    u16(2);
    u32((uint32_t) kFs);
    u32((uint32_t) kFs * 6);
    u16(6);
    u16(24);
    std::fwrite("data", 1, 4, f);
    u32(dataBytes);
    for (uint32_t i = 0; i < frames; ++i)
        for (float v : { s.l[i], s.r[i] })
        {
            const int32_t q = (int32_t) std::lround(std::clamp(v, -1.0f, 1.0f) * 8388607.0f);
            const uint8_t b[3] = { (uint8_t) (q & 0xff), (uint8_t) ((q >> 8) & 0xff), (uint8_t) ((q >> 16) & 0xff) };
            std::fwrite(b, 1, 3, f);
        }
    std::fclose(f);
    float peak = 0.0f;
    for (size_t i = 0; i < s.l.size(); ++i)
        peak = std::max({ peak, std::abs(s.l[i]), std::abs(s.r[i]) });
    std::printf("wrote %s  (peak %.1f dBFS, rms %.1f dBFS)\n", path.c_str(), 20.0 * std::log10(peak + 1e-20),
                20.0 * std::log10(rms(s.l, 0) + 1e-20));
}

// A typical guitar cabinet: the same output, then 24 dB/oct from 5 kHz.
Stereo genericCab(Stereo s)
{
    for (auto* ch : { &s.l, &s.r })
    {
        Biquad a, b;
        a.setLowPass(5000.0, kFs);
        b.setLowPass(5000.0, kFs);
        for (float& v : *ch)
            v = (float) b.process(a.process(v));
    }
    return s;
}

// ------------------------------------------------------------ tests

void testEmphasis()
{
    Biquad pre, post;
    pre.setHighShelf(kEmphasisHz, -kEmphasisDb, kFs);
    post.setHighShelf(kEmphasisHz, kEmphasisDb, kFs);
    std::vector<double> ir(4096);
    for (size_t i = 0; i < ir.size(); ++i)
        ir[i] = post.process(pre.process(i == 0 ? 1.0 : 0.0));
    double worst = 0.0;
    for (double f = 20.0; f <= 20000.0; f *= 1.05)
        worst = std::max(worst, std::abs(20.0 * std::log10(std::abs(response(ir, f)))));
    Biquad shelf;
    shelf.setHighShelf(kEmphasisHz, -kEmphasisDb, kFs);
    std::vector<double> irPre(4096);
    for (size_t i = 0; i < irPre.size(); ++i)
        irPre[i] = shelf.process(i == 0 ? 1.0 : 0.0);
    check(worst < 0.001, "pre- and de-emphasis cancel",
          fmt("max deviation %.5f dB; pre-emphasis at 1k/5k/10k: %.2f / %.2f / %.2f dB", worst,
              20.0 * std::log10(std::abs(response(irPre, 1000.0))), 20.0 * std::log10(std::abs(response(irPre, 5000.0))),
              20.0 * std::log10(std::abs(response(irPre, 10000.0)))));
}

void testOversampler()
{
    Oversampler16 os;
    const auto& h = os.kernel();
    auto mag = [&](double f) { // f in Hz at the base rate 48 kHz
        std::complex<double> s = 0;
        const double w = -2.0 * kPi * f / (kFs * Oversampler16::kFactor);
        for (size_t i = 0; i < h.size(); ++i)
            s += h[i] * std::polar(1.0, w * (double) i);
        return std::abs(s);
    };
    double ripple = 0.0;
    for (double f = 20.0; f <= 20000.0; f += 50.0)
        ripple = std::max(ripple, std::abs(20.0 * std::log10(mag(f))));
    double stop = -400.0;
    for (double f = 27500.0; f <= kFs * Oversampler16::kFactor / 2; f += 25.0)
        stop = std::max(stop, 20.0 * std::log10(mag(f) + 1e-20));
    check(ripple < 0.05 && stop < -85.0, "oversampling filter",
          fmt("passband 20 Hz..20 kHz within %.3f dB per pass, worst above 27.5 kHz %.1f dB, -3 dB at %.0f Hz",
              ripple, stop, [&] { double f = 18000.0; while (mag(f) > 0.7071) f += 10.0; return f; }()));
    check(Oversampler16::kLatency == 40, "latency", fmt("%.0f samples", Oversampler16::kLatency));
}

void testCab()
{
    auto measure = [](double cab, double hiCut) {
        ToneStack t;
        t.prepare(kFs);
        Params p;
        p.mudDb = 0.0;
        p.presenceDb = 0.0;
        p.airDb = 0.0;
        p.hiCutHz = hiCut;
        t.update(p, cab);
        std::vector<double> ir(16384);
        for (size_t i = 0; i < ir.size(); ++i)
            ir[i] = t.process(i == 0 ? 1.0 : 0.0);
        // Divide out the de-emphasis shelf, which belongs to the clipping, not the cabinet.
        Biquad shelf;
        shelf.setHighShelf(kEmphasisHz, kEmphasisDb, kFs);
        std::vector<double> irShelf(16384);
        for (size_t i = 0; i < irShelf.size(); ++i)
            irShelf[i] = shelf.process(i == 0 ? 1.0 : 0.0);
        return [ir, irShelf](double f) {
            return 20.0 * std::log10(std::abs(response(ir, f)) / std::abs(response(irShelf, f)));
        };
    };
    const auto cab = measure(1.0, 10000.0);
    const double ref = cab(1000.0);
    const double at8 = cab(8000.0) - ref, at10 = cab(10000.0) - ref;
    std::string curve;
    for (double f : { 80.0, 100.0, 200.0, 400.0, 1000.0, 2500.0, 5000.0, 8000.0, 10000.0, 12000.0, 16000.0 })
        curve += fmt("%.0f:%+.1f ", f, cab(f) - ref);
    check(at8 >= -4.0 && std::abs(at10 + 3.0) <= 1.0, "cabinet keeps the top end",
          fmt("re 1 kHz: 8 kHz %+.2f dB, 10 kHz %+.2f dB", at8, at10) + "  [" + curve + "]");

    // The same against the typical cabinet (5 kHz, 24 dB/oct).
    Biquad a, b;
    a.setLowPass(5000.0, kFs);
    b.setLowPass(5000.0, kFs);
    std::vector<double> ir(8192);
    for (size_t i = 0; i < ir.size(); ++i)
        ir[i] = b.process(a.process(i == 0 ? 1.0 : 0.0));
    const auto gen = [&](double f) { return 20.0 * std::log10(std::abs(response(ir, f))); };
    std::printf("       typical cabinet re 1 kHz: 8 kHz %+.1f dB, 10 kHz %+.1f dB\n", gen(8000.0) - gen(1000.0),
                gen(10000.0) - gen(1000.0));
}

void testThd()
{
    const size_t n = 1 << 16;
    const size_t bin = 1365; // 999.76 Hz
    const auto x = tones({ { bin, 0.25 } }, n, n + 24000); // -12 dBFS
    for (double gain : { 66.0, 36.0, 12.0 })
    {
        Params p;
        p.gainDb = gain;
        const auto y = run(p, x);
        const auto s = spectrum(y.l, 24000, n);
        double harm = 0.0;
        for (size_t k = 2; k * bin < n / 2; ++k)
            harm += s[k * bin];
        const double thd = std::sqrt(harm / s[bin]);
        if (gain == 66.0)
            check(thd >= 0.2, "THD at full gain", fmt("Gain 66 dB, 1 kHz at -12 dBFS: THD %.1f %%", 100.0 * thd));
        else
            std::printf("       Gain %.0f dB: THD %.1f %%\n", gain, 100.0 * thd);
    }
}

void testAliasing()
{
    const size_t n = 1 << 16;
    const size_t bin = 6827; // 5000.2 Hz
    const auto x = tones({ { bin, 0.25 } }, n, n + 24000);
    for (double gain : { 66.0, 36.0 })
    {
        Params p;
        p.gainDb = gain;
        p.highDb = 0.0; // the hardest case: the high band at full drive
        const auto y = run(p, x);
        const auto s = spectrum(y.l, 24000, n);
        const size_t lo = (size_t) (20.0 / kFs * n), hi = (size_t) (20000.0 / kFs * n);
        double total = 0.0, alias = 0.0;
        for (size_t i = lo; i <= hi; ++i)
        {
            total += s[i];
            if (i % bin != 0)
                alias += s[i];
        }
        const double db = toDb(alias / total);
        if (gain == 66.0)
            check(db < -80.0, "aliasing of 5 kHz", fmt("Gain 66 dB, High Drive 0 dB: folded-back power %.1f dB", db));
        else
            std::printf("       Gain 36 dB: folded-back power %.1f dB\n", db);
    }
}

void testImd()
{
    const size_t n = 1 << 18;
    const size_t b1 = 450, b2 = 1134; // 82.40 Hz (E2), 207.64 Hz (G#3)
    const size_t grid = 18;           // gcd: every intermodulation product lands on a multiple
    const auto x = tones({ { b1, 0.125 }, { b2, 0.125 } }, n, n + 48000);
    auto imd = [&](bool multiband) {
        Params p;
        p.multiband = multiband;
        const auto y = run(p, x);
        const auto s = spectrum(y.l, 48000, n);
        const size_t lo = (size_t) (20.0 / kFs * n), hi = (size_t) (20000.0 / kFs * n);
        double total = 0.0, prod = 0.0;
        for (size_t i = lo; i <= hi; ++i)
        {
            total += s[i];
            if (i % grid == 0 && i % b1 != 0 && i % b2 != 0)
                prod += s[i];
        }
        return toDb(prod / total);
    };
    const double multi = imd(true), single = imd(false);
    check(single - multi >= 6.0, "three bands reduce intermodulation",
          fmt("E2 82.4 Hz + G#3 207.6 Hz at -18 dBFS each, Gain 36 dB: IMD %.1f dB (three bands) vs %.1f dB (one band)",
              multi, single));
}

void testFizz()
{
    const size_t n = 1 << 18;
    const size_t f0 = 225; // 41.20 Hz; the chord is 2:3:4 of it (E2, B2, E3 in just intonation)
    const auto x = tones({ { 2 * f0, 0.125 }, { 3 * f0, 0.125 }, { 4 * f0, 0.125 } }, n, n + 48000);
    for (double lead : { 0.0, 12.0 })
        for (double gain : { 36.0, 66.0 })
        {
            Params p;
            p.gainDb = gain;
            p.leadDb = lead;
            const auto y = run(p, x);
            const auto s = spectrum(y.l, 48000, n);
            const size_t lo = (size_t) (5000.0 / kFs * n), hi = (size_t) (12000.0 / kFs * n);
            double harm = 0.0, other = 0.0;
            for (size_t i = lo; i <= hi; ++i)
                (i % f0 == 0 ? harm : other) += s[i];
            const double db = toDb(other / harm);
            check(db <= -40.0, "fizz of a power chord",
                  fmt("Gain %.0f dB, Lead Boost %.0f dB: non-harmonic vs harmonic in 5..12 kHz %.1f dB", gain, lead, db));
        }
}

void testLead()
{
    // Undistorted: the bell before the clipping (half) and after it (full) add up.
    {
        const size_t n = 1 << 16;
        const size_t bin = 2731; // 2000.2 Hz
        const auto x = tones({ { bin, 0.001 } }, n, n + 24000); // -60 dBFS
        auto level = [&](double leadDb, double hz) {
            Params p;
            p.gainDb = 0.0;
            p.leadDb = leadDb;
            p.leadHz = hz;
            return toDb(spectrum(run(p, x).l, 24000, n)[bin]);
        };
        const double rise = level(12.0, 2000.0) - level(0.0, 2000.0);
        const double expected = 12.0 * (1.0 + kLeadPreShare);
        check(std::abs(rise - expected) <= 0.5, "Lead Boost without distortion",
              fmt("Gain 0 dB, Lead Boost +12 dB at 2 kHz: +%.2f dB at 2 kHz (expected +%.1f dB)", rise, expected));
    }
    // Distorted: the 1.8..2.2 kHz part of a power chord.
    {
        const size_t n = 1 << 18;
        const size_t f0 = 225;
        const auto x = tones({ { 2 * f0, 0.125 }, { 3 * f0, 0.125 }, { 4 * f0, 0.125 } }, n, n + 48000);
        auto band = [&](double leadDb) {
            Params p;
            p.leadDb = leadDb;
            const auto s = spectrum(run(p, x).l, 48000, n);
            double sum = 0.0;
            for (size_t i = (size_t) (1800.0 / kFs * n); i <= (size_t) (2200.0 / kFs * n); ++i)
                sum += s[i];
            return toDb(sum);
        };
        const double rise = band(12.0) - band(0.0);
        check(rise >= 8.0, "Lead Boost with distortion",
              fmt("Gain 36 dB, Lead Boost +12 dB at 2 kHz: 1.8..2.2 kHz of a power chord +%.1f dB", rise));
    }
}

void testWidth()
{
    const auto di = guitarDi();
    Params p0, p1;
    p0.width = 0.0;
    p1.width = 1.0;
    const auto a = run(p0, di), b = run(p1, di);
    bool same = true;
    for (size_t i = 0; i < a.l.size(); ++i)
        same = same && a.l[i] == a.r[i];
    check(same, "Width 0 gives identical channels", "");

    // Mono sums, low-passed at 150 Hz (24 dB/oct).
    auto lowSum = [](const Stereo& s) {
        Biquad f1, f2;
        f1.setLowPass(150.0, kFs);
        f2.setLowPass(150.0, kFs);
        std::vector<float> m(s.l.size());
        for (size_t i = 0; i < m.size(); ++i)
            m[i] = (float) f2.process(f1.process((double) s.l[i] + s.r[i]));
        return m;
    };
    const double la = rms(lowSum(a), 4800), lb = rms(lowSum(b), 4800);
    const double diffDb = 20.0 * std::log10(lb / la);
    double num = 0, da = 0, db = 0;
    for (size_t i = 0; i < b.l.size(); ++i)
    {
        num += (double) b.l[i] * b.r[i];
        da += (double) b.l[i] * b.l[i];
        db += (double) b.r[i] * b.r[i];
    }
    const double corr = num / std::sqrt(da * db);
    check(std::abs(diffDb) <= 0.5, "mono sum below 150 Hz at Width 100 %",
          fmt("level change %+.3f dB", diffDb));
    check(corr < 0.9, "Width 100 % spreads left and right apart", fmt("left-right correlation %.2f (limit 0.9)", corr));
}

void testGate()
{
    std::mt19937 rng(1);
    std::normal_distribution<float> nd(0.0f, 1.0f);
    std::vector<float> noise((size_t) kFs);
    for (float& v : noise)
        v = 0.000316f * nd(rng); // -70 dBFS rms
    Params on, off;
    on.gateDb = -50.0;
    const double yOn = rms(run(on, noise).l, 24000), yOff = rms(run(off, noise).l, 24000);
    check(20.0 * std::log10(yOn + 1e-20) < -100.0, "gate silences noise",
          fmt("-70 dBFS noise: %.1f dBFS with Gate -50 dB, %.1f dBFS with the gate off",
              20.0 * std::log10(yOn + 1e-20), 20.0 * std::log10(yOff + 1e-20)));

    // A note well above the threshold passes as if there were no gate
    const auto di = guitarDi();
    const double pOn = rms(run(on, di).l, 4800), pOff = rms(run(off, di).l, 4800);
    const double passDb = 20.0 * std::log10(pOn / pOff);
    check(std::abs(passDb) < 0.5, "gate lets a played note through", fmt("level with Gate -50 dB vs off: %+.2f dB", passDb));

    // Turning the gate off while it is closed opens it smoothly: a quiet 1 kHz tone below the threshold,
    // Gate -30 dB, then Off. High-passed output around the switch vs the steady tone after it.
    {
        const size_t n = (size_t) kFs, sw = n / 2;
        std::vector<float> x(n), l(n), r(n);
        for (size_t i = 0; i < n; ++i)
            x[i] = (float) (0.01 * std::sin(2.0 * kPi * 1000.0 * (double) i / kFs)); // -40 dBFS
        Params closed, open;
        closed.gainDb = open.gainDb = 0.0;
        closed.gateDb = -30.0;
        DriveEngine eng;
        eng.prepare(kFs);
        for (size_t pos = 0; pos < n; pos += 64)
        {
            eng.setParams(pos < sw ? closed : open);
            eng.process(x.data() + pos, nullptr, l.data() + pos, r.data() + pos, (int) std::min<size_t>(64, n - pos));
        }
        Biquad h1, h2;
        h1.setHighPass(6000.0, kFs);
        h2.setHighPass(6000.0, kFs);
        double around = 0.0, steady = 0.0;
        for (size_t i = 0; i < n; ++i)
        {
            const double y = std::abs(h2.process(h1.process(l[i])));
            if (i >= sw && i < sw + 960) around = std::max(around, y);
            if (i >= sw + 4800 && i < sw + 14400) steady = std::max(steady, y);
        }
        const double ratio = around / std::max(steady, 1e-12);
        check(ratio < 3.0, "turning a closed gate off has no click",
              fmt("high-passed peak around the switch %.1fx the steady tone's (limit 3)", ratio));
    }
}

void testRandom()
{
    std::mt19937 rng(11);
    std::uniform_real_distribution<double> u(0.0, 1.0);
    const auto di = guitarDi();
    DriveEngine eng;
    eng.prepare(kFs);
    std::vector<float> l(di.size()), r(di.size());
    bool ok = true;
    float peak = 0.0f;
    for (size_t pos = 0; pos < di.size(); pos += 97)
    {
        Params p;
        p.gainDb = 66.0 * u(rng);
        p.tightHz = 40.0 + 210.0 * u(rng);
        p.lowDb = -24.0 + 36.0 * u(rng);
        p.midDb = -24.0 + 36.0 * u(rng);
        p.highDb = -24.0 + 36.0 * u(rng);
        p.harmonics = u(rng);
        p.mudDb = -8.0 * u(rng);
        p.presenceDb = -6.0 + 12.0 * u(rng);
        p.leadDb = 12.0 * u(rng);
        p.leadHz = 1000.0 + 3000.0 * u(rng);
        p.hiCutHz = 6000.0 + 10000.0 * u(rng);
        p.airDb = 6.0 * u(rng);
        p.cab = u(rng) > 0.5;
        p.width = u(rng);
        p.gateDb = -80.0 + 50.0 * u(rng);
        p.outputDb = -24.0 + 36.0 * u(rng);
        eng.setParams(p);
        const int len = (int) std::min<size_t>(97, di.size() - pos);
        eng.process(di.data() + pos, nullptr, l.data() + pos, r.data() + pos, len);
    }
    for (size_t i = 0; i < l.size(); ++i)
    {
        ok = ok && std::isfinite(l[i]) && std::isfinite(r[i]);
        peak = std::max({ peak, std::abs(l[i]), std::abs(r[i]) });
    }
    check(ok && peak < 20.0f, "random automation stays finite", fmt("peak %.2f (Output up to +12 dB)", peak));
}

// High-passed (6 kHz, two sections) peak of x in [from, to), in dB re amp: a click is broadband, a steady tone is not
double clickDb(const std::vector<float>& x, size_t from, size_t to, double amp, double fs)
{
    Biquad h1, h2;
    h1.setHighPass(6000.0, fs);
    h2.setHighPass(6000.0, fs);
    double m = 0.0;
    for (size_t i = 0; i < to; ++i)
    {
        const double y = std::abs(h2.process(h1.process(x[i])));
        if (i >= from) m = std::max(m, y);
    }
    return 20.0 * std::log10(m / amp + 1e-12);
}

void testStereoInPlaceAndRates()
{
    const auto di = guitarDi();
    // Stereo input is played as its mono sum
    {
        std::vector<float> half(di.size()), sum(di.size());
        for (size_t i = 0; i < di.size(); ++i)
        {
            half[i] = 0.5f * di[i];
            sum[i] = 0.75f * di[i];
        }
        Params p;
        DriveEngine eng;
        eng.prepare(kFs);
        eng.setParams(p);
        std::vector<float> l(di.size()), r(di.size());
        for (size_t pos = 0; pos < di.size(); pos += 256)
            eng.process(di.data() + pos, half.data() + pos, l.data() + pos, r.data() + pos, (int) std::min<size_t>(256, di.size() - pos));
        const auto m = run(p, sum);
        double err = 0.0, peak = 0.0;
        for (size_t i = 0; i < l.size(); ++i)
        {
            err = std::max(err, (double) std::abs(l[i] - m.l[i]));
            peak = std::max(peak, (double) std::abs(m.l[i]));
        }
        check(err < 1e-4 * peak, "stereo input is played as its mono sum", fmt("max difference %.2e of peak %.2f", err, peak));
    }
    // Writing over the input gives the same result
    {
        Params p;
        p.width = 0.7;
        const auto ref = run(p, di);
        DriveEngine eng;
        eng.prepare(kFs);
        eng.setParams(p);
        std::vector<float> io(di), r(di.size());
        for (size_t pos = 0; pos < io.size(); pos += 256)
            eng.process(io.data() + pos, nullptr, io.data() + pos, r.data() + pos, (int) std::min<size_t>(256, io.size() - pos));
        bool same = true;
        for (size_t i = 0; i < io.size(); ++i)
            same = same && io[i] == ref.l[i] && r[i] == ref.r[i];
        check(same, "processing in place gives the same output", "");
    }
    // Other sample rates: Lead Boost adds up as at 48 kHz, and random automation stays finite
    for (double rate : { 44100.0, 96000.0 })
    {
        const size_t n = (size_t) rate;
        std::vector<float> x(n);
        for (size_t i = 0; i < n; ++i)
            x[i] = (float) (0.001 * std::sin(2.0 * kPi * 2000.0 * (double) i / rate));
        auto level = [&](double leadDb) {
            Params p;
            p.gainDb = 0.0;
            p.leadDb = leadDb;
            p.leadHz = 2000.0;
            DriveEngine eng;
            eng.prepare(rate);
            eng.setParams(p);
            std::vector<float> l(n), r(n);
            for (size_t pos = 0; pos < n; pos += 256)
                eng.process(x.data() + pos, nullptr, l.data() + pos, r.data() + pos, (int) std::min<size_t>(256, n - pos));
            return 20.0 * std::log10(rms(l, n / 2));
        };
        const double rise = level(12.0) - level(0.0), expected = 12.0 * (1.0 + kLeadPreShare);
        check(std::abs(rise - expected) <= 0.5, "Lead Boost at another sample rate",
              fmt("%.0f Hz: +%.2f dB at 2 kHz (expected +%.1f dB)", rate, rise, expected));
    }
    // Switching Cab and stepping Gain do not click: 1 kHz at -40 dBFS, the setting changes at 0.5 s
    {
        const size_t n = (size_t) kFs;
        std::vector<float> x(n);
        for (size_t i = 0; i < n; ++i)
            x[i] = (float) (0.01 * std::sin(2.0 * kPi * 1000.0 * (double) i / kFs));
        auto switched = [&](Params a, Params b) {
            DriveEngine eng;
            eng.prepare(kFs);
            std::vector<float> l(n), r(n);
            for (size_t pos = 0; pos < n; pos += 64)
            {
                eng.setParams(pos < n / 2 ? a : b);
                eng.process(x.data() + pos, nullptr, l.data() + pos, r.data() + pos, (int) std::min<size_t>(64, n - pos));
            }
            const double amp = std::sqrt(2.0) * rms(l, n * 3 / 4);
            return clickDb(l, n / 2, n / 2 + n / 10, amp, kFs);
        };
        Params cabOn, cabOff, low, high;
        cabOn.gainDb = cabOff.gainDb = low.gainDb = 0.0;
        cabOff.cab = false;
        high.gainDb = 12.0;
        const double c = switched(cabOn, cabOff), g = switched(low, high);
        check(std::max(c, g) < -40.0, "switching Cab and stepping Gain do not click",
              fmt("above 6 kHz after the change, re the tone: Cab off %.1f dB, Gain 0 -> 12 dB %.1f dB (limit -40)", c, g));
    }
}

void testCpu()
{
    const auto di = guitarDi();
    const auto t0 = std::chrono::steady_clock::now();
    run(Params {}, di);
    const double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    std::printf("       CPU: %.1f s of audio in %.2f s (%.1f %% of one core at 48 kHz)\n", di.size() / kFs, sec,
                100.0 * sec / (di.size() / kFs));
}

// The curve the editor draws is what the tone filters do: run an impulse through the same filters and compare.
void testToneCurve()
{
    const double fs = 48000.0;
    Params cases[3];
    cases[1].tightHz = 250; cases[1].mudDb = -8; cases[1].presenceDb = 6; cases[1].leadDb = 12; cases[1].leadHz = 1000;
    cases[1].hiCutHz = 6000; cases[1].airDb = 6; cases[1].cab = false;
    cases[2].tightHz = 40; cases[2].leadDb = 5; cases[2].leadHz = 4000; cases[2].hiCutHz = 16000; cases[2].airDb = 3;
    double worst = 0;
    for (const auto& p : cases)
    {
        Biquad tight, preLead, preEmphasis;
        tight.setHighPass(p.tightHz, fs);
        preLead.setPeak(p.leadHz, kLeadQ, p.leadDb * kLeadPreShare, fs);
        preEmphasis.setHighShelf(kEmphasisHz, -kEmphasisDb, fs);
        ToneStack tone;
        tone.prepare(fs);
        tone.update(p, p.cab ? 1.0 : 0.0);
        std::vector<double> ir(1 << 16);
        for (size_t i = 0; i < ir.size(); ++i)
            ir[i] = tone.process(preLead.process(preEmphasis.process(tight.process(i == 0 ? 1.0 : 0.0))));
        for (double f = 30.0; f < 16000.0; f *= 1.1)
        {
            const double measured = 20.0 * std::log10(std::abs(response(ir, f)));
            worst = std::max(worst, std::abs(measured - toneResponseDb(p, f, fs)));
        }
    }
    check(worst < 0.01, "tone curve matches the tone filters", fmt("largest difference %.4f dB, 30 Hz to 16 kHz", worst));
}

void render(const std::string& dir)
{
    const auto di = guitarDi();
    writeWav(dir + "/00_di.wav", { di, di });
    Params def;
    writeWav(dir + "/01_cleardrive_default.wav", run(def, di));
    Params open = def;
    open.hiCutHz = 16000.0;
    writeWav(dir + "/02_typical_cab_5k_24dB.wav", genericCab(run(open, di)));
    Params single = def;
    single.multiband = false;
    writeWav(dir + "/03_one_band.wav", run(single, di));
    Params wide = def;
    wide.width = 0.6;
    writeWav(dir + "/04_width60.wav", run(wide, di));
    Params hot = def;
    hot.gainDb = 54.0;
    writeWav(dir + "/05_gain54.wav", run(hot, di));
    // The factory preset "Lead".
    Params lead = def;
    lead.gainDb = 42.0;
    lead.leadDb = 8.0;
    lead.leadHz = 2000.0;
    lead.width = 0.2;
    lead.outputDb = -6.0;
    writeWav(dir + "/06_lead_preset.wav", run(lead, di));
}

} // namespace

int main(int argc, char** argv)
{
    // Tests can run as separate processes, so the slow ones run side by side: name them to run only those, or give
    // --except and names to run all the others (so a new test is never left out). --render <folder> runs all.
    const bool except = argc > 1 && std::strcmp(argv[1], "--except") == 0;
    const std::pair<const char*, void (*)()> tests[] = {
        { "Emphasis", testEmphasis },
        { "ToneCurve", testToneCurve },
        { "Oversampler", testOversampler },
        { "Cab", testCab },
        { "Thd", testThd },
        { "Aliasing", testAliasing },
        { "Imd", testImd },
        { "Fizz", testFizz },
        { "Lead", testLead },
        { "Width", testWidth },
        { "Gate", testGate },
        { "Random", testRandom },
        { "StereoInPlaceAndRates", testStereoInPlaceAndRates },
        { "Cpu", testCpu },
    };
    for (const auto& [name, fn] : tests)
    {
        bool named = false;
        for (int k = except ? 2 : 1; k < argc; ++k)
            named = named || std::strcmp(argv[k], name) == 0;
        const bool all = argc < 2 || std::strcmp(argv[1], "--render") == 0;
        if (!(all || (except ? !named : named)))
            continue;
        const auto t0 = std::chrono::steady_clock::now();
        fn();
        std::printf("       (%s: %.1f s)\n", name, std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
    }
    if (argc >= 3 && std::strcmp(argv[1], "--render") == 0)
        render(argv[2]);
    std::printf(failures == 0 ? "ALL PASSED (0 failed)\n" : "FAILED (%d failed)\n", failures);
    return failures == 0 ? 0 : 1;
}
