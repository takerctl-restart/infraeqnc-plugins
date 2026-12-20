#pragma once

#include <algorithm>
#include <cmath>
#include <vector>

namespace drive {

inline constexpr double kPi = 3.14159265358979323846;

inline double dbToGain(double db) { return std::pow(10.0, db / 20.0); }

// Second-order IIR filter in double precision (RBJ cookbook), transposed
// direct form II. Double precision keeps 100 Hz filters stable at 768 kHz.
class Biquad
{
public:
    void setHighPass(double hz, double fs, double q = 0.7071067811865476) { pass(hz, fs, q, true); }
    void setLowPass(double hz, double fs, double q = 0.7071067811865476) { pass(hz, fs, q, false); }

    // Bell (peaking) EQ.
    void setPeak(double hz, double q, double gainDb, double fs)
    {
        const double a = std::pow(10.0, gainDb / 40.0);
        const double w = 2.0 * kPi * hz / fs;
        const double alpha = std::sin(w) / (2.0 * q);
        const double a0 = 1.0 + alpha / a;
        b0 = (1.0 + alpha * a) / a0;
        b1 = -2.0 * std::cos(w) / a0;
        b2 = (1.0 - alpha * a) / a0;
        a1 = b1;
        a2 = (1.0 - alpha / a) / a0;
    }

    // High shelf with slope S = 1. Gains +g and -g at the same frequency are
    // exact inverses of each other.
    void setHighShelf(double hz, double gainDb, double fs)
    {
        const double a = std::pow(10.0, gainDb / 40.0);
        const double w = 2.0 * kPi * hz / fs;
        const double cw = std::cos(w);
        const double alpha = std::sin(w) / 2.0 * std::sqrt(2.0);
        const double sa = 2.0 * std::sqrt(a) * alpha;
        const double a0 = (a + 1.0) - (a - 1.0) * cw + sa;
        b0 = a * ((a + 1.0) + (a - 1.0) * cw + sa) / a0;
        b1 = -2.0 * a * ((a - 1.0) + (a + 1.0) * cw) / a0;
        b2 = a * ((a + 1.0) + (a - 1.0) * cw - sa) / a0;
        a1 = 2.0 * ((a - 1.0) - (a + 1.0) * cw) / a0;
        a2 = ((a + 1.0) - (a - 1.0) * cw - sa) / a0;
    }

    void reset() { z1 = z2 = 0.0; }

    // Gain in dB at hz, from the coefficients (for drawing)
    double magnitudeDb(double hz, double fs) const
    {
        const double w = 2.0 * kPi * hz / fs, c1 = std::cos(w), s1 = std::sin(w), c2 = std::cos(2.0 * w), s2 = std::sin(2.0 * w);
        const double nr = b0 + b1 * c1 + b2 * c2, ni = -(b1 * s1 + b2 * s2);
        const double dr = 1.0 + a1 * c1 + a2 * c2, di = -(a1 * s1 + a2 * s2);
        return 10.0 * std::log10((nr * nr + ni * ni) / std::max(1e-300, dr * dr + di * di));
    }

    double process(double x)
    {
        const double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }

private:
    void pass(double hz, double fs, double q, bool highPass)
    {
        const double w = 2.0 * kPi * hz / fs;
        const double cw = std::cos(w);
        const double alpha = std::sin(w) / (2.0 * q);
        const double a0 = 1.0 + alpha;
        const double side = highPass ? (1.0 + cw) : (1.0 - cw);
        b0 = side / 2.0 / a0;
        b1 = (highPass ? -side : side) / a0;
        b2 = b0;
        a1 = -2.0 * cw / a0;
        a2 = (1.0 - alpha) / a0;
    }

    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    double z1 = 0, z2 = 0;
};

// First-order filters (bilinear transform).
class OnePole
{
public:
    void setLowPass(double hz, double fs)
    {
        const double k = std::tan(kPi * hz / fs);
        b0 = b1 = k / (1.0 + k);
        a1 = (k - 1.0) / (1.0 + k);
    }

    void setHighPass(double hz, double fs)
    {
        const double k = std::tan(kPi * hz / fs);
        b0 = 1.0 / (1.0 + k);
        b1 = -b0;
        a1 = (k - 1.0) / (1.0 + k);
    }

    void reset() { x1 = y1 = 0.0; }

    // Gain in dB at hz, from the coefficients (for drawing)
    double magnitudeDb(double hz, double fs) const
    {
        const double w = 2.0 * kPi * hz / fs;
        const double nr = b0 + b1 * std::cos(w), ni = -b1 * std::sin(w), dr = 1.0 + a1 * std::cos(w), di = -a1 * std::sin(w);
        return 10.0 * std::log10((nr * nr + ni * ni) / std::max(1e-300, dr * dr + di * di));
    }

    double process(double x)
    {
        const double y = b0 * x + b1 * x1 - a1 * y1;
        x1 = x;
        y1 = y;
        return y;
    }

private:
    double b0 = 1, b1 = 0, a1 = 0, x1 = 0, y1 = 0;
};

// Linkwitz-Riley crossover, 24 dB/oct. Low plus high is an allpass.
class Crossover
{
public:
    void setup(double hz, double fs)
    {
        for (auto& f : lo)
            f.setLowPass(hz, fs);
        for (auto& f : hi)
            f.setHighPass(hz, fs);
    }

    void reset()
    {
        for (auto& f : lo)
            f.reset();
        for (auto& f : hi)
            f.reset();
    }

    void process(double x, double& low, double& high)
    {
        low = lo[1].process(lo[0].process(x));
        high = hi[1].process(hi[0].process(x));
    }

    // The allpass that low plus high applies, for phase matching another band.
    double allpass(double x)
    {
        double l, h;
        process(x, l, h);
        return l + h;
    }

private:
    Biquad lo[2], hi[2];
};

// Circular buffer read at fractional delays. Delay 0 is the newest sample.
class DelayLine
{
public:
    void prepare(int maxDelaySamples)
    {
        int size = 1;
        while (size < maxDelaySamples + 4)
            size <<= 1;
        buffer.assign((size_t) size, 0.0);
        mask = size - 1;
        writePos = 0;
    }

    void reset() { std::fill(buffer.begin(), buffer.end(), 0.0); }

    void write(double x)
    {
        writePos = (writePos + 1) & mask;
        buffer[(size_t) writePos] = x;
    }

    // Third-order Lagrange interpolation. delay >= 1.
    double readCubic(double delay) const
    {
        delay = std::clamp(delay, 1.0, (double) (mask - 3));
        const int n = (int) delay;
        const double t = delay - n;
        const double ym1 = at(n - 1), y0 = at(n), y1 = at(n + 1), y2 = at(n + 2);
        const double cm1 = -t * (t - 1.0) * (t - 2.0) / 6.0;
        const double c0 = (t + 1.0) * (t - 1.0) * (t - 2.0) / 2.0;
        const double c1 = -(t + 1.0) * t * (t - 2.0) / 2.0;
        const double c2 = (t + 1.0) * t * (t - 1.0) / 6.0;
        return cm1 * ym1 + c0 * y0 + c1 * y1 + c2 * y2;
    }

private:
    double at(int delay) const { return buffer[(size_t) ((writePos - delay) & mask)]; }

    std::vector<double> buffer;
    int mask = 0;
    int writePos = 0;
};

} // namespace drive
