#pragma once

// Pure C++ DSP core for WideChorus (no JUCE dependency, so it can be unit tested directly).
//
// Signal flow (input L/R; a mono input is L == R):
//   x = (L+R)/2 (the source's centre), Si = (L-R)/2 (the source's own stereo difference)
//   Chorus : Lc = x + mix*(x(t - D - e*sin) - x),  Rc = x + mix*(x(t - D + e*sin) - x)
//            antiphase modulation keeps the average delay of L and R identical -> no image shift.
//   Wide   : quadrature ("90 degree") widening.
//            M  = (Lc+Rc)/2 delayed by K,  Sc = (Lc-Rc)/2 + Si delayed by K
//            Sn = width * Q(M), Q = linear-phase band-limited Hilbert FIR (2K+1 taps, centre K)
//            L  = M + Sc + Sn,  R = M - Sc - Sn
//   Si passes through untouched (only delayed by K), so a stereo source keeps its own image and
//   the widening is added on top of it.
//   Q has exactly 90 degrees of phase at every frequency (antisymmetric FIR), so |L| == |R| at every
//   frequency: no note or band can lean to one side, and the impulse response of L is the time
//   mirror of R (no channel leads). Mono Below / Side Tone are built into the same FIR so the
//   90 degree relation also holds at the band edges.
//   (L+R)/2 == x delayed by K exactly (the mono sum is unchanged). Latency K (~10 ms) is reported to the host.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace wc
{

constexpr double kPi = 3.14159265358979323846;

struct Params
{
    bool  wideOn      = true;
    float width       = 0.6f;      // 0..1
    float monoBelowHz = 250.0f;    // 20..3000
    float sideToneHz  = 12000.0f;  // 1000..20000

    bool  chorusOn    = false;
    float rateHz      = 0.4f;      // 0.05..5
    float depth       = 0.3f;      // 0..1
    float delayMs     = 18.0f;     // 5..40
    float mix         = 0.5f;      // 0..1

    float outputDb    = 0.0f;
};

//==============================================================================
class LinearSmoother
{
public:
    void prepare (double sampleRate, double rampSeconds)
    {
        rampLength = std::max (1, (int) std::lround (sampleRate * rampSeconds));
    }
    void setCurrentAndTarget (float v) { current = target = v; remaining = 0; }
    void setTarget (float v)
    {
        if (v == target) return;
        target = v;
        remaining = rampLength;
        step = (target - current) / (float) rampLength;
    }
    float next() noexcept
    {
        if (remaining <= 0) return current = target;
        --remaining;
        current += step;
        return current;
    }
private:
    float current = 0.0f, target = 0.0f, step = 0.0f;
    int remaining = 0, rampLength = 1;
};

//==============================================================================
// Fractional delay line (Hermite interpolation; linear for very short delays).
class FracDelay
{
public:
    void prepare (int maxDelaySamples)
    {
        size_t size = 1;
        while (size < (size_t) maxDelaySamples + 8) size <<= 1;
        buffer.assign (size, 0.0f);
        mask = size - 1;
        writePos = 0;
    }
    void reset() { std::fill (buffer.begin(), buffer.end(), 0.0f); writePos = 0; }

    void push (float x) noexcept
    {
        buffer[writePos] = x;
        writePos = (writePos + 1) & mask;
    }

    // delay in samples, relative to the most recently pushed sample (delay 0 = that sample)
    float read (double delay) const noexcept
    {
        delay = std::clamp (delay, 0.0, (double) (buffer.size() - 8));
        const long long newest = (long long) writePos - 1;
        const double p = (double) newest - delay;
        const long long i = (long long) std::floor (p);
        const float t = (float) (p - (double) i);

        if (t == 0.0f) return at (i);
        if (delay < 2.0) return at (i) + t * (at (i + 1) - at (i));

        const float xm1 = at (i - 1), x0 = at (i), x1 = at (i + 1), x2 = at (i + 2);
        const float c1 = 0.5f * (x1 - xm1);
        const float c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2;
        const float c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
        return ((c3 * t + c2) * t + c1) * t + x0;
    }

private:
    float at (long long k) const noexcept
    {
        return buffer[(size_t) ((k + (long long) buffer.size()) & (long long) mask)];
    }

    std::vector<float> buffer;
    size_t mask = 0, writePos = 0;
};

//==============================================================================
// Band-limited Hilbert transformer (antisymmetric linear-phase FIR, Blackman window).
// When the band changes, the new filter is crossfaded in to avoid clicks.
class QuadratureFir
{
public:
    void prepare (int halfLength, double sampleRate)
    {
        fs = sampleRate;
        K = halfLength;
        N = 2 * K + 1;
        active.assign ((size_t) N, 0.0f);
        pending.assign ((size_t) N, 0.0f);
        history.assign ((size_t) (2 * N), 0.0f);
        window.resize ((size_t) N);
        for (int j = 0; j < N; ++j)
            window[(size_t) j] = (float) (0.42 - 0.5 * std::cos (2.0 * kPi * j / (N - 1))
                                               + 0.08 * std::cos (4.0 * kPi * j / (N - 1)));
        fadeLength = std::max (1, (int) (0.02 * fs));
        fadeRemaining = 0;
        designed = false;
        writePos = 0;
    }

    void reset()
    {
        std::fill (history.begin(), history.end(), 0.0f);
        writePos = 0;
    }

    void setBand (float loHz, float hiHz)
    {
        if (! designed)
        {
            design (active, loHz, hiHz);
            appliedLo = loHz; appliedHi = hiHz;
            designed = true;
            return;
        }
        if (fadeRemaining > 0 || (loHz == appliedLo && hiHz == appliedHi))
            return; // a change arriving mid-fade is picked up by the next call
        design (pending, loHz, hiHz);
        appliedLo = loHz; appliedHi = hiHz;
        fadeRemaining = fadeLength;
    }

    float process (float x) noexcept
    {
        writePos = (writePos == 0 ? N : writePos) - 1;
        history[(size_t) writePos] = x;
        history[(size_t) (writePos + N)] = x;
        const float* h = history.data() + writePos; // h[j] = x[t - j]

        const float y = dot (active.data(), h);
        if (fadeRemaining <= 0)
            return y;

        const float yNew = dot (pending.data(), h);
        const float t = 1.0f - (float) fadeRemaining / (float) fadeLength;
        if (--fadeRemaining == 0)
            active.swap (pending);
        return y + t * (yNew - y);
    }

    int getLatency() const noexcept { return K; }

private:
    float dot (const float* taps, const float* h) const noexcept
    {
        float acc0 = 0, acc1 = 0, acc2 = 0, acc3 = 0;
        int j = 0;
        for (; j + 4 <= N; j += 4)
        {
            acc0 += taps[j]     * h[j];
            acc1 += taps[j + 1] * h[j + 1];
            acc2 += taps[j + 2] * h[j + 2];
            acc3 += taps[j + 3] * h[j + 3];
        }
        for (; j < N; ++j) acc0 += taps[j] * h[j];
        return (acc0 + acc1) + (acc2 + acc3);
    }

    // Ideal band-limited Hilbert: h[k] = (cos(w1 k) - cos(w2 k)) / (pi k), h[0] = 0, h[-k] = -h[k]
    void design (std::vector<float>& taps, float loHz, float hiHz) const
    {
        const double lo = std::clamp ((double) loHz, 0.0, 0.49 * fs);
        const double hi = std::clamp ((double) hiHz, 0.0, 0.49 * fs);
        std::fill (taps.begin(), taps.end(), 0.0f);
        if (hi <= lo) return;

        const double w1 = 2.0 * kPi * lo / fs, w2 = 2.0 * kPi * hi / fs;
        for (int k = 1; k <= K; ++k)
        {
            const double v = (std::cos (w1 * k) - std::cos (w2 * k)) / (kPi * k);
            taps[(size_t) (K + k)] = (float) v * window[(size_t) (K + k)];
            taps[(size_t) (K - k)] = -taps[(size_t) (K + k)];
        }
    }

    double fs = 48000.0;
    int K = 0, N = 1, writePos = 0;
    std::vector<float> active, pending, history, window;
    int fadeLength = 1, fadeRemaining = 0;
    float appliedLo = -1.0f, appliedHi = -1.0f;
    bool designed = false;
};

//==============================================================================
class Engine
{
public:
    static constexpr double maxChorusDelayMs = 40.0;
    static constexpr double maxExcursionMs   = 5.0;
    static constexpr double minChorusDelayMs = 1.0;
    static constexpr double latencyMs        = 10.0;

    void prepare (double sampleRate)
    {
        fs = sampleRate;
        K = (int) std::lround (latencyMs * 0.001 * fs);

        chorusLine.prepare ((int) std::ceil ((maxChorusDelayMs + maxExcursionMs) * 0.001 * fs) + 4);
        midLine.prepare (K + 4);
        sideLine.prepare (K + 4);
        fir.prepare (K, fs);

        for (auto* s : { &widthSm, &chorusMixSm, &gainSm })
            s->prepare (fs, 0.02);
        chorusDelaySm.prepare (fs, 0.08);

        hasParams = false;
        reset();
    }

    void reset()
    {
        chorusLine.reset();
        midLine.reset();
        sideLine.reset();
        fir.reset();
        lfoPhase = 0.0;
    }

    int getLatency() const noexcept { return K; }

    void setParams (const Params& p)
    {
        const float widthTarget = p.wideOn ? std::clamp (p.width, 0.0f, 1.0f) : 0.0f;
        const float mixTarget   = p.chorusOn ? std::clamp (p.mix, 0.0f, 1.0f) : 0.0f;
        const float gainTarget  = std::pow (10.0f, p.outputDb / 20.0f);
        const float chorusDelay = (float) (std::clamp ((double) p.delayMs, 5.0, maxChorusDelayMs) * 0.001 * fs);

        if (! hasParams)
        {
            widthSm.setCurrentAndTarget (widthTarget);
            chorusMixSm.setCurrentAndTarget (mixTarget);
            gainSm.setCurrentAndTarget (gainTarget);
            chorusDelaySm.setCurrentAndTarget (chorusDelay);
            hasParams = true;
        }
        else
        {
            widthSm.setTarget (widthTarget);
            chorusMixSm.setTarget (mixTarget);
            gainSm.setTarget (gainTarget);
            chorusDelaySm.setTarget (chorusDelay);
        }

        fir.setBand (p.monoBelowHz, p.sideToneHz);
        lfoIncrement = std::clamp ((double) p.rateHz, 0.01, 10.0) / fs;
        excursionMax = std::clamp ((double) p.depth, 0.0, 1.0) * maxExcursionMs * 0.001 * fs;
    }

    // Mono source: same as a stereo source with L == R.
    void process (const float* in, float* outL, float* outR, int numSamples) noexcept
    {
        process (in, in, outL, outR, numSamples);
    }

    // inL/inR: stereo source (pass the same pointer twice for mono), outL/outR: stereo result.
    // inL may alias outL and inR may alias outR.
    void process (const float* inL, const float* inR, float* outL, float* outR, int numSamples) noexcept
    {
        const double minDelay = minChorusDelayMs * 0.001 * fs;

        for (int n = 0; n < numSamples; ++n)
        {
            const float x  = 0.5f * (inL[n] + inR[n]);
            const float si = 0.5f * (inL[n] - inR[n]);

            // --- Chorus (antiphase modulated delays) ---
            chorusLine.push (x);
            const double d = chorusDelaySm.next();
            const double e = std::min (excursionMax, std::max (0.0, d - minDelay));
            const double s = std::sin (2.0 * kPi * lfoPhase);
            lfoPhase += lfoIncrement;
            if (lfoPhase >= 1.0) lfoPhase -= 1.0;

            const float mix = chorusMixSm.next();
            const float lc = x + mix * (chorusLine.read (d + e * s) - x);
            const float rc = x + mix * (chorusLine.read (d - e * s) - x);

            // --- Wide (quadrature M/S; mid only delayed by the FIR latency) ---
            const float m  = 0.5f * (lc + rc);
            const float sc = 0.5f * (lc - rc) + si;
            midLine.push (m);
            sideLine.push (sc);
            const float md  = midLine.read (K);
            const float scd = sideLine.read (K);
            const float sn  = widthSm.next() * fir.process (m);

            const float g = gainSm.next();
            outL[n] = g * (md + scd + sn);
            outR[n] = g * (md - scd - sn);
        }
    }

private:
    double fs = 48000.0;
    int K = 480;
    FracDelay chorusLine, midLine, sideLine;
    QuadratureFir fir;
    LinearSmoother widthSm, chorusMixSm, gainSm, chorusDelaySm;
    double lfoPhase = 0.0, lfoIncrement = 0.0, excursionMax = 0.0;
    bool hasParams = false;
};

} // namespace wc
