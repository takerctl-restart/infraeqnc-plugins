// Numeric tests for FineTune's DSP. Usage: FineTuneTests [section ...] | --except section ...   (none runs all)
#include "FineTuneDSP.h"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>

namespace
{
constexpr double pi = 3.14159265358979323846;
constexpr double fs = 48000.0;
int failures = 0, passes = 0;

void check (bool ok, const char* what, const std::string& detail)
{
    std::printf ("  [%s] %s  (%s)\n", ok ? "PASS" : "FAIL", what, detail.c_str());
    (ok ? passes : failures)++;
}

std::string fmt (const char* f, double a = 0, double b = 0, double c = 0)
{
    char s[200];
    std::snprintf (s, sizeof s, f, a, b, c);
    return s;
}

struct Note { double f0; int harmonics; };

// Sum of harmonic tones (harmonic k at amplitude 1/k)
std::vector<float> tones (std::initializer_list<Note> notes, double seconds, double level = 0.2)
{
    std::vector<float> x ((size_t) (seconds * fs));
    for (size_t i = 0; i < x.size(); ++i)
    {
        const double t = (double) i / fs;
        double v = 0;
        for (const auto& nt : notes)
            for (int k = 1; k <= nt.harmonics; ++k) v += std::sin (2 * pi * k * nt.f0 * t) / k;
        x[i] = (float) (level * v);
    }
    return x;
}

// Stereo processing through the engine in host-sized blocks; the right channel gets `right` (or the same signal)
std::vector<float> run (const std::vector<float>& in, double cents, int block = 480, ft::Engine* keep = nullptr,
                        int changeAt = -1, double cents2 = 0, const std::vector<float>* right = nullptr, std::vector<float>* rightOut = nullptr)
{
    ft::Engine local;
    ft::Engine& e = keep ? *keep : local;
    e.prepare (fs, 2, block);
    e.setCents (cents);
    std::vector<float> l (in), r (right ? *right : in);
    for (size_t s = 0; s < in.size(); s += (size_t) block)
    {
        if (changeAt >= 0 && (int) s >= changeAt) e.setCents (cents2);
        const int n = (int) std::min<size_t> ((size_t) block, in.size() - s);
        float* io[2] = { l.data() + s, r.data() + s };
        e.process (io, 2, n);
    }
    if (rightOut) *rightOut = r;
    return l;
}

// Frequency of the strongest component in [lo, hi] over x[from, from+len): Hann-windowed DFT scan + parabolic refine
double peakFreq (const std::vector<float>& x, size_t from, size_t len, double lo, double hi, double rate = fs)
{
    auto mag = [&] (double f)
    {
        double re = 0, im = 0;
        const double w = 2 * pi * f / rate;
        for (size_t i = 0; i < len; ++i)
        {
            const double win = 0.5 - 0.5 * std::cos (2 * pi * (double) i / (double) (len - 1));
            re += win * x[from + i] * std::cos (w * (double) i);
            im -= win * x[from + i] * std::sin (w * (double) i);
        }
        return std::sqrt (re * re + im * im);
    };
    const double step = 0.1;
    double best = lo, bestM = -1;
    for (double f = lo; f <= hi; f += step)
        if (const double m = mag (f); m > bestM) { bestM = m; best = f; }
    const double a = mag (best - step), b = bestM, c = mag (best + step);
    const double d = a - 2 * b + c;
    return best + (d != 0 ? 0.5 * (a - c) / d * step : 0.0);
}

double cents (double f, double ref) { return 1200.0 * std::log2 (f / ref); }

double rms (const std::vector<float>& x, size_t from, size_t len)
{
    double s = 0;
    for (size_t i = from; i < from + len; ++i) s += (double) x[i] * x[i];
    return std::sqrt (s / (double) len);
}

// Energy outside ±bw Hz of the given frequencies, relative to the total (dB), over a Blackman-Harris-windowed segment
double spuriousDb (const std::vector<float>& x, size_t from, size_t len, const std::vector<double>& freqs, double bw)
{
    double total = 0, outside = 0;
    for (double f = 20; f < 8000; f += 2.0)
    {
        double re = 0, im = 0;
        const double w = 2 * pi * f / fs;
        for (size_t i = 0; i < len; i += 1)
        {
            const double a = 2 * pi * (double) i / (double) (len - 1);   // Blackman-Harris: sidelobes below -92 dB
            const double win = 0.35875 - 0.48829 * std::cos (a) + 0.14128 * std::cos (2 * a) - 0.01168 * std::cos (3 * a);
            re += win * x[from + i] * std::cos (w * (double) i);
            im -= win * x[from + i] * std::sin (w * (double) i);
        }
        const double e = re * re + im * im;
        total += e;
        bool near = false;
        for (double g : freqs) near = near || std::abs (f - g) <= bw;
        if (! near) outside += e;
    }
    return 10 * std::log10 (outside / total + 1e-30);
}

// First sample where the smoothed envelope reaches `frac` of its maximum
size_t onset (const std::vector<float>& x, double frac)
{
    std::vector<double> env (x.size());
    double e = 0, mx = 0;
    for (size_t i = 0; i < x.size(); ++i)
    {
        e = std::max (std::abs ((double) x[i]), e * 0.999);
        env[i] = e;
        mx = std::max (mx, e);
    }
    for (size_t i = 0; i < x.size(); ++i)
        if (env[i] >= frac * mx) return i;
    return x.size();
}
} // namespace

int main (int argc, char** argv)
{
    // Sections can run as separate processes, so the slow ones run side by side: name them to run only those,
    // or give --except and names to run all the others (so a new section is never left out)
    const bool except = argc > 1 && std::strcmp (argv[1], "--except") == 0;
    auto want = [&] (const char* section)
    {
        if (argc < 2) return true;
        for (int i = except ? 2 : 1; i < argc; ++i) if (std::strcmp (argv[i], section) == 0) return ! except;
        return except;
    };

    if (want ("1"))
    {
        std::printf ("1. Shift amounts\n");
        ft::Params p;
        p.refHz = 442;
        check (std::abs (ft::totalCents (p) - 7.85) < 0.01, "A4 = 442 Hz is +7.85 cents", fmt ("%.3f", ft::totalCents (p)));
        p.refHz = 432;
        check (std::abs (ft::totalCents (p) + 31.77) < 0.01, "A4 = 432 Hz is -31.77 cents", fmt ("%.3f", ft::totalCents (p)));
        p = {};
        p.division = 24; p.steps = 1;
        check (std::abs (ft::totalCents (p) - 50) < 1e-9, "24-EDO, 1 step is +50 cents", fmt ("%.3f", ft::totalCents (p)));
        p.division = 31; p.steps = -3;
        check (std::abs (ft::totalCents (p) + 116.129) < 0.001, "31-EDO, -3 steps is -116.13 cents", fmt ("%.3f", ft::totalCents (p)));
        p.division = 7; p.steps = 2;
        check (std::abs (ft::totalCents (p) - 342.857) < 0.001, "7-EDO, 2 steps is +342.86 cents", fmt ("%.3f", ft::totalCents (p)));
        p.division = ft::maxDivision; p.steps = -ft::maxSteps;
        check (ft::totalCents (p) == -2400, "96-EDO, -192 steps is the full -2 octaves", fmt ("%.0f", ft::totalCents (p)));
        p = {};
        p.steps = 40;
        check (ft::totalCents (p) == 2400, "Shift is clamped to +2 octaves", fmt ("%.0f", ft::totalCents (p)));
    }

    ft::Engine probe;
    probe.prepare (fs, 2, 480);
    const int lat = probe.latency();
    const size_t from = (size_t) (1.0 * fs), win = (size_t) fs;   // analysis window, after latency and settling

    if (want ("2"))
    {
        std::printf ("2. Pitch accuracy: every harmonic within 0.1 cent\n");
        struct Case { const char* name; double f0; double c; } cases[] = {
            { "220 Hz tone, A4 = 442 (+7.85 c)", 220, 7.85 },
            { "220 Hz tone, A4 = 415 (-101.05 c)", 220, ft::refCents (415) },
            { "220 Hz tone, 24-EDO +1 (+50 c)", 220, 50 },
            { "330 Hz tone, +7 semitones", 330, 700 },
            { "440 Hz tone, -1 octave", 440, -1200 },
            { "110 Hz tone, -13.69 c", 110, -13.69 },
        };
        for (const auto& c : cases)
        {
            const auto x = tones ({ { c.f0, 8 } }, 2.5);
            const auto y = run (x, c.c);
            const double k = std::pow (2.0, c.c / 1200.0);
            double worst = 0;
            std::string detail;
            for (int h = 1; h <= 6; ++h)
            {
                const double want = h * c.f0 * k;
                const double err = cents (peakFreq (y, from, win, want - 3, want + 3), want);
                worst = std::max (worst, std::abs (err));
                detail += fmt (" %.0f:%+.3f", h, err);
            }
            check (worst < 0.1, c.name, "harmonic:error c" + detail);
        }
    }

    if (want ("3"))
    {
        std::printf ("3. Chord (C4 E4 G4, 6 harmonics each) shifted +50 c\n");
        const double f[3] = { 261.63, 329.63, 392.00 };
        const auto x = tones ({ { f[0], 6 }, { f[1], 6 }, { f[2], 6 } }, 2.5, 0.12);
        const auto y = run (x, 50);
        const double k = std::pow (2.0, 50 / 1200.0);
        double worst = 0;
        std::vector<double> want;
        for (double f0 : f)
            for (int h = 1; h <= 3; ++h)
            {
                const double w = h * f0 * k;
                if (h > 1 && (std::abs (w - 2 * f[0] * k) < 4 || std::abs (w - 3 * f[0] * k) < 4)) continue;   // shared partials
                worst = std::max (worst, std::abs (cents (peakFreq (y, from, win, w - 2, w + 2), w)));
            }
        check (worst < 0.1, "Every note's partials move exactly", fmt ("worst %.3f c", worst));
        for (double f0 : f) for (int h = 1; h <= 6; ++h) want.push_back (h * f0 * k);
        const double spur = spuriousDb (y, from, win, want, 6);
        check (spur < -50, "Little energy away from the partials", fmt ("%.1f dB", spur));
        const double gain = 20 * std::log10 (rms (y, from, win) / rms (x, from, win));
        check (std::abs (gain) < 0.5, "Level is kept", fmt ("%+.2f dB", gain));
    }

    {
        const double shifts[] = { 7.85, 50.0, -1200.0 };
        const char* names[] = { "4a", "4b", "4c" };
        for (int k = 0; k < 3; ++k)
        {
            if (! want (names[k])) continue;
            const double c = shifts[k];
            std::printf ("%s. Spurious energy, single tone shifted %+.2f c\n", names[k], c);
            const auto x = tones ({ { 220, 8 } }, 2.5);
            const auto y = run (x, c);
            std::vector<double> partials;
            for (int h = 1; h <= 8; ++h) partials.push_back (h * 220 * std::pow (2.0, c / 1200.0));
            const double spur = spuriousDb (y, from, win, partials, 6);
            check (spur < -50, fmt ("%+.2f c: little energy away from the partials", c).c_str(), fmt ("%.1f dB", spur));
        }
    }

    if (want ("5"))
    {
        std::printf ("5. Latency and timing\n");
        check (lat > 0 && lat < (int) (0.1 * fs), "Latency is reported", fmt ("%.0f samples = %.1f ms", lat, lat / fs * 1000));
        // No shift: the output is the input delayed by exactly the latency
        const auto x = tones ({ { 300, 6 } }, 2.0);
        const auto y = run (x, 0);
        double err = 0, ref = 0;
        for (size_t i = (size_t) lat + 1000; i < x.size(); ++i)
        {
            err += std::pow ((double) y[i] - x[i - (size_t) lat], 2);
            ref += (double) x[i - (size_t) lat] * x[i - (size_t) lat];
        }
        check (10 * std::log10 (err / ref) < -80, "No shift = input delayed by the latency", fmt ("residual %.1f dB", 10 * std::log10 (err / ref)));

        // Attack timing: a plucked tone (sharp start, decay) after silence, and a second pluck over a sustained one
        auto pluck = [] (std::vector<float>& x, double t0, double f0, double amp)
        {
            for (size_t i = (size_t) (t0 * fs); i < x.size(); ++i)
            {
                const double t = (double) i / fs - t0;
                double v = 0;
                for (int k = 1; k <= 10; ++k) v += std::sin (2 * pi * k * f0 * t) / k;
                x[i] += (float) (amp * v * std::exp (-t * 6));
            }
        };
        for (double c : { 7.85, 50.0, -1200.0 })
        {
            // Compare with the same pluck played at the shifted pitch (a lower note takes longer to swing up)
            std::vector<float> x ((size_t) (2.0 * fs), 0.0f), ideal (x.size(), 0.0f);
            pluck (x, 0.6, 196, 0.3);
            pluck (ideal, 0.6, 196 * std::pow (2.0, c / 1200.0), 0.3);
            const auto y = run (x, c);
            const double dt = ((double) onset (y, 0.5) - lat - (double) onset (ideal, 0.5)) / fs * 1000;
            check (std::abs (dt) < 1.0, fmt ("Attack stays in place at %+.2f c", c).c_str(), fmt ("%+.2f ms", dt));
        }
        {
            std::vector<float> x ((size_t) (3.0 * fs), 0.0f), held = tones ({ { 130.81, 6 } }, 3.0, 0.1);
            for (size_t i = 0; i < x.size(); ++i) x[i] = held[i];
            std::vector<float> second ((size_t) (3.0 * fs), 0.0f);
            pluck (second, 1.5, 523.25, 0.3);
            for (size_t i = 0; i < x.size(); ++i) x[i] += second[i];
            const auto y = run (x, 50);
            // Compare where the high pluck appears: envelope of the difference from just the held part
            const auto yh = run (held, 50);
            std::vector<float> dy (y.size()), dx (x.size());
            std::fill (dx.begin(), dx.end(), 0.0f);
            pluck (dx, 1.5, 523.25 * std::pow (2.0, 50 / 1200.0), 0.3);
            for (size_t i = 0; i < y.size(); ++i) dy[i] = y[i] - yh[i];
            const double dt = ((double) onset (dy, 0.5) - lat - (double) onset (dx, 0.5)) / fs * 1000;
            check (std::abs (dt) < 1.0, "Attack over a held note stays in place", fmt ("%+.2f ms", dt));
        }
    }

    if (want ("6"))
    {
        std::printf ("6. Changes and edge cases\n");
        const auto x = tones ({ { 440, 1 } }, 3.0);
        const auto y = run (x, 0, 480, nullptr, (int) (1.0 * fs), 50);
        bool finite = true;
        for (float v : y) finite = finite && std::isfinite (v);
        const double got = peakFreq (y, (size_t) (1.8 * fs), (size_t) (1.0 * fs), 440, 470);
        check (finite, "Output stays finite when the shift changes", "");
        check (std::abs (cents (got, 440) - 50) < 0.1, "New shift takes effect", fmt ("%.3f c", cents (got, 440)));

        const std::vector<float> silence ((size_t) fs, 0.0f);
        const auto z = run (silence, 7.85);
        check (rms (z, 0, z.size()) == 0.0, "Silence stays silent", fmt ("rms %.3g", rms (z, 0, z.size())));

        const auto y1 = run (x, 7.85, 37);
        const double f1 = peakFreq (y1, from, win, 430, 460);
        check (std::abs (cents (f1, 442)) < 0.1, "Works with 37-sample blocks", fmt ("%.4f Hz", f1));

        // Stereo: left/right differences (here a half-period delay on the right) survive the shift
        std::vector<float> rIn (x.size(), 0.0f), rOut;
        for (size_t i = 55; i < x.size(); ++i) rIn[i] = x[i - 55];
        const auto lOut = run (x, 50, 480, nullptr, -1, 0, &rIn, &rOut);
        double best = -1e9; int bestLag = 0;
        for (int lag = 40; lag <= 70; ++lag)
        {
            double s = 0;
            for (size_t i = from; i < from + win; ++i) s += (double) lOut[i] * rOut[i + (size_t) lag];
            if (s > best) { best = s; bestLag = lag; }
        }
        check (std::abs (bestLag - 55) <= 2, "Stereo time offset is kept", fmt ("%.0f samples (want 55)", bestLag));
    }

    if (want ("6b"))
    {
        std::printf ("6b. Mono, other sample rates, the 2-octave ends, a change without a click\n");
        // One channel uses its own FFT path; the frame length depends on the sample rate
        auto runAt = [] (const std::vector<float>& in, double c, double rate, int ch, int changeAt = -1, double c2 = 0)
        {
            ft::Engine e;
            e.prepare (rate, ch, 480);
            e.setCents (c);
            std::vector<float> l (in), r (in);
            for (size_t s = 0; s < in.size(); s += 480)
            {
                if (changeAt >= 0 && (int) s >= changeAt) e.setCents (c2);
                const int n = (int) std::min<size_t> (480, in.size() - s);
                float* io[2] = { l.data() + s, r.data() + s };
                e.process (io, ch, n);
            }
            return l;
        };
        auto sineAt = [] (double f, double rate, double seconds)
        {
            std::vector<float> x ((size_t) (seconds * rate));
            for (size_t i = 0; i < x.size(); ++i) x[i] = (float) (0.3 * std::sin (2 * pi * f * (double) i / rate));
            return x;
        };
        for (double rate : { 44100.0, 96000.0 })
            for (int ch : { 1, 2 })
            {
                const auto y = runAt (sineAt (220, rate, 2.0), 50, rate, ch);
                const double got = cents (peakFreq (y, (size_t) (1.0 * rate), (size_t) (0.8 * rate), 220, 240, rate), 220);
                check (std::abs (got - 50) < 0.1, ch == 1 ? "Mono, +50 c" : "Stereo, +50 c",
                       fmt ("%.0f Hz: %.3f c", rate, got));
            }
        const double up = cents (peakFreq (run (tones ({ { 110, 1 } }, 2.0), 2400), from, win, 420, 460), 110);
        const double down = cents (peakFreq (run (tones ({ { 880, 1 } }, 2.0), -2400), from, win, 210, 230), 880);
        check (std::abs (up - 2400) < 0.5 && std::abs (down + 2400) < 0.5, "The +-2 octave ends are exact",
               fmt ("%.2f c and %.2f c", up, down));

        // A sudden fifth up: the largest curvature around the change vs the steady tone before and after it
        const auto y = runAt (sineAt (440, fs, 3.0), 0, fs, 2, (int) (1.5 * fs), 700);
        auto curvature = [&] (double a, double b)
        {
            double m = 0;
            for (size_t i = (size_t) (a * fs) + 2; i < (size_t) (b * fs); ++i) m = std::max (m, (double) std::abs (y[i] - 2 * y[i - 1] + y[i - 2]));
            return m;
        };
        const double ratio = curvature (1.5, 2.0) / std::max (curvature (1.0, 1.4), curvature (2.4, 2.9));
        check (ratio < 2.0, "A sudden shift has no click", fmt ("curvature around the change %.2fx the steady tone (limit 2)", ratio));
    }

    if (want ("7"))
    {
        std::printf ("7. CPU\n");
        const auto x = tones ({ { 220, 8 }, { 277, 8 } }, 10.0);
        const auto t0 = std::chrono::steady_clock::now();
        (void) run (x, 50, 256);
        const double sec = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
        // Shown only: shared CI machines are too uneven for a time limit
        std::printf ("  CPU: stereo 48 kHz uses %.1f %% of one core\n", sec / 10.0 * 100);
    }

    std::printf ("\n%d passed, %d failed: %s\n", passes, failures, failures ? "FAILED" : "ALL PASSED");
    return failures ? 1 : 0;
}
