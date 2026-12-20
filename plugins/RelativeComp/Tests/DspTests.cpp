// Numerical checks for the RelativeComp DSP core.
#include "RelativeCompDSP.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <random>
#include <string>
#include <vector>

namespace
{
constexpr double fs = 48000.0;
int failures = 0;

void check (bool ok, const std::string& what)
{
    std::printf ("[%s] %s\n", ok ? "PASS" : "FAIL", what.c_str());
    if (! ok) ++failures;
}

using Sig = std::vector<float>;

struct Out { Sig l, r; };

Out run (rc::Params p, const Sig& main, const Sig* key, bool keepLimiter = false)
{
    if (! keepLimiter) p.limiter = false;   // earlier tests check the core without the safety limiter
    rc::Engine e;
    e.prepare (fs);
    Out o { main, main };
    const int block = 256;
    for (size_t s = 0; s < main.size(); s += block)
    {
        const int n = (int) std::min<size_t> (block, main.size() - s);
        e.setParams (p);
        e.process (o.l.data() + s, o.r.data() + s,
                   key ? key->data() + s : nullptr, key ? key->data() + s : nullptr, n);
    }
    return o;
}

Sig sine (size_t n, double f, double rmsDb)
{
    const double a = std::pow (10.0, rmsDb / 20.0) * std::sqrt (2.0);
    Sig v (n);
    for (size_t i = 0; i < n; ++i) v[i] = (float) (a * std::sin (2.0 * rc::kPi * f * (double) i / fs));
    return v;
}

Sig noise (size_t n, double rmsDb, unsigned seed)
{
    std::mt19937 rng (seed);
    std::normal_distribution<double> d (0.0, std::pow (10.0, rmsDb / 20.0));
    Sig v (n);
    for (auto& x : v) x = (float) d (rng);
    return v;
}

Sig add (Sig a, const Sig& b) { for (size_t i = 0; i < a.size(); ++i) a[i] += b[i]; return a; }

double rmsDb (const Sig& s, size_t from, size_t to)
{
    double acc = 1e-30;
    for (size_t i = from; i < to; ++i) acc += (double) s[i] * s[i];
    return 10.0 * std::log10 (acc / (double) (to - from));
}

// Amplitude (dB re RMS) of frequency f over [from, to) via correlation
double toneDb (const Sig& s, double f, size_t from, size_t to)
{
    double re = 0, im = 0;
    for (size_t i = from; i < to; ++i)
    {
        const double ph = 2.0 * rc::kPi * f * (double) i / fs;
        re += s[i] * std::cos (ph); im += s[i] * std::sin (ph);
    }
    const double amp = 2.0 * std::sqrt (re * re + im * im) / (double) (to - from);
    return 20.0 * std::log10 (amp / std::sqrt (2.0) + 1e-30);
}

bool finite (const Out& o)
{
    for (size_t i = 0; i < o.l.size(); ++i)
        if (! std::isfinite (o.l[i]) || ! std::isfinite (o.r[i]) || std::abs (o.l[i]) > 100.0f) return false;
    return true;
}

std::string fmt (const char* f, double a, double b = 0, double c = 0)
{
    char buf[256]; std::snprintf (buf, sizeof buf, f, a, b, c); return buf;
}
} // namespace

int main()
{
    const size_t sec = (size_t) fs;

    std::puts ("== 1. Bands off = transparent ==");
    {
        rc::Params p; p.full.on = false;
        const auto in = noise (sec, -12, 1);
        const auto o = run (p, in, nullptr);
        double err = 0;
        for (size_t i = 0; i < in.size(); ++i) err = std::max (err, (double) std::abs (o.l[i] - in[i]));
        check (err < 1e-6, fmt ("Full, off: max err %.2e", err));
    }
    {
        rc::Params p; p.threeBand = true;
        for (auto& b : p.bands) b.on = false;
        Sig imp (16384, 0.0f); imp[0] = 1.0f;
        const auto o = run (p, imp, nullptr);
        double worst = 0, worstF = 0;
        for (double f = 20.0; f < 20000.0; f *= 1.1)
        {
            double re = 0, im = 0;
            for (size_t i = 0; i < o.l.size(); ++i)
            {
                re += o.l[i] * std::cos (2.0 * rc::kPi * f * (double) i / fs);
                im -= o.l[i] * std::sin (2.0 * rc::kPi * f * (double) i / fs);
            }
            const double db = 10.0 * std::log10 (re * re + im * im);
            if (std::abs (db) > std::abs (worst)) { worst = db; worstF = f; }
        }
        check (std::abs (worst) < 0.01, fmt ("3 Band, all off: magnitude flat, worst %+.4f dB at %.0f Hz", worst, worstF));
    }

    std::puts ("\n== 2. Comp: -10 dB sine, threshold -20, ratio 4 -> expect -17.5 dB ==");
    {
        rc::Params p; auto& b = p.full;
        b.mode = rc::Comp; b.threshDb = -20; b.ratio = 4; b.kneeDb = 0; b.attackMs = 1; b.releaseMs = 50;
        const auto in = sine (sec, 1000, -10);
        const auto o = run (p, in, nullptr);
        const double out = rmsDb (o.l, sec / 2, sec);
        check (std::abs (out + 17.5) < 0.3, fmt ("output %.2f dB", out));
    }

    std::puts ("\n== 3. Duck, 3 Band: key 60 Hz cuts only the low band of (80 Hz + 1 kHz) ==");
    {
        const auto main = add (sine (2 * sec, 80, -12), sine (2 * sec, 1000, -12));
        const auto key = sine (2 * sec, 60, -6);
        const size_t a = sec, z = 2 * sec;

        rc::Params p; p.threeBand = true; p.xLowHz = 150; p.xHighHz = 2500;
        auto& lo = p.bands[0];
        lo.mode = rc::Duck; lo.duckThreshDb = 0; lo.duckRatio = 4; lo.kneeDb = 0; lo.attackMs = 5; lo.releaseMs = 100;
        p.bands[1].on = false; p.bands[2].on = false;
        const auto o = run (p, main, &key);
        const double d80 = toneDb (o.l, 80, a, z) - toneDb (main, 80, a, z);
        const double d1k = toneDb (o.l, 1000, a, z) - toneDb (main, 1000, a, z);
        check (d80 < -3.5 && d80 > -6.0, fmt ("80 Hz changed by %+.2f dB (expect about -4.5 .. -5)", d80));
        check (std::abs (d1k) < 0.1, fmt ("1 kHz changed by %+.3f dB (expect 0)", d1k));

        rc::Params pf; pf.full = lo;
        const auto of = run (pf, main, &key);
        std::printf ("       (for comparison, Full-band duck changes 1 kHz by %+.2f dB)\n",
                     toneDb (of.l, 1000, a, z) - toneDb (main, 1000, a, z));

        // Compare against the same split with every band off (the crossover itself shifts phase)
        rc::Params off = p;
        for (auto& b : off.bands) b.on = false;
        const auto none = run (p, main, nullptr), ref = run (off, main, nullptr);
        double err = 0;
        for (size_t i = a; i < z; ++i) err = std::max (err, (double) std::abs (none.l[i] - ref.l[i]));
        check (err < 1e-4, fmt ("no key connected -> no ducking, max err %.2e", err));
    }

    std::puts ("\n== 4. Ride (Full): keep main - key at 0 dB, up and down, hold on silence ==");
    for (bool weighting : { false, true })
    {
        // main constant -20 dB; key: -20, -10, -30, silence (1 s each)
        const auto main = noise (4 * sec, -20, 7);
        Sig key = noise (4 * sec, 0, 8);
        const double keyDb[4] = { -20, -10, -30, -200 };
        for (size_t i = 0; i < key.size(); ++i) key[i] *= (float) std::pow (10.0, keyDb[i / sec] / 20.0);

        rc::Params p; p.weighting = weighting; auto& b = p.full;
        b.mode = rc::Ride; b.targetDb = 0; b.amount = 1; b.attackMs = 50; b.releaseMs = 50;
        b.maxBoostDb = 12; b.maxCutDb = 12; b.floorDb = -60;
        const auto o = run (p, main, &key);

        const double expect[4] = { 0, 10, -10, -10 };
        const char* label[4] = { "key -20 (equal)", "key -10 (louder)", "key -30 (quieter)", "key silent (hold)" };
        for (int s = 0; s < 4; ++s)
        {
            const size_t from = (size_t) s * sec + (size_t) (0.6 * fs), to = (size_t) (s + 1) * sec;
            const double g = rmsDb (o.l, from, to) - rmsDb (main, from, to);
            check (std::abs (g - expect[s]) < 0.5,
                   std::string (weighting ? "[weighted] " : "[plain]    ") + label[s] + fmt (": gain %+.2f dB (expect %+.0f)", g, expect[s]));
        }
    }

    std::puts ("\n== 4a. Weighting hears a high key louder than a low main of the same level ==");
    {
        // main 100 Hz, key 3 kHz, both -20 dB rms. Unweighted they are equal; weighted, the key counts louder,
        // so Ride lifts the main. Identical noise on both sides could not tell the weighting from none.
        const auto main = sine (2 * sec, 100, -20), key = sine (2 * sec, 3000, -20);
        double g[2];
        for (int w = 0; w < 2; ++w)
        {
            rc::Params p; p.weighting = w == 1; auto& b = p.full;
            b.mode = rc::Ride; b.targetDb = 0; b.amount = 1; b.attackMs = 50; b.releaseMs = 50;
            b.maxBoostDb = 12; b.maxCutDb = 12; b.floorDb = -60;
            const auto o = run (p, main, &key);
            g[w] = rmsDb (o.l, sec, 2 * sec) - rmsDb (main, sec, 2 * sec);
        }
        check (std::abs (g[0]) < 0.5 && g[1] - g[0] > 2.0,
               fmt ("gain unweighted %+.2f dB (expect 0), weighted %+.2f dB (expect at least 2 dB more)", g[0], g[1]));
    }

    std::puts ("\n== 4b. Ride follows a slow fade of the key (-20 -> -32 dB over 3 s) ==");
    {
        const auto main = noise (4 * sec, -20, 21);
        Sig key = noise (4 * sec, 0, 22);
        for (size_t i = 0; i < key.size(); ++i)
        {
            const double t = std::min (1.0, (double) i / (3.0 * fs));
            key[i] *= (float) std::pow (10.0, (-20.0 - 12.0 * t) / 20.0);
        }
        rc::Params p; p.weighting = false; auto& b = p.full;
        b.mode = rc::Ride; b.amount = 1; b.attackMs = 100; b.releaseMs = 100; b.maxCutDb = 24;
        const auto o = run (p, main, &key);
        const double g = rmsDb (o.l, (size_t) (3.5 * fs), 4 * sec) - rmsDb (main, (size_t) (3.5 * fs), 4 * sec);
        check (std::abs (g + 12.0) < 0.7, fmt ("gain at end %+.2f dB (expect -12)", g));
    }

    std::puts ("\n== 5. Ride limits: key +20 dB louder, Max Boost 6 -> +6 ==");
    {
        const auto main = noise (2 * sec, -30, 3);
        const auto key = noise (2 * sec, -10, 4);
        rc::Params p; auto& b = p.full;
        b.mode = rc::Ride; b.amount = 1; b.maxBoostDb = 6; b.attackMs = 20; b.releaseMs = 20;
        const auto o = run (p, main, &key);
        const double g = rmsDb (o.l, sec, 2 * sec) - rmsDb (main, sec, 2 * sec);
        check (std::abs (g - 6.0) < 0.3, fmt ("gain %+.2f dB", g));
    }

    std::puts ("\n== 6. Lookahead ==");
    {
        rc::Params p; p.lookahead = true; p.full.on = false; p.limiter = false;
        rc::Engine e; e.prepare (fs); e.setParams (p);
        const int lat = e.getLatency();
        const auto in = noise (sec, -12, 5);
        const auto o = run (p, in, nullptr);
        double err = 0;
        for (size_t i = (size_t) lat; i < in.size(); ++i) err = std::max (err, (double) std::abs (o.l[i] - in[i - (size_t) lat]));
        check (lat == 240 && err < 1e-6, fmt ("latency %.0f samples (5 ms), delayed copy err %.2e", lat, err));

        // A sudden burst is caught before it reaches the output
        Sig burst (sec, 0.0f);
        for (size_t i = sec / 2; i < sec; ++i) burst[i] = (float) (std::sin (2.0 * rc::kPi * 1000.0 * (double) i / fs));
        rc::Params pc; pc.lookahead = true; auto& b = pc.full;
        b.mode = rc::Comp; b.threshDb = -20; b.ratio = 20; b.kneeDb = 0; b.attackMs = 1; b.releaseMs = 100;
        rc::Params pn = pc; pn.lookahead = false;
        const auto withLa = run (pc, burst, nullptr), without = run (pn, burst, nullptr);
        double peakLa = 0, peakNo = 0;
        for (size_t i = 0; i < sec; ++i) { peakLa = std::max (peakLa, (double) std::abs (withLa.l[i])); peakNo = std::max (peakNo, (double) std::abs (without.l[i])); }
        check (peakLa < peakNo, fmt ("onset peak with lookahead %.2f dBFS < without %.2f dBFS",
                                     20 * std::log10 (peakLa), 20 * std::log10 (peakNo)));
    }

    std::puts ("\n== 6b. Lookahead turned off and on again ==");
    {
        // While Lookahead is off the delay lines are bypassed; turning it on again must not replay
        // what they held from before
        rc::Params on; on.lookahead = true; on.full.on = false; on.limiter = false;
        rc::Params off = on; off.lookahead = false;
        rc::Engine e; e.prepare (fs);
        const auto loud = noise (sec / 4, -6, 31);
        auto feed = [&] (const rc::Params& p, Sig x)
        {
            for (size_t s = 0; s < x.size(); s += 256)
            {
                const int n = (int) std::min<size_t> (256, x.size() - s);
                Sig r (x.begin() + (long) s, x.begin() + (long) s + n);
                e.setParams (p);
                e.process (x.data() + s, r.data(), nullptr, nullptr, n);
            }
            return x;
        };
        feed (on, loud);
        feed (off, loud);
        const auto o = feed (on, Sig (2048, 0.0f));
        double peak = 0;
        for (float v : o) peak = std::max (peak, (double) std::abs (v));
        check (peak < 1e-9, fmt ("silence after turning Lookahead on again: peak %.2e (expect 0)", peak));
    }

    std::puts ("\n== 7. Link: Mid/High take Low's settings but keep their own On/Mode ==");
    {
        rc::Params p; p.link = true;
        p.bands[0].threshDb = -33; p.bands[0].attackMs = 7;
        p.bands[1].threshDb = -5;  p.bands[1].mode = rc::Ride; p.bands[1].on = false;
        const auto e1 = rc::Engine::effectiveBand (p, 1);
        check (e1.threshDb == -33 && e1.attackMs == 7 && e1.mode == rc::Ride && ! e1.on, "linked values applied");
        p.link = false;
        check (rc::Engine::effectiveBand (p, 1).threshDb == -5, "unlinked keeps own values");
    }

    std::puts ("\n== 8. Extreme settings stay finite ==");
    {
        const auto main = noise (sec, 0, 11), key = noise (sec, 6, 12);
        rc::Params p; p.threeBand = true; p.lookahead = true; p.xLowHz = 20; p.xHighHz = 20000;
        for (auto& b : p.bands) { b.mode = rc::Ride; b.maxBoostDb = 24; b.attackMs = 0.1f; b.releaseMs = 5; b.gainDb = 12; }
        bool ok = finite (run (p, main, &key));
        for (auto& b : p.bands) { b.mode = rc::Comp; b.ratio = 20; b.threshDb = -60; b.kneeDb = 24; }
        ok = ok && finite (run (p, main, &key));
        ok = ok && finite (run (p, main, &key, true));   // and with the safety limiter
        check (ok, "no NaN / blow-up (also with the limiter)");
    }

    std::puts ("\n== 9. High / low pass (Butterworth) ==");
    {
        const size_t from = sec / 2, to = sec;
        auto toneThrough = [&] (rc::Params p, double f)
        {
            p.full.on = false;
            const auto in = sine (sec, f, -12);
            return toneDb (run (p, in, nullptr).l, f, from, to) - toneDb (in, f, from, to);
        };
        rc::Params h; h.hpfHz = 100; h.hpfOrder = 4;
        const double a50 = toneThrough (h, 50), a100 = toneThrough (h, 100), a1k = toneThrough (h, 1000);
        check (std::abs (a50 + 24.1) < 0.5 && std::abs (a100 + 3.0) < 0.2 && std::abs (a1k) < 0.05,
               fmt ("HPF 100 Hz 24 dB/oct: 50 Hz %+.2f (expect -24.1), 100 Hz %+.2f (-3.0), 1 kHz %+.3f dB", a50, a100, a1k));
        rc::Params l; l.lpfHz = 2000; l.lpfOrder = 2;
        const double b4k = toneThrough (l, 4000), b200 = toneThrough (l, 200);
        check (std::abs (b4k + 12.3) < 0.6 && std::abs (b200) < 0.05,
               fmt ("LPF 2 kHz 12 dB/oct: 4 kHz %+.2f (expect about -12.3), 200 Hz %+.3f dB", b4k, b200));
        bool slopesOk = true;
        std::string detail;
        for (int order : rc::filterOrders)
        {
            rc::Params s; s.hpfHz = 200; s.hpfOrder = order;
            const double got = toneThrough (s, 100), want = -10.0 * std::log10 (1.0 + std::pow (2.0, 2.0 * order));
            slopesOk = slopesOk && std::abs (got - want) < 0.5;
            detail += fmt (" %.0f:%+.1f", order * 6, got);
        }
        check (slopesOk, "HPF 200 Hz, one octave below, per slope (dB/oct:dB)" + detail);

        // The whole range: a high pass up in the treble and a low pass down in the bass
        rc::Params hh; hh.hpfHz = 5000; hh.hpfOrder = 4;
        const double c25 = toneThrough (hh, 2500), c15 = toneThrough (hh, 15000);
        check (std::abs (c25 + 24.1) < 1.0 && std::abs (c15) < 0.2,
               fmt ("HPF 5 kHz 24 dB/oct: 2.5 kHz %+.2f (expect about -24.1), 15 kHz %+.3f dB", c25, c15));
        rc::Params ll; ll.lpfHz = 300; ll.lpfOrder = 4;
        const double d600 = toneThrough (ll, 600), d60 = toneThrough (ll, 60);
        check (std::abs (d600 + 24.1) < 1.0 && std::abs (d60) < 0.2,
               fmt ("LPF 300 Hz 24 dB/oct: 600 Hz %+.2f (expect about -24.1), 60 Hz %+.3f dB", d600, d60));
    }

    std::puts ("\n== 9b. Pass filters change without clicks ==");
    {
        // A 1 kHz tone; halfway through, the filter settings change at a block boundary. The largest step
        // between neighbouring output samples must stay near the tone's own (no jump in the waveform).
        auto worstStep = [&] (rc::Params before, rc::Params after)
        {
            before.full.on = after.full.on = false;
            before.limiter = after.limiter = false;
            const auto in = sine (sec, 1000, -12);
            rc::Engine e;
            e.prepare (fs);
            Sig o = in, r = in;
            const int block = 256;
            for (size_t s0 = 0; s0 < in.size(); s0 += block)
            {
                const int n = (int) std::min<size_t> (block, in.size() - s0);
                e.setParams (s0 < in.size() / 2 ? before : after);
                e.process (o.data() + s0, r.data() + s0, nullptr, nullptr, n);
            }
            double step = 0, ref = 0;
            for (size_t i = in.size() / 4; i < in.size(); ++i)
            {
                step = std::max (step, (double) std::abs (o[i] - o[i - 1]));
                ref  = std::max (ref,  (double) std::abs (in[i] - in[i - 1]));
            }
            return step / ref;
        };
        rc::Params off;                               // both filters off
        rc::Params lp; lp.lpfHz = 300; lp.lpfOrder = 4;
        rc::Params lpHi = lp; lpHi.lpfHz = 8000;
        rc::Params lp2; lp2.lpfHz = 1500; lp2.lpfOrder = 2;   // the tone passes, so a slope change is audible
        rc::Params lp8 = lp2; lp8.lpfOrder = 8;
        rc::Params hp; hp.hpfHz = 3000; hp.hpfOrder = 4;
        const double on = worstStep (off, lp), offAgain = worstStep (lp, off), jump = worstStep (lp, lpHi),
                     slope = worstStep (lp2, lp8), hpOn = worstStep (off, hp);
        const double worst = std::max ({ on, offAgain, jump, slope, hpOn });
        check (worst < 1.2, fmt ("largest step / tone's step: LPF on %.2f, off %.2f, 300 Hz -> 8 kHz %.2f", on, offAgain, jump)
                            + fmt (", 1.5 kHz 12 -> 48 dB/oct %.2f, HPF 3 kHz on %.2f (expect < 1.2)", slope, hpOn));
    }

    std::puts ("\n== 10. Peak safety limiter ==");
    {
        rc::Params p; p.full.on = false; p.limiter = true; p.ceilingDb = -1.0f; p.outputDb = 12.0f;
        rc::Engine e; e.prepare (fs); e.setParams (p);
        const int lat = e.getLatency();
        rc::Params pl = p; pl.lookahead = true;
        rc::Engine e2; e2.prepare (fs); e2.setParams (pl);
        check (lat == 47 && e2.getLatency() == 287, fmt ("latency %.0f samples alone, %.0f with lookahead (expect 47, 287)", lat, e2.getLatency()));

        auto loud = add (noise (sec, 0, 21), sine (sec, 60, 0));
        for (size_t i = sec / 3; i < sec / 3 + 200; ++i) loud[i] *= 8.0f;   // sharp spikes
        const auto o = run (p, loud, nullptr, true);
        double peak = 0;
        for (size_t i = 0; i < o.l.size(); ++i) peak = std::max (peak, (double) std::max (std::abs (o.l[i]), std::abs (o.r[i])));
        const double ceil = std::pow (10.0, -1.0 / 20.0);
        check (peak <= ceil * 1.00001, fmt ("hot input +12 dB: output peak %.3f dBFS (ceiling -1.0)", 20.0 * std::log10 (peak)));

        rc::Params q = p; q.outputDb = 0.0f;
        const auto quiet = noise (sec, -30, 22);
        const auto oq = run (q, quiet, nullptr, true);
        double err = 0;
        for (size_t i = (size_t) lat; i < quiet.size(); ++i) err = std::max (err, (double) std::abs (oq.l[i] - quiet[i - (size_t) lat]));
        check (err < 1e-6, fmt ("below the ceiling: untouched (delayed copy err %.2e)", err));

        // After a spike the limiter lets go again: a quiet passage 0.5 s later is back to its own level
        auto spiky = noise (2 * sec, -30, 23);
        for (size_t i = sec / 2; i < sec / 2 + 100; ++i) spiky[i] = 4.0f;
        const auto os = run (q, spiky, nullptr, true);
        const double back = rmsDb (os.l, sec + (size_t) lat, 2 * sec) - rmsDb (spiky, sec, 2 * sec - (size_t) lat);
        check (std::abs (back) < 0.1, fmt ("recovers after a spike: level 0.5 s later %+.3f dB (expect 0)", back));
    }

    std::puts ("\n== 11. Other sample rates: Comp level, 3 Band flat when off, latency with lookahead ==");
    for (double rate : { 44100.0, 96000.0 })
    {
        auto runAt = [rate] (const rc::Params& p, const Sig& in)
        {
            rc::Engine e; e.prepare (rate);
            Sig l (in), r (in);
            for (size_t s = 0; s < in.size(); s += 256)
            {
                const int n = (int) std::min<size_t> (256, in.size() - s);
                e.setParams (p);
                e.process (l.data() + s, r.data() + s, nullptr, nullptr, n);
            }
            return l;
        };
        const size_t len = (size_t) rate;
        Sig in (len);
        for (size_t i = 0; i < len; ++i) in[i] = (float) (std::pow (10.0, -10.0 / 20.0) * std::sqrt (2.0) * std::sin (2.0 * rc::kPi * 1000.0 * (double) i / rate));
        rc::Params p; p.limiter = false; auto& b = p.full;
        b.mode = rc::Comp; b.threshDb = -20; b.ratio = 4; b.kneeDb = 0; b.attackMs = 1; b.releaseMs = 50;
        const double out = rmsDb (runAt (p, in), len / 2, len);

        rc::Params off; off.limiter = false; off.threeBand = true;
        for (auto& band : off.bands) band.on = false;
        const auto o = runAt (off, in);
        const double flat = rmsDb (o, len / 2, len) - rmsDb (in, len / 2, len);

        rc::Params la; la.lookahead = true; la.limiter = false;
        rc::Engine e; e.prepare (rate); e.setParams (la);
        const int want = (int) std::lround (0.005 * rate);
        check (std::abs (out + 17.5) < 0.3 && std::abs (flat) < 0.05 && e.getLatency() == want,
               fmt ("%.0f Hz: Comp %.2f dB (expect -17.5), 3 Band off %+.3f dB, ", rate, out, flat)
                   + fmt ("lookahead latency %.0f (expect %.0f)", e.getLatency(), want));
    }

    std::puts ("\n== 12. Switching Full / 3 Band and the mode has no click ==");
    {
        // 1 kHz at -10 dB, compressed; the setting changes at 0.5 s. A click is broadband, so the output is
        // high-passed at 6 kHz (two sections) and its peak after the change is compared with the tone.
        const auto in = sine (sec, 1000, -10);
        auto clickDb = [&] (rc::Params a, rc::Params bP)
        {
            rc::Engine e; e.prepare (fs);
            Sig l (in), r (in);
            for (size_t s = 0; s < in.size(); s += 256)
            {
                const int n = (int) std::min<size_t> (256, in.size() - s);
                e.setParams (s < sec / 2 ? a : bP);
                e.process (l.data() + s, r.data() + s, nullptr, nullptr, n);
            }
            const double w = 2.0 * rc::kPi * 6000.0 / fs, cw = std::cos (w), al = std::sin (w) / (2.0 * 0.7071);
            const double b0 = (1 + cw) / 2 / (1 + al), b1 = -(1 + cw) / (1 + al), a1 = -2 * cw / (1 + al), a2 = (1 - al) / (1 + al);
            double x1 = 0, x2 = 0, y1 = 0, y2 = 0, u1 = 0, u2 = 0, v1 = 0, v2 = 0, m = 0;
            for (size_t i = 0; i < sec / 2 + sec / 10; ++i)
            {
                const double y = b0 * l[i] + b1 * x1 + b0 * x2 - a1 * y1 - a2 * y2;
                x2 = x1; x1 = l[i]; y2 = y1; y1 = y;
                const double v = b0 * y + b1 * u1 + b0 * u2 - a1 * v1 - a2 * v2;
                u2 = u1; u1 = y; v2 = v1; v1 = v;
                if (i >= sec / 2) m = std::max (m, std::abs (v));
            }
            return 20.0 * std::log10 (m / (std::pow (10.0, -10.0 / 20.0) * std::sqrt (2.0)) + 1e-12);
        };
        rc::Params full; full.limiter = false;
        full.full.mode = rc::Comp; full.full.threshDb = -20; full.full.ratio = 4;
        rc::Params three = full; three.threeBand = true;
        for (auto& band : three.bands) { band.mode = rc::Comp; band.threshDb = -20; band.ratio = 4; }
        rc::Params duck = full; duck.full.mode = rc::Duck;
        const double d1 = clickDb (full, three), d2 = clickDb (three, full), d3 = clickDb (full, duck);
        check (std::max ({ d1, d2, d3 }) < -40.0,
               fmt ("above 6 kHz after the change, re the tone: Full -> 3 Band %.1f dB, back %.1f dB, Comp -> Duck %.1f dB (limit -40)", d1, d2, d3));
    }

    std::puts ("\n== 13. The curve the editor draws is the gain a band settles at ==");
    {
        // Steady levels straight into one band; after 2 s the gain must sit on staticGainDb.
        struct Case { int mode; double mainDb, keyDb; };
        const Case cases[] = { { rc::Comp, -30, -200 }, { rc::Comp, -21, -200 }, { rc::Comp, -8, -200 },
                               { rc::Duck, -20, -22 }, { rc::Duck, -20, -18 }, { rc::Duck, -20, -4 },
                               { rc::Ride, -20, -30 }, { rc::Ride, -20, -16 }, { rc::Ride, -20, 0 } };
        double worst = 0;
        std::string where;
        for (const auto& c : cases)
        {
            rc::BandParams bp; bp.mode = c.mode; bp.attackMs = 5; bp.releaseMs = 20; bp.maxCutDb = 12; bp.maxBoostDb = 6;
            bp.amount = 0.8f; bp.targetDb = 2;
            rc::BandDynamics d; d.prepare (fs); d.setParams (bp);
            const double pm = std::pow (10.0, c.mainDb / 10.0), pk = c.keyDb < -150 ? 0.0 : std::pow (10.0, c.keyDb / 10.0);
            for (size_t i = 0; i < 2 * sec; ++i) d.process (pm, pk);
            const double x = c.mode == rc::Comp ? c.mainDb : c.mode == rc::Duck ? c.keyDb - c.mainDb : c.mainDb - c.keyDb;
            const double err = std::abs (d.gainDb() - rc::staticGainDb (bp, x));
            if (err > worst) { worst = err; where = std::string (c.mode == rc::Comp ? "Comp" : c.mode == rc::Duck ? "Duck" : "Ride") + fmt (" at x %+.0f", x); }
        }
        check (worst < 0.01, fmt ("largest difference %.4f dB", worst) + " (" + where + ")");
    }

    std::printf ("\n%s (%d failure%s)\n", failures == 0 ? "ALL PASSED" : "FAILED", failures, failures == 1 ? "" : "s");
    return failures == 0 ? 0 : 1;
}
