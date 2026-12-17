#pragma once

#include <algorithm>
#include <cmath>
#include <vector>

namespace space {

// Circular buffer read at fractional delays. Delay 0 is the sample written last.
class DelayLine
{
public:
    void prepare(int maxDelaySamples)
    {
        int size = 1;
        while (size < maxDelaySamples + 4)
            size <<= 1;
        buffer.assign((size_t) size, 0.0f);
        mask = size - 1;
        writePos = 0;
    }

    void reset() { std::fill(buffer.begin(), buffer.end(), 0.0f); }

    int maxDelay() const { return mask - 3; }

    void write(float x)
    {
        writePos = (writePos + 1) & mask;
        buffer[(size_t) writePos] = x;
    }

    // Third-order Lagrange interpolation. delay >= 1.
    float readCubic(double delay) const
    {
        delay = std::clamp(delay, 1.0, (double) maxDelay());
        const int n = (int) delay;
        const float t = (float) (delay - n);
        const float ym1 = at(n - 1), y0 = at(n), y1 = at(n + 1), y2 = at(n + 2);
        const float cm1 = -t * (t - 1.0f) * (t - 2.0f) / 6.0f;
        const float c0 = (t + 1.0f) * (t - 1.0f) * (t - 2.0f) / 2.0f;
        const float c1 = -(t + 1.0f) * t * (t - 2.0f) / 2.0f;
        const float c2 = (t + 1.0f) * t * (t - 1.0f) / 6.0f;
        return cm1 * ym1 + c0 * y0 + c1 * y1 + c2 * y2;
    }

    float readLinear(double delay) const
    {
        delay = std::clamp(delay, 0.0, (double) maxDelay());
        const int n = (int) delay;
        const float t = (float) (delay - n);
        return at(n) + t * (at(n + 1) - at(n));
    }

private:
    float at(int delay) const { return buffer[(size_t) ((writePos - delay) & mask)]; }

    std::vector<float> buffer;
    int mask = 0;
    int writePos = 0;
};

// y = (1 - a) x + a y[-1]. a = 0 passes the signal through.
inline float onePoleCoeff(double cutoffHz, double sampleRate)
{
    if (cutoffHz >= 0.45 * sampleRate)
        return 0.0f;
    return (float) std::exp(-2.0 * 3.14159265358979323846 * cutoffHz / sampleRate);
}

// Second-order Butterworth filter (RBJ cookbook), transposed direct form II.
class Biquad
{
public:
    void setHighPass(double cutoffHz, double sampleRate) { setup(cutoffHz, sampleRate, true); }
    void setLowPass(double cutoffHz, double sampleRate) { setup(cutoffHz, sampleRate, false); }

    // Bell (peaking) EQ.
    void setPeak(double centreHz, double q, double gainDb, double sampleRate)
    {
        const double a = std::pow(10.0, gainDb / 40.0);
        const double w = 2.0 * 3.14159265358979323846 * centreHz / sampleRate;
        const double alpha = std::sin(w) / (2.0 * q);
        const double a0 = 1.0 + alpha / a;
        b0 = (float) ((1.0 + alpha * a) / a0);
        b1 = (float) (-2.0 * std::cos(w) / a0);
        b2 = (float) ((1.0 - alpha * a) / a0);
        a1 = b1;
        a2 = (float) ((1.0 - alpha / a) / a0);
    }

    void reset() { z1 = z2 = 0.0f; }

    float process(float x)
    {
        const float y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }

private:
    void setup(double cutoffHz, double sampleRate, bool highPass)
    {
        const double w = 2.0 * 3.14159265358979323846 * cutoffHz / sampleRate;
        const double cw = std::cos(w);
        const double alpha = std::sin(w) / (2.0 * 0.7071067811865476);
        const double a0 = 1.0 + alpha;
        const double side = highPass ? (1.0 + cw) : (1.0 - cw);
        b0 = (float) (side / 2.0 / a0);
        b1 = (float) ((highPass ? -side : side) / a0);
        b2 = b0;
        a1 = (float) (-2.0 * cw / a0);
        a2 = (float) ((1.0 - alpha) / a0);
    }

    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    float z1 = 0, z2 = 0;
};

// Linkwitz-Riley crossover, 24 dB/octave. Low plus high has a flat magnitude.
class Crossover
{
public:
    void setup(double cutoffHz, double sampleRate)
    {
        for (auto& f : lo)
            f.setLowPass(cutoffHz, sampleRate);
        for (auto& f : hi)
            f.setHighPass(cutoffHz, sampleRate);
    }

    void reset()
    {
        for (auto& f : lo)
            f.reset();
        for (auto& f : hi)
            f.reset();
    }

    void process(float x, float& low, float& high)
    {
        low = lo[1].process(lo[0].process(x));
        high = hi[1].process(hi[0].process(x));
    }

private:
    Biquad lo[2], hi[2];
};

// Schroeder allpass filters in series: flat magnitude, smeared timing.
class AllpassChain
{
public:
    static constexpr int kMaxStages = 4;

    void prepare(const double* delaysMs, int stages, double sampleRate, float g)
    {
        count = std::min(stages, kMaxStages);
        gain = g;
        for (int i = 0; i < count; ++i)
        {
            length[i] = std::max(2, (int) std::lround(delaysMs[i] * 0.001 * sampleRate));
            line[i].prepare(length[i] + 2);
        }
    }

    void reset()
    {
        for (int i = 0; i < count; ++i)
            line[i].reset();
    }

    float process(float x)
    {
        for (int i = 0; i < count; ++i)
        {
            const float delayed = line[i].readLinear(length[i] - 1);
            const float w = x + gain * delayed;
            x = delayed - gain * w;
            line[i].write(w);
        }
        return x;
    }

private:
    DelayLine line[kMaxStages];
    int length[kMaxStages] {};
    int count = 0;
    float gain = 0.5f;
};

inline float dbToGain(double db) { return (float) std::pow(10.0, db / 20.0); }

} // namespace space
