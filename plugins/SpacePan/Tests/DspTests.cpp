// Checks the engine against the behaviour the plugin promises:
//  - a centred source passes through flat (no muffled centre),
//  - a panned source never leaves the far ear silent, only darker and later,
//  - the mono sum of a centred source is flat (off-centre ripple is printed
//    for each ITD crossover setting),
//  - a mono signal on a stereo track renders exactly like a mono input,
//  - the late tail decays at the room's computed reverb time and level,
//    dies away sooner at high frequencies, and is uncorrelated between the ears,
//  - early reflections arrive from the source's side and are darker than the
//    direct sound,
//  - Room 2.5k cuts the room sound at 2.5 kHz and leaves the direct sound alone,
//  - automation and odd block sizes stay finite, and moving the pan or the
//    ITD Band does not click,
//  - moving the distance does not bend the pitch of the room sound,
//  - with Doppler on, a still source is only delayed, a moving one shifts in pitch by its speed
//    times Amount, and it comes back on time after it stops.
//
// Run with --render <folder> to also write listening examples as WAV files.

#include "Path.h"
#include "SpatialEngine.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <complex>
#include <cstring>
#include <chrono>
#include <functional>
#include <random>
#include <string>
#include <vector>

using namespace space;

namespace {

int failures = 0;

void check(bool ok, const char* name, const std::string& detail)
{
    std::printf("[%s] %s  %s\n", ok ? "PASS" : "FAIL", name, detail.c_str());
    if (!ok)
        ++failures;
}

std::string fmt(const char* f, double a, double b = 0, double c = 0)
{
    char buf[256];
    std::snprintf(buf, sizeof buf, f, a, b, c);
    return buf;
}

struct Stereo
{
    std::vector<float> l, r;
};

Stereo run(const Params& p, double fs, const std::vector<float>& inL, const std::vector<float>* inR, int block = 256)
{
    SpatialEngine eng;
    eng.prepare(fs);
    eng.setParams(p);
    const size_t n = inL.size();
    Stereo out { std::vector<float>(n), std::vector<float>(n) };
    for (size_t pos = 0; pos < n; pos += (size_t) block)
    {
        const int len = (int) std::min((size_t) block, n - pos);
        eng.process(inL.data() + pos, inR ? inR->data() + pos : nullptr, out.l.data() + pos, out.r.data() + pos, len);
    }
    return out;
}

Stereo impulse(const Params& p, double fs, size_t len)
{
    std::vector<float> in(len, 0.0f);
    in[0] = 1.0f;
    return run(p, fs, in, nullptr);
}

std::complex<double> response(const std::vector<float>& ir, double f, double fs)
{
    std::complex<double> sum = 0;
    const double w = -2.0 * kPi * f / fs;
    for (size_t i = 0; i < ir.size(); ++i)
        sum += (double) ir[i] * std::polar(1.0, w * (double) i);
    return sum;
}

double magDb(const std::vector<float>& ir, double f, double fs)
{
    return 20.0 * std::log10(std::abs(response(ir, f, fs)) + 1e-30);
}

std::vector<double> logFreqs(double lo, double hi, int count)
{
    std::vector<double> f;
    for (int i = 0; i < count; ++i)
        f.push_back(lo * std::pow(hi / lo, i / (double) (count - 1)));
    return f;
}

double rippleDb(const std::vector<float>& ir, double lo, double hi, double fs)
{
    double mn = 1e9, mx = -1e9;
    for (double f : logFreqs(lo, hi, 80))
    {
        const double d = magDb(ir, f, fs);
        mn = std::min(mn, d);
        mx = std::max(mx, d);
    }
    return mx - mn;
}

double energy(const std::vector<float>& x, size_t from = 0, size_t to = SIZE_MAX)
{
    double e = 0;
    for (size_t i = from; i < std::min(to, x.size()); ++i)
        e += (double) x[i] * x[i];
    return e;
}

// ITD crossover settings under comparison; 0 applies the ITD to all frequencies.
constexpr double kItdCrossovers[] = { 0.0, 1000.0, 1500.0, 2000.0 };

void setItd(Params& p, double itdCrossoverHz)
{
    p.itdFullBand = itdCrossoverHz <= 0.0;
    if (!p.itdFullBand)
        p.itdCrossoverHz = itdCrossoverHz;
}

// Direct sound only. itdCrossoverHz 0 = time difference at all frequencies.
Params dryOnly(double az, double depth, double itdCrossoverHz = 0.0)
{
    Params p;
    p.azimuthDeg = az;
    p.depth = depth;
    p.mix = 0.0;
    setItd(p, itdCrossoverHz);
    return p;
}

std::string modeName(double xover)
{
    return xover > 0 ? fmt("ITD below %.0f Hz", xover) : std::string("ITD at all frequencies");
}

// ---------------------------------------------------------------------------

void testCentreIsFlat(double fs)
{
    for (double xover : kItdCrossovers)
        for (double depth : { 0.6, 1.0 })
        {
            const Stereo ir = impulse(dryOnly(0, depth, xover), fs, 2048);
            const double rl = rippleDb(ir.l, 30, 18000, fs);
            const double rr = rippleDb(ir.r, 30, 18000, fs);
            double diff = 0;
            for (size_t i = 0; i < ir.l.size(); ++i)
                diff = std::max(diff, (double) std::abs(ir.l[i] - ir.r[i]));
            check(rl < 0.5 && rr < 0.5 && diff < 1e-6, "centre is flat",
                  modeName(xover) + fmt(", depth %.1f: ripple L %.3f dB, R %.3f dB (limit 0.5)", depth, rl, rr));
        }
}

void testFarEarStaysAudible(double fs)
{
    const double depth = 0.6;
    const Stereo ir = impulse(dryOnly(90, depth), fs, 2048);
    const double nearLow = magDb(ir.r, 100, fs), farLow = magDb(ir.l, 100, fs);
    const double farHigh = magDb(ir.l, 8000, fs);
    check(farLow - nearLow > -8.0, "far ear keeps low frequencies",
          fmt("hard right, far ear at 100 Hz: %.1f dB relative to near ear (limit -8)", farLow - nearLow));
    // Expected: the head-shadow shelf of the far ear at 8 kHz.
    const double alpha = headPose(90, depth).ear[0].alpha;
    const double wb = 2 * kPi * 8000 / (2 * kSpeedOfSound / kHeadRadius);
    const double shelfDb = 20 * std::log10(std::abs(std::complex<double>(1, alpha * wb) / std::complex<double>(1, frontalAlpha() * wb)));
    check(farHigh - farLow < -3.0 && std::abs((farHigh - farLow) - shelfDb) < 1.0, "far ear loses highs",
          fmt("far ear 8 kHz relative to its 100 Hz: %.1f dB, head model %.1f dB", farHigh - farLow, shelfDb));

    // Interaural time difference from the phase at 300 Hz.
    const double f = 300;
    const double ph = std::arg(response(ir.r, f, fs) / response(ir.l, f, fs));
    const double itd = ph / (2 * kPi * f);
    const double expected = depth * kHeadRadius / kSpeedOfSound * (kPi / 2 + 1);
    check(std::abs(itd - expected) < 0.25 * expected, "interaural time difference",
          fmt("measured %.0f us, model %.0f us", itd * 1e6, expected * 1e6));
}

void testMirrorSymmetry()
{
    const double fs = 48000;
    const Stereo a = impulse(dryOnly(-60, 0.8), fs, 512);
    const Stereo b = impulse(dryOnly(60, 0.8), fs, 512);
    double diff = 0;
    for (size_t i = 0; i < a.l.size(); ++i)
        diff = std::max({ diff, (double) std::abs(a.l[i] - b.r[i]), (double) std::abs(a.r[i] - b.l[i]) });
    check(diff < 1e-6, "left and right are mirror images", fmt("max difference %.2g", diff));
}

void testMonoSum()
{
    const double fs = 48000;
    auto monoRipple = [fs](double az, double depth, double xover) {
        const Stereo ir = impulse(dryOnly(az, depth, xover), fs, 2048);
        std::vector<float> sum(ir.l.size());
        for (size_t i = 0; i < sum.size(); ++i)
            sum[i] = 0.5f * (ir.l[i] + ir.r[i]);
        return rippleDb(sum, 100, 10000, fs);
    };

    for (double xover : kItdCrossovers)
    {
        std::printf("       mono-sum ripple 100 Hz - 10 kHz, direct sound, %s:\n", modeName(xover).c_str());
        for (double depth : { 0.4, 0.6, 0.8, 1.0 })
        {
            std::printf("         depth %.1f:", depth);
            for (double az : { 0.0, 30.0, 60.0, 90.0 })
                std::printf("  %2.0f deg %4.1f dB", az, monoRipple(az, depth, xover));
            std::printf("\n");
        }
    }

    for (double xover : kItdCrossovers)
    {
        const double r = monoRipple(0, 1.0, xover);
        check(r < 0.5, "mono sum of a centred source is flat", modeName(xover) + fmt(": %.3f dB", r));
    }

    // Limiting the ITD to low frequencies is what keeps an off-centre source from combing in mono
    const double full = monoRipple(30, 0.6, 0.0), limited = monoRipple(30, 0.6, 1000.0);
    check(limited < 0.5 * full, "ITD Band reduces mono combing off centre",
          fmt("30 deg, depth 0.6: %.1f dB below 1000 Hz vs %.1f dB at all frequencies (limit half)", limited, full));
}

// The latency reported to the host is where the direct sound of a centred source actually arrives
void testLatencyIsReal()
{
    bool ok = true;
    std::string detail;
    for (double fs : { 44100.0, 48000.0, 96000.0 })
        for (bool doppler : { false, true })
        {
            Params p = dryOnly(0, 0.6);
            p.doppler = doppler;
            SpatialEngine eng;
            eng.prepare(fs);
            eng.setParams(p);
            const size_t n = (size_t) eng.latencySamples() + 4096;
            std::vector<float> in(n, 0.0f), l(n), r(n);
            in[0] = 1.0f;
            for (size_t pos = 0; pos < n; pos += 256)
                eng.process(in.data() + pos, nullptr, l.data() + pos, r.data() + pos, (int) std::min<size_t>(256, n - pos));
            size_t peak = 0;
            for (size_t i = 1; i < n; ++i)
                if (std::abs(l[i]) > std::abs(l[peak])) peak = i;
            ok = ok && (int) peak == eng.latencySamples();
            detail += fmt(" %.0f kHz", fs / 1000) + (doppler ? " on " : " off ") + fmt("%.0f/%.0f", (double) peak, eng.latencySamples());
        }
    check(ok, "reported latency matches the direct sound", "peak/reported:" + detail);
}

void testMonoOnStereoTrack()
{
    const double fs = 48000;
    std::mt19937 rng(1);
    std::normal_distribution<float> nd(0.0f, 0.2f);
    std::vector<float> x((size_t) fs);
    for (auto& v : x)
        v = nd(rng);

    Params p;
    p.azimuthDeg = 35;
    p.width = 1.0;
    const Stereo mono = run(p, fs, x, nullptr);
    const Stereo dual = run(p, fs, x, &x);
    double diff = 0;
    for (size_t i = 0; i < x.size(); ++i)
        diff = std::max({ diff, (double) std::abs(mono.l[i] - dual.l[i]), (double) std::abs(mono.r[i] - dual.r[i]) });
    check(diff < 1e-5, "mono signal on a stereo track equals mono input", fmt("max difference %.2g", diff));

    std::vector<float> y(x.size());
    for (auto& v : y)
        v = nd(rng);
    SpatialEngine eng;
    eng.prepare(fs);
    eng.setParams(p);
    std::vector<float> ol(x.size()), orr(x.size());
    eng.process(x.data(), y.data(), ol.data(), orr.data(), (int) x.size());
    check(eng.stereoness() > 0.9, "uncorrelated stereo is detected", fmt("stereoness %.2f after 1 s", eng.stereoness()));
}

// Reverb time from the Schroeder decay curve, fitted between -5 and -25 dB.
double measureRt60(const std::vector<float>& ir, double fs)
{
    std::vector<double> edc(ir.size());
    double acc = 0;
    for (size_t i = ir.size(); i-- > 0;)
    {
        acc += (double) ir[i] * ir[i];
        edc[i] = acc;
    }
    const double total = edc[0];
    double t5 = -1, t25 = -1;
    for (size_t i = 0; i < edc.size(); ++i)
    {
        const double db = 10 * std::log10(edc[i] / total + 1e-30);
        if (t5 < 0 && db <= -5)
            t5 = i / fs;
        if (t25 < 0 && db <= -25)
        {
            t25 = i / fs;
            break;
        }
    }
    return 3.0 * (t25 - t5);
}

// Octave band around centreHz: two second-order band-passes (RBJ, Q 1.41).
std::vector<float> octaveBand(const std::vector<float>& x, double centreHz, double fs)
{
    const double w = 2 * kPi * centreHz / fs, alpha = std::sin(w) / (2 * 1.41);
    const double a0 = 1 + alpha;
    const double b0 = alpha / a0, b2 = -alpha / a0, a1 = -2 * std::cos(w) / a0, a2 = (1 - alpha) / a0;
    std::vector<float> y = x;
    for (int pass = 0; pass < 2; ++pass)
    {
        double x1 = 0, x2 = 0, y1 = 0, y2 = 0;
        for (auto& v : y)
        {
            const double in = v, out = b0 * in + b2 * x2 - a1 * y1 - a2 * y2;
            x2 = x1;
            x1 = in;
            y2 = y1;
            y1 = out;
            v = (float) out;
        }
    }
    return y;
}

// Energy in the octave around centreHz, from the spectrum.
double bandEnergy(const Stereo& s, double centreHz, double fs)
{
    double e = 0;
    for (int k = -3; k <= 3; ++k)
    {
        const double f = centreHz * std::pow(2.0, k / 7.0);
        e += std::norm(response(s.l, f, fs)) + std::norm(response(s.r, f, fs));
    }
    return e;
}

void testLateReverb(double fs)
{
    for (double absorption : { 0.35, 0.12 })
    {
        Params p;
        p.absorption = absorption;
        p.mix = 1.0;
        p.earlyDb = -200;
        p.lateDb = 0;
        p.roomPresenceDb = 0; // level and decay are checked without the EQ
        const Room room = Room::fromSize(p.roomSize);
        const double rtModel = room.rt60(p.absorption, p.decay);
        const Stereo ir = impulse(p, fs, (size_t) (fs * (rtModel * 2.5 + 0.3)));

        const double rt500 = measureRt60(octaveBand(ir.l, 500, fs), fs);
        check(std::abs(rt500 - rtModel) < 0.2 * rtModel, "late reverb time at 500 Hz",
              fmt("absorption %.2f: measured %.2f s, room %.2f s", absorption, rt500, rtModel));

        // Reverb time relative to 500 Hz, with the target from FdnReverb.h.
        const double bands[3][2] = { { 2000, 0.85 }, { 4000, 0.60 }, { 8000, 0.40 } };
        std::string detail = fmt("absorption %.2f:", absorption);
        bool ok = true;
        for (const auto& b : bands)
        {
            const double ratio = measureRt60(octaveBand(ir.l, b[0], fs), fs) / rt500;
            ok = ok && std::abs(ratio - b[1]) < 0.12;
            detail += fmt("  %.0f Hz %.0f %%", b[0], ratio * 100) + fmt(" (target %.0f %%)", b[1] * 100);
        }
        check(ok, "high frequencies decay sooner", detail);

        const double rc = 0.057 * std::sqrt(room.volume() / rtModel);
        const double targetDb = 10 * std::log10(1.0 / (rc * rc));
        // Per ear and per frequency, averaged over the octave around 1 kHz.
        const double e = 10 * std::log10(bandEnergy(ir, 1000, fs) / 14.0);
        check(std::abs(e - targetDb) < 2.0, "late reverb level at 1 kHz",
              fmt("energy %.1f dB, diffuse-field target %.1f dB", e, targetDb));

        const size_t from = (size_t) (0.1 * fs);
        double lr = 0;
        for (size_t i = from; i < ir.l.size(); ++i)
            lr += (double) ir.l[i] * ir.r[i];
        const double rho = lr / std::sqrt(energy(ir.l, from) * energy(ir.r, from));
        check(std::abs(rho) < 0.2, "late tail uncorrelated between ears", fmt("correlation %.3f", rho));
    }
}

void testEarlyReflectionsFollowSource()
{
    const double fs = 48000;
    Params p;
    p.azimuthDeg = 60;
    p.mix = 1.0;
    p.lateDb = -200;
    p.roomPresenceDb = 0; // the wall filters alone
    const Stereo ir = impulse(p, fs, (size_t) (0.2 * fs));
    const double ratio = 10 * std::log10(energy(ir.r) / energy(ir.l));
    check(ratio > 1.5, "early reflections lean to the source side", fmt("right minus left %.1f dB", ratio));

    // Walls absorb the highs: relative to the direct sound, the reflections
    // carry less at 8 kHz than at 1 kHz. The wall filters take about 2.6 dB
    // (one wall) and 4.0 dB (two walls) off at 8 kHz, but reflections from the
    // sides also get the near ear's head-shadow boost of up to +4 dB there, so
    // the net difference is smaller.
    Params d = p;
    d.mix = 0.0;
    const Stereo direct = impulse(d, fs, 4096);
    auto rel = [&](double f) { return 10 * std::log10(bandEnergy(ir, f, fs) / bandEnergy(direct, f, fs)); };
    const double tilt = rel(8000) - rel(1000);
    check(tilt < -1.0, "early reflections are darker than the direct sound",
          fmt("8 kHz minus 1 kHz, relative to direct: %.1f dB (limit -1)", tilt));

    p.azimuthDeg = 0;
    const Stereo c = impulse(p, fs, (size_t) (0.2 * fs));
    const double rc = 10 * std::log10(energy(c.r) / energy(c.l));
    check(std::abs(rc) < 1.0, "early reflections balanced for a centred source", fmt("right minus left %.2f dB", rc));
}

void testAutomationIsSafe()
{
    std::mt19937 rng(7);
    std::uniform_real_distribution<double> u(0, 1);
    std::normal_distribution<float> nd(0.0f, 0.3f);
    bool ok = true;
    double peak = 0;
    for (double fs : { 44100.0, 48000.0, 96000.0 })
    {
        SpatialEngine eng;
        eng.prepare(fs);
        const size_t total = (size_t) (fs * 3);
        std::vector<float> l(1024), r(1024);
        size_t done = 0;
        while (done < total)
        {
            Params p;
            p.azimuthDeg = -90 + 180 * u(rng);
            p.distance = 0.3 * std::pow(20 / 0.3, u(rng));
            p.width = u(rng);
            p.depth = u(rng);
            p.roomSize = 3 * std::pow(40 / 3.0, u(rng));
            p.absorption = 0.05 + 0.9 * u(rng);
            p.decay = 0.5 + 1.5 * u(rng);
            p.directDb = -48 + 54 * u(rng);
            p.earlyDb = -48 + 54 * u(rng);
            p.lateDb = -48 + 54 * u(rng);
            p.roomPresenceDb = -12 + 12 * u(rng);
            p.itdFullBand = u(rng) > 0.5;
            p.itdCrossoverHz = 500 + 3500 * u(rng);
            p.doppler = u(rng) > 0.7;
            p.dopplerAmount = kDopplerMaxAmount * u(rng);
            p.mix = u(rng);
            eng.setParams(p);
            const int n = 1 + (int) (u(rng) * 1000);
            for (int i = 0; i < n; ++i)
            {
                l[(size_t) i] = nd(rng);
                r[(size_t) i] = nd(rng);
            }
            eng.process(l.data(), r.data(), l.data(), r.data(), n); // in place
            for (int i = 0; i < n; ++i)
            {
                if (!std::isfinite(l[(size_t) i]) || !std::isfinite(r[(size_t) i]))
                    ok = false;
                peak = std::max({ peak, (double) std::abs(l[(size_t) i]), (double) std::abs(r[(size_t) i]) });
            }
            done += (size_t) n;
        }
    }
    check(ok && peak < 10, "random automation stays finite", fmt("peak %.2f", peak));
}

// Largest curvature |y[i] - 2y[i-1] + y[i-2]| of either ear in [a, b).
// A click shows up as a spike far above that of the steady tone.
double maxCurvature(const Stereo& y, size_t a, size_t b)
{
    double m = 0;
    for (size_t i = a + 2; i < b; ++i)
        for (const auto* ch : { &y.l, &y.r })
            m = std::max(m, (double) std::abs((*ch)[i] - 2 * (*ch)[i - 1] + (*ch)[i - 2]));
    return m;
}

// Plays a sine of freqHz through the direct sound, with parameters per block.
template <typename ParamsAt>
Stereo sineThrough(double freqHz, double seconds, ParamsAt paramsAt)
{
    const double fs = 48000;
    const size_t n = (size_t) (fs * seconds);
    std::vector<float> x(n);
    for (size_t i = 0; i < n; ++i)
        x[i] = 0.5f * (float) std::sin(2 * kPi * freqHz * i / fs);
    SpatialEngine eng;
    eng.prepare(fs);
    Stereo y { std::vector<float>(n), std::vector<float>(n) };
    for (size_t pos = 0; pos < n; pos += 256)
    {
        eng.setParams(paramsAt(pos / fs));
        const int len = (int) std::min<size_t>(256, n - pos);
        eng.process(x.data() + pos, nullptr, y.l.data() + pos, y.r.data() + pos, len);
    }
    return y;
}

void testPanJumpHasNoClick()
{
    const size_t n = 48000;
    const Stereo y = sineThrough(440, 1.0, [](double t) { return dryOnly(t < 0.5 ? -90 : 90, 1.0); });
    const double steady = maxCurvature(y, n / 4, n / 2 - 1000);
    const double jump = maxCurvature(y, n / 2 - 1000, n / 2 + 4000);
    check(jump < 4 * steady, "pan jump has no click", fmt("curvature during jump %.2fx steady state (limit 4)", jump / steady));
}

void testItdBandChangeHasNoClick()
{
    // Hard right, full depth, 1.2 kHz tone: Full -> 500 Hz jump at 0.5 s,
    // glide 500 Hz -> 3.9 kHz over 1.0-1.5 s, jump back to Full at 2.0 s.
    const double fs = 48000;
    const Stereo y = sineThrough(1200, 2.5, [](double t) {
        double xover = 0.0;
        if (t >= 0.5 && t < 1.0)
            xover = 500;
        else if (t >= 1.0 && t < 1.5)
            xover = 500 * std::pow(3900 / 500.0, (t - 1.0) / 0.5);
        else if (t >= 1.5 && t < 2.0)
            xover = 3900;
        return dryOnly(90, 1.0, xover);
    });
    const double steady = maxCurvature(y, (size_t) (0.2 * fs), (size_t) (0.45 * fs));
    double worst = 0;
    for (double t : { 0.5, 1.0, 2.0 })
        worst = std::max(worst, maxCurvature(y, (size_t) ((t - 0.02) * fs), (size_t) ((t + 0.1) * fs)));
    worst = std::max(worst, maxCurvature(y, (size_t) (1.0 * fs), (size_t) (1.5 * fs)));
    check(worst < 4 * steady, "ITD Band changes have no click",
          fmt("curvature during changes %.2fx steady state (limit 4)", worst / steady));
}

void testRoomPresence()
{
    const double fs = 48000;
    auto room = [fs](double presenceDb) {
        Params p;
        p.azimuthDeg = 45;
        p.mix = 1.0;
        p.directDb = -200;
        p.earlyDb = 0;
        p.lateDb = 0;
        p.roomPresenceDb = presenceDb;
        return impulse(p, fs, (size_t) (1.5 * fs));
    };
    const Stereo flat = room(0.0), cut = room(-3.0);
    auto diffDb = [&](double f) {
        const double a = std::norm(response(cut.l, f, fs)) + std::norm(response(cut.r, f, fs));
        const double b = std::norm(response(flat.l, f, fs)) + std::norm(response(flat.r, f, fs));
        return 10 * std::log10(a / b);
    };
    const double d1 = diffDb(1000), d25 = diffDb(2500), d8 = diffDb(8000);
    check(std::abs(d25 + 3.0) < 0.5 && std::abs(d1) < 1.0 && std::abs(d8) < 1.0, "Room 2.5k -3 dB",
          fmt("room change at 1 kHz %.2f dB, 2.5 kHz %.2f dB", d1, d25) + fmt(", 8 kHz %.2f dB", d8));

    // The direct sound is left alone.
    Params p = dryOnly(45, 0.6);
    p.roomPresenceDb = -12.0;
    const Stereo a = impulse(p, fs, 1024), b = impulse(dryOnly(45, 0.6), fs, 1024);
    double diff = 0;
    for (size_t i = 0; i < a.l.size(); ++i)
        diff = std::max({ diff, (double) std::abs(a.l[i] - b.l[i]), (double) std::abs(a.r[i] - b.r[i]) });
    check(diff < 1e-6, "Room 2.5k leaves the direct sound alone", fmt("max difference %.2g", diff));
}

// ---------------------------------------------------------------------------

void writeWav(const std::string& path, const Stereo& s, int fs)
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
    u32((uint32_t) fs);
    u32((uint32_t) fs * 6);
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
    std::printf("wrote %s\n", path.c_str());
}

// A plucked tone with a noisy attack, repeated every `period` seconds.
std::vector<float> plucks(double fs, double seconds, double period)
{
    std::mt19937 rng(3);
    std::normal_distribution<float> nd(0.0f, 1.0f);
    std::vector<float> x((size_t) (fs * seconds), 0.0f);
    const double notes[4] = { 220.0, 277.18, 329.63, 440.0 };
    int k = 0;
    for (double t0 = 0.05; t0 < seconds - 1.0; t0 += period, ++k)
    {
        const double f0 = notes[k % 4];
        for (size_t i = 0; i < (size_t) (fs * 0.8); ++i)
        {
            const double t = i / fs;
            double v = 0;
            for (int h = 1; h <= 6; ++h)
                v += std::sin(2 * kPi * f0 * h * t) / h * std::exp(-t * (3.0 + h));
            v += 0.4 * nd(rng) * std::exp(-t * 60);
            const size_t idx = (size_t) (t0 * fs) + i;
            if (idx < x.size())
                x[idx] += (float) (0.3 * v);
        }
    }
    return x;
}

// Hi-hat-like ticks: noise above 6 kHz, 40 ms decay, eighth notes at 120 BPM.
std::vector<float> hihats(double fs, double seconds)
{
    std::mt19937 rng(5);
    std::normal_distribution<float> nd(0.0f, 1.0f);
    Biquad hp[2];
    for (auto& f : hp)
        f.setHighPass(6000.0, fs);
    std::vector<float> x((size_t) (fs * seconds), 0.0f);
    const size_t step = (size_t) (fs * 0.25);
    for (size_t i = 0; i < x.size(); ++i)
    {
        const size_t k = i / step;
        if ((k + 1) * step > x.size() - (size_t) fs)
            break;
        const double t = (i % step) / fs;
        const double accent = (k % 2 == 0) ? 1.0 : 0.6;
        x[i] = (float) (0.8 * accent * std::exp(-t / 0.04)) * hp[1].process(hp[0].process(nd(rng)));
    }
    return x;
}

// Runs a mono input through the engine, asking for the parameters at each block.
template <typename ParamsAt>
Stereo renderMono(const std::vector<float>& x, int fs, ParamsAt paramsAt)
{
    const int block = 256;
    SpatialEngine eng;
    eng.prepare(fs);
    Stereo out { std::vector<float>(x.size()), std::vector<float>(x.size()) };
    for (size_t pos = 0; pos < x.size(); pos += block)
    {
        eng.setParams(paramsAt(pos / (double) fs));
        const int len = (int) std::min((size_t) block, x.size() - pos);
        eng.process(x.data() + pos, nullptr, out.l.data() + pos, out.r.data() + pos, len);
    }
    return out;
}

// Listening examples: plucks with hi-hats at 45 degrees right, default
// settings, with Room 2.5k at 0 dB and at -3 dB.
void render(const std::string& dir)
{
    const int fs = 48000;
    std::vector<float> x = plucks(fs, 8.0, 0.5);
    const std::vector<float> hats = hihats(fs, 8.0);
    for (size_t i = 0; i < x.size(); ++i)
        x[i] += 0.5f * hats[i];

    for (double db : { 0.0, -3.0 })
        writeWav(dir + "/room_presence_" + fmt("%.0f", db) + "db.wav", renderMono(x, fs, [db](double) {
                     Params p;
                     p.azimuthDeg = 45;
                     p.roomPresenceDb = db;
                     return p;
                 }), fs);
}

// Moving the source by automation must not bend the pitch of the room sound (no Doppler).
// A 1 kHz tone, room sound only, distance gliding 1.5 m -> 15 m over one second.
void testDistanceMoveKeepsPitch()
{
    const double fs = 48000.0;
    const size_t n = (size_t) (2.0 * fs);
    std::vector<float> in(n);
    for (size_t i = 0; i < n; ++i)
        in[i] = (float) (0.25 * std::sin(2.0 * kPi * 1000.0 * (double) i / fs));
    Params p;
    p.mix = 1.0;
    p.earlyDb = 0.0;
    p.lateDb = -120.0;
    SpatialEngine eng;
    eng.prepare(fs);
    std::vector<float> l(n), r(n);
    const int block = 256;
    for (size_t pos = 0; pos < n; pos += block)
    {
        const double t = (double) pos / fs;
        const double u = std::clamp(t - 0.5, 0.0, 1.0);
        p.distance = 1.5 * std::pow(10.0, u);
        eng.setParams(p);
        const int len = (int) std::min((size_t) block, n - pos);
        eng.process(in.data() + pos, nullptr, l.data() + pos, r.data() + pos, len);
    }
    // Pitch heard: the median of the cycle-by-cycle frequency (upward zero crossings) while it moves.
    // A gliding delay shifts it for the whole move; short crossfades only touch a few cycles.
    std::vector<double> freqs;
    double lastCross = -1.0;
    for (size_t i = (size_t) (0.6 * fs); i < (size_t) (1.5 * fs); ++i)
        if (l[i - 1] < 0.0f && l[i] >= 0.0f)
        {
            const double cross = (double) (i - 1) + (double) l[i - 1] / (double) (l[i - 1] - l[i]);
            if (lastCross >= 0.0)
                freqs.push_back(fs / (cross - lastCross));
            lastCross = cross;
        }
    std::sort(freqs.begin(), freqs.end());
    const double median = freqs.empty() ? 0.0 : freqs[freqs.size() / 2];
    const double worst = std::abs(median - 1000.0);
    check(worst <= 1.0, "moving the distance keeps the room sound's pitch",
          fmt("pitch while moving %.1f Hz (expect 1000 within 1)", median));
}

// Renders a 1 kHz tone with the distance given per block by path(seconds); direct sound only unless
// the params say otherwise.
std::vector<float> renderMoving(Params p, double fs, double seconds, double (*path)(double))
{
    const size_t n = (size_t) (seconds * fs);
    std::vector<float> in(n), l(n), r(n);
    for (size_t i = 0; i < n; ++i)
        in[i] = (float) (0.25 * std::sin(2.0 * kPi * 1000.0 * (double) i / fs));
    SpatialEngine eng;
    eng.prepare(fs);
    const int block = 256;
    for (size_t pos = 0; pos < n; pos += block)
    {
        p.distance = path((double) pos / fs);
        eng.setParams(p);
        const int len = (int) std::min((size_t) block, n - pos);
        eng.process(in.data() + pos, nullptr, l.data() + pos, r.data() + pos, len);
    }
    return l;
}

// Median cycle-by-cycle frequency (upward zero crossings) over [from, to) seconds
double medianPitch(const std::vector<float>& x, double fs, double from, double to)
{
    std::vector<double> freqs;
    double last = -1.0;
    for (size_t i = (size_t) (from * fs) + 1; i < (size_t) (to * fs) && i < x.size(); ++i)
        if (x[i - 1] < 0.0f && x[i] >= 0.0f)
        {
            const double cross = (double) (i - 1) + (double) x[i - 1] / (double) (x[i - 1] - x[i]);
            if (last >= 0.0)
                freqs.push_back(fs / (cross - last));
            last = cross;
        }
    std::sort(freqs.begin(), freqs.end());
    return freqs.empty() ? 0.0 : freqs[freqs.size() / 2];
}

// Doppler: a source that stands still is only delayed by the reported latency; moving away lowers
// the pitch and coming closer raises it, in proportion to Amount; once it stops, it returns to time.
void testDoppler()
{
    const double fs = 48000.0;
    Params dry;
    dry.mix = 0.0;   // direct sound only
    Params on = dry;
    on.doppler = true;

    {
        SpatialEngine a, b;
        a.prepare(fs);
        b.prepare(fs);
        a.setParams(dry);
        b.setParams(on);
        const int extra = b.latencySamples() - a.latencySamples();
        const auto still = [](double) { return 4.0; };
        const auto off = renderMoving(dry, fs, 1.0, still), dop = renderMoving(on, fs, 1.0, still);
        double err = 0.0;
        for (size_t i = (size_t) (0.5 * fs); i < off.size(); ++i)
            err = std::max(err, (double) std::abs(dop[i] - off[i - (size_t) extra]));
        check(extra > 0 && err < 1e-5, "Doppler on, standing still: only delayed by the added latency",
              fmt("added latency %.0f samples (%.1f ms), difference %.1e", extra, 1000.0 * extra / fs, err));
    }

    // 2 m -> 10 m in 0.8 s (10 m/s) and back
    const auto away = [](double t) { return 2.0 + 8.0 * std::clamp((t - 0.5) / 0.8, 0.0, 1.0); };
    const auto closer = [](double t) { return 10.0 - 8.0 * std::clamp((t - 0.5) / 0.8, 0.0, 1.0); };
    const double expectAway = 1000.0 * (1.0 - 10.0 / 343.0), expectCloser = 1000.0 * (1.0 + 10.0 / 343.0);
    const double pAway = medianPitch(renderMoving(on, fs, 1.5, away), fs, 0.6, 1.2);
    const double pCloser = medianPitch(renderMoving(on, fs, 1.5, closer), fs, 0.6, 1.2);
    check(std::abs(pAway - expectAway) < 3.0 && std::abs(pCloser - expectCloser) < 3.0,
          "Doppler at 10 m/s: lower going away, higher coming closer",
          fmt("away %.1f Hz (expect %.1f), closer %.1f Hz", pAway, expectAway, pCloser) + fmt(" (expect %.1f)", expectCloser));

    Params twice = on, none = on;
    twice.dopplerAmount = 2.0;
    none.dopplerAmount = 0.0;
    const double pTwice = medianPitch(renderMoving(twice, fs, 1.5, away), fs, 0.6, 1.2);
    const double pNone = medianPitch(renderMoving(none, fs, 1.5, away), fs, 0.6, 1.2);
    check(std::abs((1000.0 - pTwice) - 2.0 * (1000.0 - pAway)) < 3.0 && std::abs(pNone - 1000.0) < 0.5,
          "Doppler Amount scales the shift",
          fmt("Amount 200 %%: %.1f Hz, 0 %%: %.1f Hz", pTwice, pNone));

    // After the move it catches up: the pitch bends back by no more than the return speed allows,
    // and some seconds later the source plays on time again (compared by the tone's phase).
    const double total = 15.0;
    const auto out = renderMoving(on, fs, total, away);
    const double pReturn = medianPitch(out, fs, 1.5, 3.0);
    const auto stillAt10 = [](double) { return 10.0; };
    const auto ref = renderMoving(on, fs, total, stillAt10);
    std::complex<double> co = 0, cr = 0;
    for (size_t i = (size_t) ((total - 0.5) * fs); i < out.size(); ++i)
    {
        const auto ph = std::polar(1.0, -2.0 * kPi * 1000.0 * (double) i / fs);
        co += (double) out[i] * ph;
        cr += (double) ref[i] * ph;
    }
    const double lateMs = std::arg(cr / co) / (2.0 * kPi * 1000.0) * 1000.0;
    check(std::abs(pReturn - 1000.0) < 1000.0 * kDopplerReturnSpeed / 343.0 + 0.5 && std::abs(lateMs) < 0.2,
          "Doppler returns to time after the move",
          fmt("pitch while returning %.1f Hz, %.0f s in it is %.3f ms off a still source", pReturn, total, lateMs));

    // Switching Doppler on and off while playing crossfades (no jump in the waveform)
    {
        const size_t n = (size_t) (1.5 * fs);
        std::vector<float> in(n), l(n), r(n);
        for (size_t i = 0; i < n; ++i)
            in[i] = (float) (0.25 * std::sin(2.0 * kPi * 1000.0 * (double) i / fs));
        SpatialEngine eng;
        eng.prepare(fs);
        Params p;
        for (size_t pos = 0; pos < n; pos += 256)
        {
            const double t = (double) pos / fs;
            p.doppler = t >= 0.5 && t < 1.0;
            eng.setParams(p);
            const int len = (int) std::min((size_t) 256, n - pos);
            eng.process(in.data() + pos, nullptr, l.data() + pos, r.data() + pos, len);
        }
        double steady = 0, worst = 0;
        for (size_t i = (size_t) (0.3 * fs); i < n; ++i)
        {
            const double d = std::abs(l[i] - 2.0f * l[i - 1] + l[i - 2]);
            (i < (size_t) (0.5 * fs) ? steady : worst) = std::max(i < (size_t) (0.5 * fs) ? steady : worst, d);
        }
        check(worst < 4 * steady, "switching Doppler on and off has no click",
              fmt("curvature while switching %.2fx steady state (limit 4)", worst / steady));
    }
}

// The path: A and B are its ends in either shape, Free stands at A, every point stays in front and
// no nearer than the minimum distance. A pass along a line with Doppler on rises, then falls in pitch.
void testPath()
{
    const PathPoint a { -60, 2 }, b { 60, 2 };
    double err = 0;
    for (PathMode m : { PathMode::Circle, PathMode::Line })
    {
        const PathPoint p0 = pointOnPath(m, a, b, 0), p1 = pointOnPath(m, a, b, 1);
        err = std::max({ err, std::abs(p0.azimuthDeg - a.azimuthDeg), std::abs(p0.distance - a.distance),
                         std::abs(p1.azimuthDeg - b.azimuthDeg), std::abs(p1.distance - b.distance) });
    }
    const PathPoint fr = pointOnPath(PathMode::Free, a, b, 0.8);
    err = std::max({ err, std::abs(fr.azimuthDeg - a.azimuthDeg), std::abs(fr.distance - a.distance) });
    check(err < 1e-9, "path: Position 0 is A and 100 % is B, Free stands at A", fmt("largest difference %.1e", err));

    const PathPoint cm = pointOnPath(PathMode::Circle, a, b, 0.5), lm = pointOnPath(PathMode::Line, a, b, 0.5);
    check(std::abs(cm.azimuthDeg) < 1e-9 && std::abs(cm.distance - 2) < 1e-9 && std::abs(lm.azimuthDeg) < 1e-9
              && std::abs(lm.distance - 1) < 1e-9,
          "path: the middle of a circle keeps the distance, of a line comes closest",
          fmt("circle %.2f m, line %.2f m (expect 2 and 1)", cm.distance, lm.distance));

    // Line through the listener: stays at the nearest distance, azimuth always within the front half
    double nearest = 1e9, widest = 0, lastAz = -1e9;
    bool rising = true;
    for (int i = 0; i <= 1000; ++i)
    {
        const PathPoint q = pointOnPath(PathMode::Line, { -90, 3 }, { 90, 3 }, i / 1000.0);
        nearest = std::min(nearest, q.distance);
        widest = std::max(widest, std::abs(q.azimuthDeg));
        if (i > 0 && i < 1000 && i != 500 && q.azimuthDeg < lastAz)
            rising = false;
        lastAz = q.azimuthDeg;
        const PathPoint s = pointOnPath(PathMode::Line, { -10, 20 }, { 80, 0.3 }, i / 1000.0);
        nearest = std::min(nearest, s.distance);
        widest = std::max(widest, std::abs(s.azimuthDeg));
    }
    check(nearest >= kMinDistance - 1e-12 && widest <= 90 + 1e-9 && rising,
          "path: a line through the listener stays in front and no nearer than the minimum",
          fmt("nearest %.2f m, widest %.1f deg", nearest, widest));

    // A car passing 2 m in front, 10 m to each side, in 2 s (about 10 m/s)
    const double fs = 48000;
    const PathPoint from { -78.69, std::hypot(10.0, 2.0) }, to { 78.69, std::hypot(10.0, 2.0) };
    const Stereo y = sineThrough(1000, 2.4, [&](double t) {
        Params p = dryOnly(0, 0.6);
        p.doppler = true;
        p.dopplerAmount = 1.0;
        const PathPoint q = pointOnPath(PathMode::Line, from, to, std::clamp((t - 0.2) / 2.0, 0.0, 1.0));
        p.azimuthDeg = q.azimuthDeg;
        p.distance = q.distance;
        return p;
    });
    std::vector<float> sum(y.l.size());
    for (size_t i = 0; i < sum.size(); ++i)
        sum[i] = y.l[i] + y.r[i];
    const double comingIn = medianPitch(sum, fs, 0.4, 0.9), goingOut = medianPitch(sum, fs, 1.5, 2.0);
    check(comingIn > 1015 && goingOut < 985, "path: a line pass with Doppler rises, then falls in pitch",
          fmt("coming in %.1f Hz, going out %.1f Hz", comingIn, goingOut));

    // Changing the shape while playing glides instead of jumping
    const Stereo z = sineThrough(440, 1.0, [&](double t) {
        const PathPoint q = pointOnPath(t < 0.5 ? PathMode::Circle : PathMode::Line, { -90, 3 }, { 30, 1 }, 0.3);
        Params p = dryOnly(q.azimuthDeg, 1.0);
        p.distance = q.distance;
        return p;
    });
    const size_t n = 48000;
    const double steady = maxCurvature(z, n / 4, n / 2 - 1000), jump = maxCurvature(z, n / 2 - 1000, n / 2 + 4000);
    check(jump < 4 * steady, "path: changing the shape has no click", fmt("curvature %.2fx steady state (limit 4)", jump / steady));
}

// A source outside the room is heard through the wall, and its reflections enter where it meets the wall.
void testOutsideRoom()
{
    const double fs = 48000;
    const Room room = Room::fromSize(10); // the front wall is 7.8 m ahead of the listener

    // Reflections arrive after the direct sound, wherever the source is.
    double worst = 1e9;
    for (double az : { 0.0, 45.0, 90.0 })
        for (double dist : { 2.0, 9.0, 15.0, 20.0 })
        {
            std::array<TapTarget, kNumTaps> taps;
            computeTaps(room, az, dist, 0.6, 0.35, fs, 0.0, 1.0, taps);
            const double direct = std::max(taps[0].delay[0], taps[0].delay[1]);
            for (int t = 1; t < kNumTaps; ++t)
                worst = std::min({ worst, taps[(size_t) t].delay[0] - direct, taps[(size_t) t].delay[1] - direct });
        }
    check(worst > 0, "outside: reflections arrive after the direct sound", fmt("earliest gap %.1f samples", worst));

    // Crossing the wall glides: no step in level from one centimetre to the next.
    auto levels = [&](double dist) {
        std::array<TapTarget, kNumTaps> taps;
        computeTaps(room, 0.0, dist, 0.6, 0.35, fs, 0.0, 1.0, taps);
        double refl = 0;
        for (int t = 1; t < kNumTaps; ++t)
            refl += (double) taps[(size_t) t].gain[0] * taps[(size_t) t].gain[0];
        return std::pair { 20 * std::log10((double) taps[0].gain[0]), 10 * std::log10(refl) };
    };
    double step = 0;
    for (double d = 7.0; d < 9.5; d += 0.01)
    {
        const auto a = levels(d), b = levels(d + 0.01);
        step = std::max({ step, std::abs(b.first - a.first), std::abs(b.second - a.second) });
    }
    check(step < 0.3, "outside: crossing the wall changes the level smoothly", fmt("largest step %.2f dB per cm", step));

    // Well outside, the direct sound is quieter and duller than at the same distance in a room big enough.
    Params p = dryOnly(0, 0.6);
    p.distance = 9.0;
    p.roomSize = 10;
    const Stereo out = impulse(p, fs, 4096);
    p.roomSize = 20;
    const Stereo in = impulse(p, fs, 4096);
    const double lo = 10 * std::log10(bandEnergy(out, 500, fs) / bandEnergy(in, 500, fs));
    const double hi = 10 * std::log10(bandEnergy(out, 8000, fs) / bandEnergy(in, 8000, fs));
    check(lo < -8 && lo > -10 && hi < lo - 6, "outside: the wall makes the source quieter and duller",
          fmt("%.1f dB at 500 Hz, %.1f dB at 8 kHz, against inside", lo, hi));
}

} // namespace

// Doppler switched back within its 20 ms crossfade (a host's automation, a double click) ends where the last
// switch says: an impulse a second later arrives at the latency reported for that state.
void testDopplerFastToggle()
{
    const double fs = 48000.0;
    bool ok = true;
    std::string detail;
    for (const bool startOn : { false, true })
    {
        SpatialEngine eng;
        eng.prepare(fs);
        Params p;
        p.mix = 0.0;
        p.doppler = startOn;
        const int block = 256, impulseAt = 48000;
        const size_t n = 96000;
        std::vector<float> in(n, 0.0f), l(n), r(n);
        in[(size_t) impulseAt] = 1.0f;
        for (size_t pos = 0; pos < n; pos += block)
        {
            const size_t b = pos / block;
            p.doppler = b < 20 ? startOn : b < 21 ? !startOn : startOn;   // over and back within one fade
            eng.setParams(p);
            eng.process(in.data() + pos, nullptr, l.data() + pos, r.data() + pos, (int) std::min<size_t>(block, n - pos));
        }
        size_t peak = 0;
        for (size_t i = 1; i < n; ++i)
            if (std::abs(l[i]) + std::abs(r[i]) > std::abs(l[peak]) + std::abs(r[peak]))
                peak = i;
        const long arrival = (long) peak - impulseAt;
        // The direct sound's head delay adds a few samples on top of the reported latency
        const bool good = std::abs(arrival - eng.latencySamples()) < 48;
        ok = ok && good;
        detail += fmt(startOn ? " on-off-on: arrives after %.0f, latency %.0f;" : " off-on-off: arrives after %.0f, latency %.0f;",
                      (double) arrival, (double) eng.latencySamples());
    }
    check(ok, "Doppler switched back within its crossfade ends in the right state", detail);
}

// The ear's place in the room. With Ear: the source keeps its place about the ear, so the direct sound stays
// and only the room answers differently. In Room: the source stays put and the ear moves away from it; a
// source that falls behind the ear lands on its side. Moving the ear does not click.
void testEar()
{
    const double fs = 48000;
    auto withEar = [](double earX) { Params p = dryOnly(30, 0.6); p.distance = 2.0; p.listenerX = earX; return p; };
    {
        const Stereo a = impulse(withEar(0.5), fs, 1024), b = impulse(withEar(0.3), fs, 1024);
        double diff = 0;
        for (size_t i = 0; i < a.l.size(); ++i)
            diff = std::max({ diff, (double) std::abs(a.l[i] - b.l[i]), (double) std::abs(a.r[i] - b.r[i]) });
        Params wa = withEar(0.5), wb = withEar(0.3);
        wa.mix = wb.mix = 1.0;
        wa.lateDb = wb.lateDb = -200.0;
        const Stereo ea = impulse(wa, fs, 48000), eb = impulse(wb, fs, 48000);
        double roomDiff = 0, roomAll = 0;
        for (size_t i = 0; i < ea.l.size(); ++i)
        {
            roomDiff += std::pow(ea.l[i] - eb.l[i], 2) + std::pow(ea.r[i] - eb.r[i], 2);
            roomAll += std::pow(ea.l[i], 2) + std::pow(ea.r[i], 2);
        }
        check(diff < 1e-6 && roomDiff > 0.05 * roomAll, "With Ear: the direct sound stays, the room changes",
              fmt("direct difference %.2g, reflections differ by %.0f %% of their energy", diff, 100.0 * roomDiff / roomAll));
    }
    {
        // A source 3 m ahead of the reference point; the ear 2 m to the right of it hears it 33.7 deg to the left
        Params inRoom = dryOnly(0, 0.6);
        inRoom.distance = 3.0;
        inRoom.pathInRoom = true;
        inRoom.listenerX = 0.5 + 2.0 / 10.0;
        Params same = dryOnly(-std::atan2(2.0, 3.0) * 180.0 / kPi, 0.6);
        same.distance = std::hypot(2.0, 3.0);
        const Stereo a = impulse(inRoom, fs, 1024), b = impulse(same, fs, 1024);
        double diff = 0;
        for (size_t i = 0; i < a.l.size(); ++i)
            diff = std::max({ diff, (double) std::abs(a.l[i] - b.l[i]), (double) std::abs(a.r[i] - b.r[i]) });
        const auto behind = seenFromEar({ 20.0, 1.0 }, 0.0, -3.0);
        check(diff < 1e-5 && std::abs(behind.azimuthDeg - 90.0) < 1e-9,
              "In Room: the source stays put; behind the ear it lands on the side",
              fmt("difference from a source at -33.7 deg, 3.61 m: %.2g; a source passed by the ear: %.1f deg", diff, behind.azimuthDeg));
    }
    {
        // Sweep the ear across 4 m while a tone plays through the whole room, then jump it back
        const size_t n = 3 * 48000;
        auto at = [](double t) {
            Params p;
            p.distance = 3.0;
            p.pathInRoom = true;
            p.listenerX = 0.3 + 0.4 * std::clamp((t - 1.0) / 1.0, 0.0, 1.0);
            if (t >= 2.2) p.listenerX = 0.3;   // and a jump back
            return p;
        };
        const Stereo y = sineThrough(440, 3.0, at);
        const double steady = maxCurvature(y, n / 6, n / 3 - 1000);
        const double moving = maxCurvature(y, n / 3, 2 * n / 3);
        const double jump = maxCurvature(y, (size_t) (2.2 * 48000) - 1000, (size_t) (2.2 * 48000) + 8000);
        check(moving < 4 * steady && jump < 4 * steady, "moving the ear has no click",
              fmt("curvature while moving %.2fx, on a jump of 4 m %.2fx steady state (limit 4)", moving / steady, jump / steady));
    }
}

int main(int argc, char** argv)
{
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    // Tests can run as separate processes, so the slow ones run side by side: name them to run only those, or give
    // --except and names to run all the others (so a new test is never left out). --render <folder> runs all.
    const std::pair<const char*, std::function<void()>> tests[] = {
        { "CentreIsFlat", [] { for (double fs : { 44100.0, 48000.0, 96000.0 }) { std::printf("       -- %s at %.0f Hz\n", "CentreIsFlat", fs); testCentreIsFlat(fs); } } },
        { "FarEar", [] { for (double fs : { 44100.0, 48000.0, 96000.0 }) { std::printf("       -- %s at %.0f Hz\n", "FarEarStaysAudible", fs); testFarEarStaysAudible(fs); } } },
        { "MirrorSymmetry", testMirrorSymmetry },
        { "MonoSum", testMonoSum },
        { "Latency", testLatencyIsReal },
        { "MonoOnStereoTrack", testMonoOnStereoTrack },
        { "LateReverb", [] { for (double fs : { 44100.0, 48000.0, 96000.0 }) { std::printf("       -- %s at %.0f Hz\n", "LateReverb", fs); testLateReverb(fs); } } },
        { "EarlyReflections", testEarlyReflectionsFollowSource },
        { "Automation", testAutomationIsSafe },
        { "PanJump", testPanJumpHasNoClick },
        { "ItdBandChange", testItdBandChangeHasNoClick },
        { "RoomPresence", testRoomPresence },
        { "DistanceMove", testDistanceMoveKeepsPitch },
        { "Doppler", testDoppler },
        { "Path", testPath },
        { "OutsideRoom", testOutsideRoom },
        { "Ear", testEar },
        { "DopplerFastToggle", testDopplerFastToggle },
    };
    const bool except = argc > 1 && std::strcmp(argv[1], "--except") == 0;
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

    std::printf("\n%s (%d failed)\n", failures == 0 ? "ALL PASSED" : "SOME FAILED", failures);
    return failures == 0 ? 0 : 1;
}
