// Numerical checks for the WideChorus DSP core.
#include "WideChorusDSP.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <string>
#include <vector>

namespace
{
int failures = 0;

void check (bool ok, const std::string& what)
{
    std::printf ("[%s] %s\n", ok ? "PASS" : "FAIL", what.c_str());
    if (! ok) ++failures;
}

struct Stereo { std::vector<float> l, r; int latency = 0; };

Stereo run (const wc::Params& p, const std::vector<float>& in, double fs)
{
    wc::Engine e;
    e.prepare (fs);
    Stereo out { std::vector<float> (in.size()), std::vector<float> (in.size()), e.getLatency() };
    const int block = 480;
    for (size_t start = 0; start < in.size(); start += block)
    {
        const int n = (int) std::min<size_t> (block, in.size() - start);
        e.setParams (p);
        e.process (in.data() + start, out.l.data() + start, out.r.data() + start, n);
    }
    return out;
}

Stereo runStereo (const wc::Params& p, const std::vector<float>& inL, const std::vector<float>& inR, double fs)
{
    wc::Engine e;
    e.prepare (fs);
    Stereo out { std::vector<float> (inL.size()), std::vector<float> (inL.size()), e.getLatency() };
    const int block = 480;
    for (size_t start = 0; start < inL.size(); start += block)
    {
        const int n = (int) std::min<size_t> (block, inL.size() - start);
        e.setParams (p);
        e.process (inL.data() + start, inR.data() + start, out.l.data() + start, out.r.data() + start, n);
    }
    return out;
}

std::vector<float> noise (size_t n, unsigned seed = 1)
{
    std::mt19937 rng (seed);
    std::uniform_real_distribution<float> d (-0.5f, 0.5f);
    std::vector<float> v (n);
    for (auto& x : v) x = d (rng);
    return v;
}

// Band-limited sawtooth (vocal/guitar-like harmonic series)
std::vector<float> saw (size_t n, double f0, double fs)
{
    std::vector<float> v (n, 0.0f);
    const int harmonics = (int) (16000.0 / f0);
    for (int k = 1; k <= harmonics; ++k)
        for (size_t i = 0; i < n; ++i)
            v[i] += (float) (0.3 * std::sin (2.0 * wc::kPi * f0 * k * (double) i / fs) / k);
    return v;
}

double balanceDb (const Stereo& s, size_t skip)
{
    double ll = 1e-20, rr = 1e-20;
    for (size_t i = skip; i < s.l.size(); ++i) { ll += (double) s.l[i] * s.l[i]; rr += (double) s.r[i] * s.r[i]; }
    return 10.0 * std::log10 (ll / rr);
}

double correlation (const Stereo& s, size_t skip)
{
    double ll = 1e-20, rr = 1e-20, lr = 0;
    for (size_t i = skip; i < s.l.size(); ++i)
    {
        ll += (double) s.l[i] * s.l[i]; rr += (double) s.r[i] * s.r[i]; lr += (double) s.l[i] * s.r[i];
    }
    return lr / std::sqrt (ll * rr);
}

// max |(L+R)/2 - x(t - latency)|
double monoError (const Stereo& s, const std::vector<float>& in)
{
    double m = 0;
    for (size_t i = (size_t) s.latency; i < in.size(); ++i)
        m = std::max (m, (double) std::abs (0.5f * (s.l[i] + s.r[i]) - in[i - (size_t) s.latency]));
    return m;
}

bool finite (const Stereo& s)
{
    for (size_t i = 0; i < s.l.size(); ++i)
        if (! std::isfinite (s.l[i]) || ! std::isfinite (s.r[i]) || std::abs (s.l[i]) > 10.0f) return false;
    return true;
}
} // namespace

int main (int argc, char** argv)
{
    // Sample rates can run as separate processes (e.g. "44100"), so they run side by side; none runs all three
    for (double fs : { 44100.0, 48000.0, 96000.0 })
    {
        bool on = argc < 2;
        for (int k = 1; k < argc; ++k) on = on || std::atof (argv[k]) == fs;
        if (! on) continue;
        std::printf ("\n######## sample rate %.0f Hz ########\n", fs);
        const size_t n = (size_t) (2.0 * fs);
        const size_t skip = (size_t) (0.2 * fs);
        const auto white = noise (n);

        std::puts ("== 1. Mono sum restores the original (chorus off) ==");
        for (float width : { 0.3f, 0.6f, 1.0f })
            for (float monoBelow : { 20.0f, 250.0f, 3000.0f })
            {
                wc::Params p; p.width = width; p.monoBelowHz = monoBelow;
                const auto out = run (p, white, fs);
                char buf[200];
                std::snprintf (buf, sizeof buf, "width=%3.0f%% monoBelow=%4.0f  latency=%d smp  max err=%.2e",
                               width * 100, monoBelow, out.latency, monoError (out, white));
                check (monoError (out, white) < 1e-5 && finite (out), buf);
            }

        std::puts ("== 2. Everything off = transparent (delayed by latency only) ==");
        {
            wc::Params p; p.wideOn = false; p.chorusOn = false;
            const auto out = run (p, white, fs);
            double err = 0;
            for (size_t i = (size_t) out.latency; i < n; ++i)
            {
                const float x = white[i - (size_t) out.latency];
                err = std::max ({ err, (double) std::abs (out.l[i] - x), (double) std::abs (out.r[i] - x) });
            }
            check (err < 1e-6, "L == R == input, max err " + std::to_string (err));
        }

        std::puts ("== 3. Attack: L is the exact time mirror of R (no channel leads) ==");
        {
            const size_t c = 1000;
            std::vector<float> click ((size_t) (0.2 * fs), 0.0f);
            click[c] = 1.0f;
            wc::Params p; p.width = 1.0f; p.monoBelowHz = 100.0f;
            const auto out = run (p, click, fs);
            const size_t centre = c + (size_t) out.latency;
            double diff = 0;
            for (size_t k = 1; k <= (size_t) out.latency; ++k)
                diff = std::max (diff, (double) std::abs (out.l[centre + k] - out.r[centre - k]));
            const bool peakEqual = std::abs (out.l[centre] - out.r[centre]) < 1e-6;
            check (diff < 1e-6 && peakEqual, "max |L(t0+k) - R(t0-k)| = " + std::to_string (diff));
        }

        std::puts ("== 4. L/R balance on white noise (|dB| < 0.1) ==");
        for (float width : { 0.6f, 1.0f })
        {
            wc::Params p; p.width = width;
            const auto out = run (p, white, fs);
            const double b = balanceDb (out, skip);
            char buf[160];
            // Widening must actually pull the sides apart (a silent side path would still pass the balance)
            const double corrLimit = width > 0.9f ? 0.75 : 0.9;
            std::snprintf (buf, sizeof buf, "width=%3.0f%%  balance=%+.3f dB  corr=%+.2f (limit %.2f)", width * 100, b, correlation (out, skip), corrLimit);
            check (std::abs (b) < 0.1 && correlation (out, skip) < corrLimit, buf);
        }

        std::puts ("== 4b. Mono Below keeps low notes centred and widens the rest ==");
        {
            auto sine = [fs] (double f) { std::vector<float> x ((size_t) fs); for (size_t i = 0; i < x.size(); ++i) x[i] = 0.3f * (float) std::sin (2.0 * 3.141592653589793 * f * (double) i / fs); return x; };
            wc::Params p; p.width = 1.0f; p.monoBelowHz = 1000.0f;
            const double low = correlation (run (p, sine (200.0), fs), skip), high = correlation (run (p, sine (4000.0), fs), skip);
            char buf[160];
            std::snprintf (buf, sizeof buf, "monoBelow=1000  corr at 200 Hz %+.3f (want > 0.99), at 4 kHz %+.2f (want < 0.9)", low, high);
            check (low > 0.99 && high < 0.9, buf);
        }

        std::puts ("== 5. L/R balance on every semitone E2..A5, harmonic tones (|dB| < 0.5) ==");
        for (float width : { 0.6f, 1.0f })
            for (float monoBelow : { 250.0f, 1000.0f })
            {
                double worst = 0, worstF = 0;
                for (double f0 = 82.41; f0 < 900.0; f0 *= 1.059463)
                {
                    wc::Params p; p.width = width; p.monoBelowHz = monoBelow;
                    const auto out = run (p, saw ((size_t) (0.4 * fs), f0, fs), fs);
                    const double b = balanceDb (out, (size_t) (0.1 * fs));
                    if (std::abs (b) > std::abs (worst)) { worst = b; worstF = f0; }
                }
                char buf[160];
                std::snprintf (buf, sizeof buf, "width=%3.0f%% monoBelow=%4.0f  worst note: %+.3f dB at %.0f Hz",
                               width * 100, monoBelow, worst, worstF);
                check (std::abs (worst) < 0.5, buf);
            }

        std::puts ("== 6. Chorus: balance ==");
        for (float mix : { 0.5f, 1.0f })
            for (float depth : { 0.3f, 1.0f })
            {
                wc::Params p; p.wideOn = false; p.chorusOn = true; p.mix = mix; p.depth = depth; p.rateHz = 0.5f;
                const auto out = run (p, white, fs);
                const double b = balanceDb (out, skip);
                char buf[160];
                    // The chorus must be heard: left and right drift apart
                const double corrLimit = mix > 0.9f ? 0.3 : 0.7;
                std::snprintf (buf, sizeof buf, "mix=%3.0f%% depth=%3.0f%%  balance=%+.2f dB  corr=%+.2f (limit %.1f)",
                               mix * 100, depth * 100, b, correlation (out, skip), corrLimit);
                check (std::abs (b) < 0.5 && finite (out) && correlation (out, skip) < corrLimit, buf);
            }

        std::puts ("== 7. Chorus + Wide together, extreme settings stay finite and balanced ==");
        {
            wc::Params p; p.chorusOn = true; p.mix = 1.0f; p.depth = 1.0f; p.rateHz = 5.0f; p.delayMs = 5.0f;
            p.width = 1.0f; p.monoBelowHz = 20.0f; p.sideToneHz = 20000.0f;
            const auto out = run (p, white, fs);
            check (finite (out) && std::abs (balanceDb (out, skip)) < 0.5,
                   "no NaN / blow-up, balance " + std::to_string (balanceDb (out, skip)) + " dB");
        }
        {
            wc::Params p; p.monoBelowHz = 3000.0f; p.sideToneHz = 1000.0f; // empty band
            const auto out = run (p, white, fs);
            check (finite (out) && monoError (out, white) < 1e-5, "Mono Below above Side Tone -> no side, no error");
        }

        std::puts ("== 8. Changing a setting has no click ==");
        {
            // A 440 Hz tone; the setting changes at 0.5 s.
            const size_t len = (size_t) fs;
            std::vector<float> tone (len);
            for (size_t i = 0; i < len; ++i) tone[i] = 0.3f * (float) std::sin (2.0 * 3.141592653589793 * 440.0 * (double) i / fs);
            struct Change { const char* what; wc::Params a, b; };
            std::vector<Change> changes;
            { Change c { "Mono Below 250 -> 2000 Hz", {}, {} }; c.a.width = c.b.width = 1.0f; c.a.monoBelowHz = 250.0f; c.b.monoBelowHz = 2000.0f; changes.push_back (c); }
            { Change c { "Side Tone 12 k -> 300 Hz", {}, {} }; c.a.width = c.b.width = 1.0f; c.a.sideToneHz = 12000.0f; c.b.sideToneHz = 300.0f; changes.push_back (c); }
            { Change c { "Wide on -> off", {}, {} }; c.a.width = c.b.width = 1.0f; c.b.wideOn = false; changes.push_back (c); }
            { Change c { "Chorus off -> on", {}, {} }; c.b.chorusOn = true; c.b.mix = 1.0f; changes.push_back (c); }
            { Change c { "Chorus delay 5 -> 25 ms", {}, {} }; c.a.chorusOn = c.b.chorusOn = true; c.a.delayMs = 5.0f; c.b.delayMs = 25.0f; changes.push_back (c); }
            for (const auto& c : changes)
            {
                wc::Engine e;
                e.prepare (fs);
                Stereo out { std::vector<float> (len), std::vector<float> (len), e.getLatency() };
                for (size_t start = 0; start < len; start += 480)
                {
                    e.setParams (start < len / 2 ? c.a : c.b);
                    e.process (tone.data() + start, out.l.data() + start, out.r.data() + start, (int) std::min<size_t> (480, len - start));
                }
                // A click is broadband: high-pass both ears at 6 kHz (two RBJ sections) and compare the peak right
                // after the change with the steady tone either side. The chorus delay glides (a brief pitch bend),
                // which bends the waveform but adds almost nothing up there.
                auto highPeak = [&] (double from, double to)
                {
                    const double w = 2.0 * 3.141592653589793 * 6000.0 / fs, cw = std::cos (w), al = std::sin (w) / (2.0 * 0.7071);
                    const double b0 = (1 + cw) / 2 / (1 + al), b1 = -(1 + cw) / (1 + al), a1 = -2 * cw / (1 + al), a2 = (1 - al) / (1 + al);
                    double m = 0;
                    for (const auto* ch : { &out.l, &out.r })
                    {
                        double x1 = 0, x2 = 0, y1 = 0, y2 = 0, u1 = 0, u2 = 0, v1 = 0, v2 = 0;
                        for (size_t i = 0; i < (size_t) (to * fs); ++i)
                        {
                            const double x = (*ch)[i];
                            const double y = b0 * x + b1 * x1 + b0 * x2 - a1 * y1 - a2 * y2;
                            x2 = x1; x1 = x; y2 = y1; y1 = y;
                            const double v = b0 * y + b1 * u1 + b0 * u2 - a1 * v1 - a2 * v2;
                            u2 = u1; u1 = y; v2 = v1; v1 = v;
                            if (i >= (size_t) (from * fs)) m = std::max (m, std::abs (v));
                        }
                    }
                    return m;
                };
                const double db = 20.0 * std::log10 (highPeak (0.5, 0.6) / 0.3 + 1e-12);
                char buf[160];
                std::snprintf (buf, sizeof buf, "%s: above 6 kHz after the change %.1f dB re the tone (limit -40)", c.what, db);
                check (db < -40.0 && finite (out), buf);
            }
        }

        std::puts ("== 9. A stereo source keeps its own L/R difference ==");
        {
            // Partly correlated stereo noise, louder on the left
            const auto a = noise (n, 11), b = noise (n, 12);
            std::vector<float> inL (n), inR (n), centre (n);
            for (size_t i = 0; i < n; ++i)
            {
                inL[i] = 0.8f * a[i] + 0.3f * b[i];
                inR[i] = 0.2f * a[i] + 0.5f * b[i];
                centre[i] = 0.5f * (inL[i] + inR[i]);
            }
            const size_t K = (size_t) runStereo (wc::Params {}, inL, inR, fs).latency;

            {
                wc::Params p; p.width = 0.0f; p.chorusOn = false;
                const auto out = runStereo (p, inL, inR, fs);
                double err = 0;
                for (size_t i = K; i < n; ++i)
                    err = std::max ({ err, (double) std::abs (out.l[i] - inL[i - K]), (double) std::abs (out.r[i] - inR[i - K]) });
                check (err < 1e-6, "Width 0, chorus off: output == input (delayed), max err " + std::to_string (err));
            }
            for (bool chorus : { false, true })
            {
                // Stereo result == result for the centre alone, plus the source's own (L-R)/2 delayed by K
                wc::Params p; p.width = 1.0f; p.chorusOn = chorus; p.mix = 0.7f; p.depth = 0.8f;
                const auto st = runStereo (p, inL, inR, fs);
                const auto mo = run (p, centre, fs);
                double err = 0;
                for (size_t i = K; i < n; ++i)
                {
                    const float si = 0.5f * (inL[i - K] - inR[i - K]);
                    err = std::max ({ err, (double) std::abs (st.l[i] - (mo.l[i] + si)), (double) std::abs (st.r[i] - (mo.r[i] - si)) });
                }
                check (err < 1e-5 && (chorus || monoError (st, centre) < 1e-5) && finite (st),
                       std::string ("Width 100%, chorus ") + (chorus ? "on" : "off") + ": widening added on top of the source image, max err " + std::to_string (err));
            }
        }
    }

    std::printf ("\n%s (%d failure%s)\n", failures == 0 ? "ALL PASSED" : "FAILED", failures, failures == 1 ? "" : "s");
    return failures == 0 ? 0 : 1;
}
