#pragma once

// Pure C++ DSP core for RelativeComp (no JUCE dependency, unit tested directly).
//
// Each band measures two levels: its own (main) and the key (sidechain) in the same band.
//   Comp : classic downward compressor on the main level.
//   Duck : cuts only when key - main exceeds a threshold, by the excess (soft knee, ratio, max cut).
//   Ride : steers gain so that (main - key) stays at Target, both up and down (max boost / max cut).
//          While main or key is below Floor the gain is held where it is.
// Full mode = one band. 3 Band mode = Linkwitz-Riley 4th order split (main and key split identically);
// with every band at 0 dB the bands sum back to an allpass (flat magnitude).
// Optional 5 ms lookahead delays the audio, not the detection.

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace rc
{

constexpr double kPi = 3.14159265358979323846;

enum Mode { Comp = 0, Duck = 1, Ride = 2 };

struct BandParams
{
    bool  on           = true;
    int   mode         = Comp;
    float attackMs     = 10.0f;    // 0.1..300
    float releaseMs    = 150.0f;   // 5..3000
    float maxCutDb     = 24.0f;    // 0..48
    float maxBoostDb   = 6.0f;     // 0..24   (Ride)
    float threshDb     = -20.0f;   // -60..0  (Comp)
    float ratio        = 3.0f;     // 1..20   (Comp)
    float kneeDb       = 6.0f;     // 0..24   (Comp, Duck)
    float duckThreshDb = 0.0f;     // -24..24 (Duck: key - main above this -> cut)
    float duckRatio    = 4.0f;     // 1..20   (Duck)
    float targetDb     = 0.0f;     // -24..24 (Ride: wanted main - key)
    float amount       = 1.0f;     // 0..1    (Ride)
    float floorDb      = -60.0f;   // -90..-20 (Duck, Ride)
    float gainDb       = 0.0f;     // -12..12 makeup
};

struct Params
{
    bool  threeBand = false;
    bool  link      = false;   // Mid/High follow Low (except On and Mode)
    bool  lookahead = false;
    bool  weighting = true;    // loudness-style weighting of detection, Full mode + Ride only
    float xLowHz    = 120.0f;
    float xHighHz   = 2500.0f;
    float outputDb  = 0.0f;
    float hpfHz     = 20.0f;      // <= hpfOffHz: off   (applied to the main input, before everything)
    float lpfHz     = 20000.0f;   // >= lpfOffHz: off
    int   hpfOrder  = 4;          // 1..8 (6 dB/oct each)
    int   lpfOrder  = 4;
    bool  limiter   = true;       // peak safety after Output
    float ceilingDb = -0.3f;
    BandParams full;
    std::array<BandParams, 3> bands;
};

inline float dbToGain (double db) { return (float) std::pow (10.0, db / 20.0); }
inline double powToDb (double p)  { return 10.0 * std::log10 (p + 1e-15); }

//==============================================================================
class LinearSmoother
{
public:
    void prepare (double fs, double seconds) { length = std::max (1, (int) std::lround (fs * seconds)); }
    void setCurrentAndTarget (float v) { current = target = v; remaining = 0; }
    void setTarget (float v)
    {
        if (v == target) return;
        target = v; remaining = length; step = (target - current) / (float) length;
    }
    float next() noexcept
    {
        if (remaining <= 0) return current = target;
        --remaining; current += step; return current;
    }
private:
    float current = 0, target = 0, step = 0;
    int remaining = 0, length = 1;
};

//==============================================================================
class Biquad
{
public:
    void reset() { z1 = z2 = 0.0; }
    void setLowPass  (double fs, double f, double q) { rbj (fs, f, q, 0, 0); }
    void setHighPass (double fs, double f, double q) { rbj (fs, f, q, 1, 0); }
    void setAllPass  (double fs, double f, double q) { rbj (fs, f, q, 2, 0); }
    void setHighShelf (double fs, double f, double q, double db) { rbj (fs, f, q, 3, db); }

    // First-order sections (bilinear)
    void setLowPass1 (double fs, double f)
    {
        const double k = std::tan (kPi * std::clamp (f, 5.0, 0.45 * fs) / fs);
        b0 = b1 = k / (1 + k); b2 = 0; a1 = (k - 1) / (k + 1); a2 = 0;
    }
    void setHighPass1 (double fs, double f)
    {
        const double k = std::tan (kPi * std::clamp (f, 5.0, 0.45 * fs) / fs);
        b0 = 1 / (1 + k); b1 = -b0; b2 = 0; a1 = (k - 1) / (k + 1); a2 = 0;
    }

    double process (double x) noexcept
    {
        const double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }

private:
    void rbj (double fs, double f, double q, int type, double db)
    {
        f = std::clamp (f, 5.0, 0.45 * fs);
        const double w0 = 2.0 * kPi * f / fs, c = std::cos (w0), alpha = std::sin (w0) / (2.0 * q);
        double n0, n1, n2, d0, d1, d2;
        if (type == 3)
        {
            const double A = std::pow (10.0, db / 40.0), sa = 2.0 * std::sqrt (A) * alpha;
            n0 = A * ((A + 1) + (A - 1) * c + sa);
            n1 = -2 * A * ((A - 1) + (A + 1) * c);
            n2 = A * ((A + 1) + (A - 1) * c - sa);
            d0 = (A + 1) - (A - 1) * c + sa;
            d1 = 2 * ((A - 1) - (A + 1) * c);
            d2 = (A + 1) - (A - 1) * c - sa;
        }
        else
        {
            d0 = 1 + alpha; d1 = -2 * c; d2 = 1 - alpha;
            if (type == 0)      { n0 = (1 - c) / 2; n1 = 1 - c;    n2 = n0; }
            else if (type == 1) { n0 = (1 + c) / 2; n1 = -(1 + c); n2 = n0; }
            else                { n0 = 1 - alpha;   n1 = -2 * c;   n2 = 1 + alpha; }
        }
        b0 = n0 / d0; b1 = n1 / d0; b2 = n2 / d0; a1 = d1 / d0; a2 = d2 / d0;
    }

    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
};

//==============================================================================
// 3-way Linkwitz-Riley 4th order crossover with allpass compensation on the low band.
class Crossover3
{
public:
    void setup (double fs, double f1, double f2)
    {
        f2 = std::max (f2, f1 * 1.25);
        constexpr double q = 0.70710678118654752;
        lp1a.setLowPass (fs, f1, q);  lp1b.setLowPass (fs, f1, q);
        hp1a.setHighPass (fs, f1, q); hp1b.setHighPass (fs, f1, q);
        lp2a.setLowPass (fs, f2, q);  lp2b.setLowPass (fs, f2, q);
        hp2a.setHighPass (fs, f2, q); hp2b.setHighPass (fs, f2, q);
        ap2.setAllPass (fs, f2, q);
    }
    void reset() { for (auto* b : { &lp1a, &lp1b, &hp1a, &hp1b, &lp2a, &lp2b, &hp2a, &hp2b, &ap2 }) b->reset(); }

    void split (double x, double& lo, double& mid, double& hi) noexcept
    {
        lo = ap2.process (lp1b.process (lp1a.process (x)));
        const double h = hp1b.process (hp1a.process (x));
        mid = lp2b.process (lp2a.process (h));
        hi  = hp2b.process (hp2a.process (h));
    }

private:
    Biquad lp1a, lp1b, hp1a, hp1b, lp2a, lp2b, hp2a, hp2b, ap2;
};

//==============================================================================
class IntDelay
{
public:
    void prepare (int maxDelay) { buffer.assign ((size_t) maxDelay + 1, 0.0f); pos = 0; }
    void reset() { std::fill (buffer.begin(), buffer.end(), 0.0f); pos = 0; }
    void setDelay (int d)
    {
        d = std::clamp (d, 0, (int) buffer.size() - 1);
        if (delay == 0 && d > 0) reset();   // bypassed until now: drop what the buffer held from before
        delay = d;
    }
    float process (float x) noexcept
    {
        if (delay == 0) return x;
        buffer[pos] = x;
        const size_t size = buffer.size();
        const size_t r = (pos + size - (size_t) delay) % size;
        pos = (pos + 1) % size;
        return buffer[r];
    }
private:
    std::vector<float> buffer;
    size_t pos = 0;
    int delay = 0;
};

//==============================================================================
// Butterworth high/low pass of order 1..8 (6 dB/oct per order), built from cascaded sections.
class ButterFilter
{
public:
    static constexpr int maxOrder = 8;

    // order 0 = bypass
    void setup (double fs, bool highPass, double f, int order)
    {
        order = std::clamp (order, 0, maxOrder);
        if (order != numOrder) reset();
        numOrder = order;
        numSections = 0;
        for (int k = 1; k <= order / 2; ++k)
        {
            const double q = 1.0 / (2.0 * std::sin ((2 * k - 1) * kPi / (2.0 * order)));
            auto& s = sections[(size_t) numSections++];
            if (highPass) s.setHighPass (fs, f, q); else s.setLowPass (fs, f, q);
        }
        if (order % 2 == 1)
        {
            auto& s = sections[(size_t) numSections++];
            if (highPass) s.setHighPass1 (fs, f); else s.setLowPass1 (fs, f);
        }
    }
    void reset() { for (auto& s : sections) s.reset(); }
    double process (double x) noexcept
    {
        for (int i = 0; i < numSections; ++i) x = sections[(size_t) i].process (x);
        return x;
    }

private:
    std::array<Biquad, maxOrder / 2 + 1> sections;
    int numSections = 0, numOrder = -1;
};

//==============================================================================
// A ButterFilter that changes without clicks: the cutoff glides (in octaves, about 20 ms), and a change
// of order (turning the filter on or off, or a new slope) crossfades from the old filter to the new one.
class GlidingPass
{
public:
    void prepare (double sampleRate, bool isHighPass)
    {
        fs = sampleRate; highPass = isHighPass;
        fadeLen = std::max (1, (int) std::lround (0.02 * fs));
        glideCoeff = 1.0 - std::exp (-(double) updateEvery / (0.02 * fs));
        reset();
    }
    void reset() { cur.reset(); prev.reset(); fade = 0; started = false; }

    void set (double f, int order)
    {
        target = f;
        if (! started)
        {
            started = true; now = f; numOrder = order;
            cur.setup (fs, highPass, now, numOrder);
            return;
        }
        if (order != numOrder)
        {
            prev = cur;                    // keeps running (state and coefficients) while it fades out
            cur = ButterFilter();
            numOrder = order;
            cur.setup (fs, highPass, now, numOrder);
            fade = fadeLen;
        }
    }

    double process (double x) noexcept
    {
        if (now != target && --untilUpdate <= 0)
        {
            untilUpdate = updateEvery;
            const double ln = std::log (now), lt = std::log (target);
            now = std::abs (lt - ln) < 1e-3 ? target : std::exp (ln + (lt - ln) * glideCoeff);
            cur.setup (fs, highPass, now, numOrder);   // same order: new coefficients, state kept
        }
        double y = cur.process (x);
        if (fade > 0)
        {
            const double a = (double) fade / fadeLen;
            y = y * (1.0 - a) + prev.process (x) * a;
            --fade;
        }
        return y;
    }

private:
    static constexpr int updateEvery = 16;
    ButterFilter cur, prev;
    double fs = 48000.0, now = 1000.0, target = 1000.0, glideCoeff = 0.1;
    int numOrder = 0, fade = 0, fadeLen = 1, untilUpdate = 0;
    bool highPass = true, started = false;
};

// Slope choices shared by the plugin and the editor (dB/oct = 6 * order)
constexpr std::array<int, 6> filterOrders { 1, 2, 3, 4, 6, 8 };
// Slope parameter index: 0 = Off, then the orders above
inline int orderForSlopeIndex (int idx) { idx = std::clamp (idx, 0, 6); return idx == 0 ? 0 : filterOrders[(size_t) idx - 1]; }

//==============================================================================
// Stereo-linked brickwall peak limiter with lookahead.
// Hold-min over L samples, then a moving average over L samples, audio delayed by L-1:
// every averaged value is <= the gain needed by the sample leaving the delay, so no output sample
// exceeds the ceiling. Release is exponential and only ever slower than the smoothed target.
class PeakLimiter
{
public:
    void prepare (double fs, double lookaheadMs = 1.0, double releaseMs = 50.0)
    {
        L = std::max (2, (int) std::lround (lookaheadMs * 0.001 * fs));
        req.assign ((size_t) L, 1.0);
        held.assign ((size_t) L, 1.0);
        delL.prepare (L); delR.prepare (L);
        delL.setDelay (L - 1); delR.setDelay (L - 1);
        relCoeff = std::exp (-1.0 / (releaseMs * 0.001 * fs));
        reset();
    }
    void reset()
    {
        std::fill (req.begin(), req.end(), 1.0);
        std::fill (held.begin(), held.end(), 1.0);
        sum = (double) L; pos = 0; g = 1.0; counter = 0;
        delL.reset(); delR.reset();
    }
    int latency() const { return L - 1; }

    // In place on one stereo sample. Returns the applied gain.
    double process (float& l, float& r, double ceiling) noexcept
    {
        const double peak = std::max (std::abs ((double) l), std::abs ((double) r));
        req[(size_t) pos] = peak > ceiling ? ceiling / peak : 1.0;
        double m = 1.0;
        for (double v : req) m = std::min (m, v);
        sum += m - held[(size_t) pos];
        held[(size_t) pos] = m;
        pos = (pos + 1) % L;
        if (++counter >= 4096) { counter = 0; sum = 0; for (double v : held) sum += v; }   // drift guard
        const double target = std::min (1.0, sum / (double) L);
        g = target < g ? target : target + relCoeff * (g - target);
        l = (float) (delL.process (l) * g);
        r = (float) (delR.process (r) * g);
        return g;
    }

private:
    int L = 48, pos = 0, counter = 0;
    std::vector<double> req, held;
    double sum = 48.0, g = 1.0, relCoeff = 0.999;
    IntDelay delL, delR;
};

//==============================================================================
// Soft-knee static curve: gain (dB, <= 0) for input x against threshold t.
inline double kneeCurve (double x, double t, double ratio, double knee)
{
    const double slope = 1.0 / std::max (1.0, ratio) - 1.0;
    const double over = x - t;
    if (knee > 0.0 && 2.0 * std::abs (over) <= knee)
        return slope * (over + knee * 0.5) * (over + knee * 0.5) / (2.0 * knee);
    return over > 0.0 ? slope * over : 0.0;
}

// The gain (dB) a band settles at for a steady input, before attack/release and makeup.
// x is what the mode measures: Comp the band's own level, Duck key - main, Ride main - key.
// (Floor and Ride's holds are left out: they decide whether the band follows this curve, not its shape.)
inline double staticGainDb (const BandParams& p, double x)
{
    switch (p.mode)
    {
        case Comp: return std::max (-(double) p.maxCutDb, kneeCurve (x, p.threshDb, p.ratio, p.kneeDb));
        case Duck: return std::max (-(double) p.maxCutDb, kneeCurve (x, p.duckThreshDb, p.duckRatio, p.kneeDb));
        default:   return std::clamp ((double) p.amount * (p.targetDb - x), -(double) p.maxCutDb, (double) p.maxBoostDb);
    }
}

class BandDynamics
{
public:
    void prepare (double sampleRate)
    {
        fs = sampleRate;
        makeup.prepare (fs, 0.02);
        hasParams = false;
        reset();
    }
    void reset() { pm = ps = pmf = psf = 0.0; g = 0.0; }

    void setParams (const BandParams& bp)
    {
        p = bp;
        const double detectMs = p.mode == Ride ? 50.0 : 5.0;
        detCoeff  = std::exp (-1.0 / (detectMs * 0.001 * fs));
        fastCoeff = std::exp (-1.0 / (5.0 * 0.001 * fs));
        atkCoeff = std::exp (-1.0 / (std::max (0.05, (double) p.attackMs) * 0.001 * fs));
        relCoeff = std::exp (-1.0 / (std::max (1.0, (double) p.releaseMs) * 0.001 * fs));
        if (! hasParams) { makeup.setCurrentAndTarget (p.gainDb); hasParams = true; }
        else makeup.setTarget (p.gainDb);
    }

    // mainPow / keyPow: instantaneous detection power. Returns linear gain for this sample.
    float process (double mainPow, double keyPow) noexcept
    {
        pm = detCoeff * pm + (1.0 - detCoeff) * mainPow;
        ps = detCoeff * ps + (1.0 - detCoeff) * keyPow;
        pmf = fastCoeff * pmf + (1.0 - fastCoeff) * mainPow;
        psf = fastCoeff * psf + (1.0 - fastCoeff) * keyPow;
        lm = powToDb (pm);
        ls = powToDb (ps);
        const double lmf = powToDb (pmf), lsf = powToDb (psf);

        double target = 0.0;
        if (p.on)
        {
            switch (p.mode)
            {
                case Comp:
                    target = staticGainDb (p, lm);
                    break;
                case Duck:
                    target = lmf < p.floorDb ? 0.0 : staticGainDb (p, ls - lm);
                    break;
                default: // Ride
                    // Hold while either side is silent, while the main signal is dropping away (phrase ends),
                    // or while the key jumps faster than the 50 ms detector can follow (breaks, sudden entries).
                    // Slow fades still pass through and are followed.
                    if (lmf < p.floorDb || lsf < p.floorDb || lmf < lm - holdJumpDb || std::abs (lsf - ls) > holdJumpDb)
                        target = g; // hold
                    else
                        target = staticGainDb (p, lm - ls);
                    break;
            }
        }

        const double c = std::abs (target) > std::abs (g) ? atkCoeff : relCoeff;
        g = target + c * (g - target);
        return dbToGain (g + makeup.next());
    }

    double gainDb() const noexcept { return g; }
    double mainDb() const noexcept { return lm; }
    double keyDb()  const noexcept { return ls; }

private:
    double fs = 48000.0;
    BandParams p;
    static constexpr double holdJumpDb = 6.0;
    double detCoeff = 0, fastCoeff = 0, atkCoeff = 0, relCoeff = 0;
    double pm = 0, ps = 0, pmf = 0, psf = 0, lm = -150, ls = -150, g = 0;
    LinearSmoother makeup;
    bool hasParams = false;
};

//==============================================================================
class Engine
{
public:
    static constexpr double lookaheadMs = 5.0;

    void prepare (double sampleRate)
    {
        fs = sampleRate;
        const int maxLa = (int) std::lround (lookaheadMs * 0.001 * fs);
        for (auto& d : delays) d.prepare (maxLa);
        full.prepare (fs);
        for (auto& b : bands) b.prepare (fs);
        mixSm.prepare (fs, 0.03);
        outSm.prepare (fs, 0.02);
        limiter.prepare (fs);
        lastX1 = lastX2 = -1.0f;
        for (auto& f : hpf) f.prepare (fs, true);
        for (auto& f : lpf) f.prepare (fs, false);
        hasParams = false;
        weightReady = false;
        reset();
    }

    void reset()
    {
        for (auto& d : delays) d.reset();
        for (auto& x : xMain) x.reset();
        for (auto& x : xKey) x.reset();
        for (auto& w : weight) w.reset();
        for (auto& f : hpf) f.reset();
        for (auto& f : lpf) f.reset();
        limiter.reset();
        full.reset();
        for (auto& b : bands) b.reset();
    }

    int latencyFor (bool lookahead) const { return lookahead ? (int) std::lround (lookaheadMs * 0.001 * fs) : 0; }
    int getLatency() const noexcept { return latency; }

    // Band parameters after applying Link
    static BandParams effectiveBand (const Params& p, int b)
    {
        if (! p.link || b == 0) return p.bands[(size_t) b];
        BandParams e = p.bands[0];
        e.on   = p.bands[(size_t) b].on;
        e.mode = p.bands[(size_t) b].mode;
        return e;
    }

    void setParams (const Params& p)
    {
        full.setParams (p.full);
        for (int b = 0; b < 3; ++b) bands[(size_t) b].setParams (effectiveBand (p, b));

        if (p.xLowHz != lastX1 || p.xHighHz != lastX2)
        {
            lastX1 = p.xLowHz; lastX2 = p.xHighHz;
            for (auto& x : xMain) x.setup (fs, p.xLowHz, p.xHighHz);
            for (auto& x : xKey)  x.setup (fs, p.xLowHz, p.xHighHz);
        }
        if (! weightReady)
        {
            for (auto& w : weight) { w.hp.setHighPass (fs, 38.0, 0.5); w.shelf.setHighShelf (fs, 1500.0, 0.7071, 4.0); }
            weightReady = true;
        }
        useWeighting = p.weighting && p.full.mode == Ride;

        const int hOrder = p.hpfHz > hpfOffHz ? p.hpfOrder : 0;
        const int lOrder = p.lpfHz < lpfOffHz ? p.lpfOrder : 0;
        for (auto& f : hpf) f.set (p.hpfHz, hOrder);
        for (auto& f : lpf) f.set (p.lpfHz, lOrder);

        const int la = latencyFor (p.lookahead);
        for (auto& d : delays) d.setDelay (la);
        if (p.limiter && ! useLimiter) limiter.reset();
        useLimiter = p.limiter;
        ceiling = dbToGain (p.ceilingDb);
        latency = la + (useLimiter ? limiter.latency() : 0);

        const float mixTarget = p.threeBand ? 1.0f : 0.0f;
        const float outTarget = dbToGain (p.outputDb);
        if (! hasParams) { mixSm.setCurrentAndTarget (mixTarget); outSm.setCurrentAndTarget (outTarget); hasParams = true; }
        else { mixSm.setTarget (mixTarget); outSm.setTarget (outTarget); }
    }

    // In-place on L/R. keyL/keyR may be nullptr (no sidechain = silence).
    void process (float* L, float* R, const float* keyL, const float* keyR, int n) noexcept
    {
        for (int i = 0; i < n; ++i)
        {
            const double xl = lpf[0].process (hpf[0].process (L[i]));
            const double xr = lpf[1].process (hpf[1].process (R[i]));
            const double kl = keyL ? keyL[i] : 0.0, kr = keyR ? keyR[i] : 0.0;

            // ---- Full path ----
            double dl = xl, dr = xr, dkl = kl, dkr = kr;
            if (useWeighting)
            {
                dl = weight[0].process (xl); dr = weight[1].process (xr);
                dkl = weight[2].process (kl); dkr = weight[3].process (kr);
            }
            const float gf = full.process (0.5 * (dl * dl + dr * dr), 0.5 * (dkl * dkl + dkr * dkr));
            const double fl = delays[0].process ((float) xl) * gf;
            const double fr = delays[1].process ((float) xr) * gf;

            // ---- 3 band path ----
            double ml[3], mr[3], sl[3], sr[3];
            xMain[0].split (xl, ml[0], ml[1], ml[2]);
            xMain[1].split (xr, mr[0], mr[1], mr[2]);
            xKey[0].split (kl, sl[0], sl[1], sl[2]);
            xKey[1].split (kr, sr[0], sr[1], sr[2]);

            double bl = 0, br = 0;
            for (int b = 0; b < 3; ++b)
            {
                const float gb = bands[(size_t) b].process (0.5 * (ml[b] * ml[b] + mr[b] * mr[b]),
                                                            0.5 * (sl[b] * sl[b] + sr[b] * sr[b]));
                bl += delays[(size_t) (2 + 2 * b)].process ((float) ml[b]) * gb;
                br += delays[(size_t) (3 + 2 * b)].process ((float) mr[b]) * gb;
            }

            const double mix = mixSm.next(), og = outSm.next();
            float ol = (float) (og * (fl + mix * (bl - fl)));
            float orr = (float) (og * (fr + mix * (br - fr)));
            if (useLimiter)
                limMinGain = std::min (limMinGain, limiter.process (ol, orr, ceiling));
            outPeak = std::max (outPeak, (double) std::max (std::abs (ol), std::abs (orr)));
            L[i] = ol;
            R[i] = orr;
        }
    }

    // Meter readouts since the last call (output peak, limiter gain), then reset
    double takeOutPeak()      { const double v = outPeak; outPeak = 0.0; return v; }
    double takeLimiterGain()  { const double v = limMinGain; limMinGain = 1.0; return v; }

    static constexpr float hpfOffHz = 20.5f, lpfOffHz = 19500.0f;

    const BandDynamics& fullBand() const { return full; }
    const BandDynamics& band (int b) const { return bands[(size_t) b]; }

private:
    struct Weighting
    {
        Biquad hp, shelf;
        void reset() { hp.reset(); shelf.reset(); }
        double process (double x) noexcept { return shelf.process (hp.process (x)); }
    };

    double fs = 48000.0;
    std::array<IntDelay, 8> delays;  // 0-1 full L/R, then low/mid/high L/R
    std::array<Crossover3, 2> xMain, xKey;
    std::array<Weighting, 4> weight;
    BandDynamics full;
    std::array<BandDynamics, 3> bands;
    LinearSmoother mixSm, outSm;
    float lastX1 = -1, lastX2 = -1;
    bool hasParams = false, weightReady = false, useWeighting = false, useLimiter = false;
    int latency = 0;
    std::array<GlidingPass, 2> hpf, lpf;
    PeakLimiter limiter;
    double ceiling = 1.0, outPeak = 0.0, limMinGain = 1.0;
};

} // namespace rc
