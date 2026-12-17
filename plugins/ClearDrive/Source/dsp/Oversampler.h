#pragma once

#include "DspUtil.h"

#include <array>

namespace drive {

// 16x up- and downsampler with one linear-phase FIR (Kaiser windowed sinc).
// The cutoff sits at the base-rate Nyquist frequency. At 48 kHz the filter
// passes up to about 20.5 kHz and stops above about 27.5 kHz by more than
// 85 dB, so nothing above 27.5 kHz can fold back below 20.5 kHz.
class Oversampler16
{
public:
    static constexpr int kFactor = 16;
    static constexpr int kTaps = 641;
    static constexpr int kPhaseTaps = (kTaps + kFactor - 1) / kFactor; // 41 taps per phase
    // Up and down each delay by (kTaps - 1) / 2 high-rate samples.
    static constexpr int kLatency = (kTaps - 1) / kFactor; // base-rate samples

    Oversampler16()
    {
        const double beta = 9.0;
        const double fc = 0.5 / kFactor; // cycles per high-rate sample
        const int mid = (kTaps - 1) / 2;
        double sum = 0.0;
        for (int i = 0; i < kTaps; ++i)
        {
            const double n = i - mid;
            const double sinc = n == 0 ? 2.0 * fc : std::sin(2.0 * kPi * fc * n) / (kPi * n);
            const double r = n / mid;
            const double w = besselI0(beta * std::sqrt(std::max(0.0, 1.0 - r * r))) / besselI0(beta);
            h[(size_t) i] = sinc * w;
            sum += h[(size_t) i];
        }
        for (auto& v : h)
            v /= sum; // unity gain at DC
        for (int p = 0; p < kFactor; ++p)
            for (int j = 0; j < kPhaseTaps; ++j)
            {
                const int k = kFactor * j + p;
                phase[(size_t) p][(size_t) j] = k < kTaps ? h[(size_t) k] * kFactor : 0.0;
            }
        reset();
    }

    void reset()
    {
        upHist.fill(0.0);
        downHist.fill(0.0);
        upPos = 0;
        downPos = 0;
    }

    const std::array<double, kTaps>& kernel() const { return h; }

    // One base-rate sample in, kFactor high-rate samples out.
    void upsample(double x, double* out)
    {
        upPos = (upPos + kPhaseTaps - 1) % kPhaseTaps;
        upHist[(size_t) upPos] = x;
        upHist[(size_t) (upPos + kPhaseTaps)] = x;
        const double* hist = &upHist[(size_t) upPos]; // hist[j] = x[m - j]
        for (int p = 0; p < kFactor; ++p)
        {
            double acc = 0.0;
            const auto& c = phase[(size_t) p];
            for (int j = 0; j < kPhaseTaps; ++j)
                acc += c[(size_t) j] * hist[j];
            out[p] = acc;
        }
    }

    // kFactor high-rate samples in, one base-rate sample out. The output is
    // taken at the first of the kFactor samples so the total delay is a whole
    // number of base-rate samples.
    double downsample(const double* in)
    {
        for (int p = 0; p < kFactor; ++p)
        {
            downPos = (downPos + kHist - 1) % kHist;
            downHist[(size_t) downPos] = in[p];
            downHist[(size_t) (downPos + kHist)] = in[p];
        }
        // downHist[downPos + i] is the sample i steps before the newest one.
        const double* hist = &downHist[(size_t) (downPos + kFactor - 1)];
        double acc = 0.0;
        for (int k = 0; k < kTaps; ++k)
            acc += h[(size_t) k] * hist[k];
        return acc;
    }

private:
    static constexpr int kHist = kTaps + kFactor;

    static double besselI0(double x)
    {
        double sum = 1.0, term = 1.0;
        for (int k = 1; k < 50; ++k)
        {
            term *= (x / (2.0 * k)) * (x / (2.0 * k));
            sum += term;
            if (term < 1e-12 * sum)
                break;
        }
        return sum;
    }

    std::array<double, kTaps> h {};
    std::array<std::array<double, kPhaseTaps>, kFactor> phase {};
    std::array<double, 2 * kPhaseTaps> upHist {};
    std::array<double, 2 * kHist> downHist {};
    int upPos = 0;
    int downPos = 0;
};

} // namespace drive
