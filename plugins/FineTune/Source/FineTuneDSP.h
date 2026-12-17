// FineTune DSP: a fixed (automatable) pitch shift set by a reference pitch, equal-division steps and fine cents.
// Pure C++ so the tests can run without JUCE.
//
// Pitch shifting: phase vocoder with peak shifting (Laroche & Dolson). Each spectral peak's region is moved
// by a whole number of bins and rotated in phase so that it advances at exactly ratio x its measured
// frequency. Regions keep their internal phase relations (phase locking); a peak that suddenly appears
// (an attack) keeps its input phase, so onsets stay where they were. No time stretching: length and
// timing are unchanged, the latency is exactly one FFT frame.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <vector>

namespace ft
{
// Equal divisions of the octave: any from minDivision to maxDivision (12 = semitones).
// The editor offers the common ones as quick picks.
inline constexpr int minDivision = 1, maxDivision = 96;
inline constexpr std::array<int, 9> commonDivisions { 12, 17, 19, 22, 24, 31, 41, 53, 72 };
inline constexpr double maxShiftCents = 2400.0;   // ±2 octaves
inline constexpr int maxSteps = 2 * maxDivision;   // ±2 octaves at the finest division

struct Params
{
    double refHz = 440.0;   // the A4 the music should sound at (440 = no change)
    int division = 12;      // equal divisions of the octave
    int steps = 0;          // number of division steps
    double fineCents = 0.0;
};

inline double refCents (double refHz) { return 1200.0 * std::log2 (refHz / 440.0); }

inline double totalCents (const Params& p)
{
    const double c = refCents (p.refHz) + p.steps * 1200.0 / std::max (1, p.division) + p.fineCents;
    return std::clamp (c, -maxShiftCents, maxShiftCents);
}

//==============================================================================
// In-place radix-2 complex FFT
class Fft
{
public:
    void setup (int size)
    {
        n = size;
        twiddle.resize ((size_t) n / 2);
        for (int i = 0; i < n / 2; ++i) twiddle[(size_t) i] = std::polar (1.0, -2.0 * pi * i / n);
        bitrev.resize ((size_t) n);
        int bits = 0;
        while ((1 << bits) < n) ++bits;
        for (int i = 0; i < n; ++i)
        {
            int r = 0;
            for (int b = 0; b < bits; ++b) r |= ((i >> b) & 1) << (bits - 1 - b);
            bitrev[(size_t) i] = r;
        }
    }

    void transform (std::complex<double>* d, bool inverse) const
    {
        for (int i = 0; i < n; ++i)
            if (const int j = bitrev[(size_t) i]; j > i) std::swap (d[i], d[j]);
        for (int len = 2; len <= n; len <<= 1)
        {
            const int step = n / len;
            for (int i = 0; i < n; i += len)
                for (int k = 0; k < len / 2; ++k)
                {
                    auto w = twiddle[(size_t) (k * step)];
                    if (inverse) w = std::conj (w);
                    const auto u = d[i + k], v = d[i + k + len / 2] * w;
                    d[i + k] = u + v;
                    d[i + k + len / 2] = u - v;
                }
        }
    }

    static constexpr double pi = 3.14159265358979323846;

private:
    int n = 0;
    std::vector<std::complex<double>> twiddle;
    std::vector<int> bitrev;
};

//==============================================================================
class Engine
{
public:
    void prepare (double fs, int numChannels, int /*maxBlock*/)
    {
        channels = std::max (1, numChannels);
        N = frameSize (fs);
        H = N / overlap;
        half = N / 2;
        fft.setup (N);
        window.resize ((size_t) N);
        for (int i = 0; i < N; ++i) window[(size_t) i] = 0.5 - 0.5 * std::cos (2.0 * Fft::pi * i / N);   // periodic Hann
        olaScale = 1.0 / ((double) N * overlap * 3.0 / 8.0);   // inverse FFT size x summed Hann^2 over the overlaps

        auto perChannel = [&] (auto& v, size_t size) { v.assign ((size_t) channels, typename std::decay_t<decltype (v)>::value_type (size)); };
        perChannel (inRing, (size_t) N);
        perChannel (outRing, (size_t) N);
        perChannel (spec, (size_t) half + 1);
        perChannel (outSpec, (size_t) half + 1);
        perChannel (prevSpec, (size_t) half + 1);
        buf.resize ((size_t) N);
        mag.resize ((size_t) half + 1);
        magHistory.assign ((size_t) detectLag, std::vector<double> ((size_t) half + 1));
        theta.resize ((size_t) half + 1);
        prevTheta.resize ((size_t) half + 1);
        peaks.reserve ((size_t) half);
        bounds.reserve ((size_t) half + 2);
        reset();
    }

    void reset()
    {
        for (auto* v : { &inRing, &outRing }) for (auto& ch : *v) std::fill (ch.begin(), ch.end(), 0.0);
        for (auto& ch : prevSpec) std::fill (ch.begin(), ch.end(), std::complex<double> {});
        for (auto& m : magHistory) std::fill (m.begin(), m.end(), 0.0);
        historyPos = 0;
        std::fill (prevTheta.begin(), prevTheta.end(), 0.0);
        pos = 0;
        count = 0;
    }

    int latency() const { return N; }

    // FFT frame (= latency) for a sample rate: about 85 ms, a power of two (4096 at 44.1/48 kHz)
    static int frameSize (double fs)
    {
        int n = 1;
        while (n < (int) std::lround (fs * 0.085)) n <<= 1;
        return n;
    }

    void setCents (double cents) { ratio = std::pow (2.0, cents / 1200.0); }

    // In-place processing of `n` samples on `numChannels` channels
    void process (float* const* io, int numChannels, int n)
    {
        const int ch = std::min (numChannels, channels);
        if (ch <= 0) return;   // nothing to read from (a host with no channels)
        for (int i = 0; i < n; ++i)
        {
            for (int c = 0; c < channels; ++c)
            {
                inRing[(size_t) c][(size_t) pos] = c < ch ? io[c][i] : io[ch - 1][i];
                if (c < ch) io[c][i] = (float) outRing[(size_t) c][(size_t) pos];
                outRing[(size_t) c][(size_t) pos] = 0.0;
            }
            pos = (pos + 1) & (N - 1);
            if (++count == H)
            {
                count = 0;
                processFrame();
            }
        }
    }

private:
    // Position in the current frame of the sharpest rise in short-time energy (64-sample blocks)
    double attackPosition() const
    {
        constexpr int block = 64;
        double best = 0, prev1 = 0, prev2 = 0;
        int bestAt = N / 2;
        for (int b = 0; b < N / block; ++b)
        {
            double e = 0;
            for (int c = 0; c < channels; ++c)
                for (int i = b * block; i < (b + 1) * block; ++i)
                {
                    const double v = inRing[(size_t) c][(size_t) ((pos + i) & (N - 1))];
                    e += v * v;
                }
            const double rise = e / (0.5 * (prev1 + prev2) + 1e-12);
            if (b >= 2 && rise > best) { best = rise; bestAt = b * block; }
            prev2 = prev1;
            prev1 = e;
        }
        return best > 4.0 ? bestAt : N / 2;   // no clear attack: the frame centre
    }

    static double wrap (double a) { return a - 2.0 * Fft::pi * std::round (a / (2.0 * Fft::pi)); }

    void processFrame()
    {
        // Analysis (oldest sample is at pos). Channels go through the FFT in pairs: a + jb, split by symmetry.
        const int mask = N - 1;
        for (int c = 0; c < channels; c += 2)
        {
            const bool pair = c + 1 < channels;
            const auto& a = inRing[(size_t) c];
            const auto& b = inRing[(size_t) (pair ? c + 1 : c)];
            for (int i = 0; i < N; ++i)
            {
                const int r = (pos + i) & mask;
                buf[(size_t) i] = { a[(size_t) r] * window[(size_t) i], pair ? b[(size_t) r] * window[(size_t) i] : 0.0 };
            }
            fft.transform (buf.data(), false);
            for (int k = 0; k <= half; ++k)
            {
                const auto z = buf[(size_t) k], zc = std::conj (buf[(size_t) ((N - k) & mask)]);
                spec[(size_t) c][(size_t) k] = pair ? 0.5 * (z + zc) : z;
                if (pair) spec[(size_t) c + 1][(size_t) k] = std::complex<double> (0.0, -0.5) * (z - zc);
            }
        }
        for (auto& o : outSpec) std::fill (o.begin(), o.end(), std::complex<double> {});
        double maxMag = 0;
        for (int k = 0; k <= half; ++k)
        {
            double m = 0;
            for (int c = 0; c < channels; ++c) m += std::abs (spec[(size_t) c][(size_t) k]);
            mag[(size_t) k] = m;
            maxMag = std::max (maxMag, m);
        }

        // Peaks (local maxima over ±2 bins) and the regions between them, split at the lowest bin
        const double floorMag = std::max (maxMag * 1e-5, 1e-9);
        peaks.clear();
        for (int k = 2; k <= half - 2; ++k)
        {
            const double m = mag[(size_t) k];
            if (m > floorMag && m >= mag[(size_t) k - 1] && m > mag[(size_t) k + 1] && m >= mag[(size_t) k - 2] && m > mag[(size_t) k + 2])
                peaks.push_back (k);
        }
        bounds.clear();
        bounds.push_back (0);
        for (size_t p = 1; p < peaks.size(); ++p)
        {
            int lo = peaks[p - 1];
            for (int k = peaks[p - 1]; k < peaks[p]; ++k)
                if (mag[(size_t) k] < mag[(size_t) lo]) lo = k;
            bounds.push_back (lo);
        }
        bounds.push_back (half + 1);

        // Onsets compare with the spectrum ~10 ms earlier (detectLag hops), independent of the overlap.
        // Broadband onset: the spectrum as a whole grew sharply (beating partials alone do not count)
        const auto& prevMag = magHistory[(size_t) historyPos];
        double flux = 0, sum = 0;
        for (int k = 0; k <= half; ++k)
        {
            flux += std::max (0.0, mag[(size_t) k] - prevMag[(size_t) k]);
            sum += mag[(size_t) k];
        }
        const bool frameOnset = flux > 0.3 * sum;
        double anchor = -1;   // where in the frame fresh peaks keep their input phase (found when first needed)

        const double hopPhase = 2.0 * Fft::pi * H / N;   // phase advance per hop of one bin's frequency
        if (peaks.empty())
        {
            for (int c = 0; c < channels; ++c) outSpec[(size_t) c] = spec[(size_t) c];
            std::fill (theta.begin(), theta.end(), 0.0);
        }
        for (size_t p = 0; p < peaks.size(); ++p)
        {
            const int kp = peaks[p];
            // Measured frequency (in bins) from the phase advance of the loudest channel at the peak
            int cm = 0;
            for (int c = 1; c < channels; ++c)
                if (std::abs (spec[(size_t) c][(size_t) kp]) > std::abs (spec[(size_t) cm][(size_t) kp])) cm = c;
            const double dphi = wrap (std::arg (spec[(size_t) cm][(size_t) kp] * std::conj (prevSpec[(size_t) cm][(size_t) kp])) - hopPhase * kp);
            const double fi = kp + std::clamp (dphi / hopPhase, -1.0, 1.0);   // beyond ±1 bin it is a beating artefact
            const double delta = (ratio - 1.0) * fi;   // wanted shift in bins
            const int shift = (int) std::lround (delta);

            // A peak that has just appeared keeps its input phase (attacks stay in place); otherwise continue.
            // "Appeared" = it came out of near silence, or it grew during a broadband onset.
            const double before = prevMag[(size_t) kp], now = mag[(size_t) kp];
            const bool fresh = before < 1e-3 * now || (frameOnset && now > 2.0 * before);
            // Fresh: input phase kept at the attack (moving a region by `shift` bins would otherwise rotate
            // each partial differently around it). Else: advance at exactly ratio x frequency.
            if (fresh && anchor < 0) anchor = attackPosition();
            const double th = fresh ? wrap (-2.0 * Fft::pi * shift * anchor / N) : wrap (prevTheta[(size_t) kp] + hopPhase * delta);
            const auto rot = std::polar (1.0, th);
            for (int k = bounds[p]; k < bounds[p + 1]; ++k)
            {
                theta[(size_t) k] = th;
                const int to = k + shift;
                if (to < 0 || to > half) continue;
                for (int c = 0; c < channels; ++c) outSpec[(size_t) c][(size_t) to] += spec[(size_t) c][(size_t) k] * rot;
            }
        }
        std::swap (theta, prevTheta);
        magHistory[(size_t) historyPos] = mag;
        historyPos = (historyPos + 1) % detectLag;
        for (int c = 0; c < channels; ++c) prevSpec[(size_t) c] = spec[(size_t) c];

        // Synthesis: overlap-add into the output ring, two channels per inverse FFT (real part a, imaginary part b)
        const std::complex<double> j (0.0, 1.0);
        for (int c = 0; c < channels; c += 2)
        {
            const bool pair = c + 1 < channels;
            const auto& a = outSpec[(size_t) c];
            const auto& b = outSpec[(size_t) (pair ? c + 1 : c)];
            buf[0] = { a[0].real(), pair ? b[0].real() : 0.0 };
            buf[(size_t) half] = { a[(size_t) half].real(), pair ? b[(size_t) half].real() : 0.0 };
            for (int k = 1; k < half; ++k)
            {
                const auto bk = pair ? b[(size_t) k] : std::complex<double> {};
                buf[(size_t) k] = a[(size_t) k] + j * bk;
                buf[(size_t) (N - k)] = std::conj (a[(size_t) k]) + j * std::conj (bk);
            }
            fft.transform (buf.data(), true);
            auto& ra = outRing[(size_t) c];
            for (int i = 0; i < N; ++i)
            {
                const int r = (pos + i) & mask;
                const double w = window[(size_t) i] * olaScale;
                ra[(size_t) r] += buf[(size_t) i].real() * w;
                if (pair) outRing[(size_t) c + 1][(size_t) r] += buf[(size_t) i].imag() * w;
            }
        }
    }

    static constexpr int overlap = 16;
    static constexpr int detectLag = overlap / 8;
    int channels = 2, N = 4096, H = 512, half = 2048;
    int pos = 0, count = 0;
    double ratio = 1.0, olaScale = 1.0;
    Fft fft;
    std::vector<double> window, mag, theta, prevTheta;
    std::vector<std::vector<double>> magHistory;   // magnitudes of the last detectLag frames (ring)
    int historyPos = 0;
    std::vector<std::vector<double>> inRing, outRing;
    std::vector<std::vector<std::complex<double>>> spec, outSpec, prevSpec;
    std::vector<std::complex<double>> buf;
    std::vector<int> peaks, bounds;
};
} // namespace ft
