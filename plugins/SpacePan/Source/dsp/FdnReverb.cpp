#include "FdnReverb.h"
#include "HeadModel.h"

namespace space {

namespace {

constexpr double kMaxPredelay = 0.5;  // s
constexpr double kMaxExtraDelay = 0.25; // s
constexpr double kMaxLine = 0.3;      // s
constexpr double kMinLine = 0.011;    // s, shortest base length before spreading
constexpr double kDiffuserMs[4] = { 4.7, 3.6, 12.7, 9.3 };
constexpr float kDiffuserGain = 0.6f;
constexpr double kGlideSeconds = 0.05;

// High-frequency damping shelf. Its midpoint sits at kHfMidHz, and well above
// it each pass loses kHfExtra times the low-frequency loss on top. With these
// values the reverb time follows the ratios given in the header.
constexpr double kHfMidHz = 11300.0;
constexpr double kHfExtra = 4.5;

constexpr float kInSign[FdnReverb::kLines] = { 1, -1, 1, 1, -1, 1, -1, -1, 1, 1, -1, 1, -1, -1, 1, -1 };

// Line lengths spread over a 1:3 range with a slight detune, so no two
// lines share a common period.
double lineFactor(int i)
{
    return std::pow(3.0, i / (double) (FdnReverb::kLines - 1)) * (1.0 + 0.017 * std::sin(i * 2.3));
}

void hadamard16(float* v)
{
    for (int len = 1; len < 16; len <<= 1)
        for (int i = 0; i < 16; i += len << 1)
            for (int j = i; j < i + len; ++j)
            {
                const float a = v[j], b = v[j + len];
                v[j] = a + b;
                v[j + len] = a - b;
            }
    for (int i = 0; i < 16; ++i)
        v[i] *= 0.25f;
}

} // namespace

void FdnReverb::prepare(double sampleRate)
{
    fs = sampleRate;
    predelay.prepare((int) ((kMaxPredelay + kMaxExtraDelay) * fs) + 2);
    extraFadeLen = std::max(1, (int) std::lround(0.02 * fs));
    for (int i = 0; i < 4; ++i)
    {
        diffusers[(size_t) i].length = std::max(2, (int) (kDiffuserMs[i] * 0.001 * fs));
        diffusers[(size_t) i].line.prepare(diffusers[(size_t) i].length + 2);
    }
    for (auto& l : lines)
        l.prepare((int) (kMaxLine * fs) + 2);
    reset();
}

void FdnReverb::reset()
{
    predelay.reset();
    extraFrom = extraTo = 0;
    extraFadePos = -1;
    for (auto& d : diffusers)
        d.line.reset();
    for (auto& l : lines)
        l.reset();
    dampX1.fill(0.0f);
    dampY1.fill(0.0f);
    snap = true;
}

void FdnReverb::setTargets(const FdnTargets& t, int samplesInBlock)
{
    target = t;
    const double extra = std::clamp(t.extraDelaySeconds, 0.0, kMaxExtraDelay) * fs;
    if (snap)
    {
        extraFrom = extraTo = extra;
        extraFadePos = -1;
    }
    else if (extraFadePos < 0 && std::abs(extra - extraTo) > 0.5)
    {
        extraFrom = extraTo;
        extraTo = extra;
        extraFadePos = 0;
    }
    const double k = snap ? 1.0 : 1.0 - std::exp(-samplesInBlock / (kGlideSeconds * fs));
    snap = false;

    const double base = std::max(kMinLine, t.meanFreePath / kSpeedOfSound);
    for (int i = 0; i < kLines; ++i)
    {
        const double len = std::min(base * lineFactor(i) * fs, kMaxLine * fs);
        lengthCur[(size_t) i] += k * (len - lengthCur[(size_t) i]);
    }
    predelayCur += k * (std::clamp(t.predelaySeconds, 0.0, kMaxPredelay) * fs - predelayCur);
    rt60Cur = std::exp(std::log(rt60Cur) + k * (std::log(std::max(0.05, t.rt60)) - std::log(rt60Cur)));
    energyCur += k * (t.energy - energyCur);
    updateLoop();
}

void FdnReverb::updateLoop()
{
    auto prewarp = [this](double hz) { return 2.0 * fs * std::tan(kPi * std::min(hz, 0.49 * fs) / fs); };
    const double bilinK = 2.0 * fs;
    for (int i = 0; i < kLines; ++i)
    {
        const double len = lengthCur[(size_t) i];
        const double lossDb = 60.0 * len / (rt60Cur * fs);
        const double g0 = std::pow(10.0, -lossDb / 20.0);
        // Shelf (1 + s/wz) / (1 + s/wp): unity at DC, 1/G at high frequencies.
        const double rootG = std::pow(10.0, kHfExtra * lossDb / 40.0);
        const double wz = prewarp(kHfMidHz * rootG);
        const double wp = prewarp(kHfMidHz / rootG);
        const double den = 1.0 + bilinK / wp;
        dampB0[(size_t) i] = (float) (g0 * (1.0 + bilinK / wz) / den);
        dampB1[(size_t) i] = (float) (g0 * (1.0 - bilinK / wz) / den);
        dampA1[(size_t) i] = (float) ((1.0 - bilinK / wp) / den);
    }

    // Energy reaching each output over all passes is g^2 / (1 - g^2), with g
    // the loop gain. The level is set at 1 kHz, where the diffuse-field target
    // applies; higher frequencies come out lower as they die away sooner.
    const double cw = std::cos(2.0 * kPi * 1000.0 / fs);
    double meanG2 = 0.0;
    for (int i = 0; i < kLines; ++i)
    {
        const double b0 = dampB0[(size_t) i], b1 = dampB1[(size_t) i], a1 = dampA1[(size_t) i];
        meanG2 += (b0 * b0 + b1 * b1 + 2.0 * b0 * b1 * cw) / (1.0 + a1 * a1 + 2.0 * a1 * cw);
    }
    meanG2 /= kLines;
    const double tailEnergy = meanG2 / std::max(1e-6, 1.0 - meanG2);
    outGain = (float) std::sqrt(std::max(0.0, energyCur) / tailEnergy);
}

void FdnReverb::process(const float* in, float* outL, float* outR, int n)
{
    float v[kLines];
    for (int s = 0; s < n; ++s)
    {
        predelay.write(in[s]);
        float x;
        if (extraFadePos < 0)
            x = predelay.readLinear(predelayCur + extraTo);
        else
        {
            const float w = (float) extraFadePos / (float) extraFadeLen;
            const float a = predelay.readLinear(predelayCur + extraFrom), b = predelay.readLinear(predelayCur + extraTo);
            x = a + w * (b - a);
            if (++extraFadePos >= extraFadeLen)
                extraFadePos = -1;
        }

        for (auto& d : diffusers)
        {
            const float delayed = d.line.readLinear(d.length - 1);
            const float w = x + kDiffuserGain * delayed;
            x = delayed - kDiffuserGain * w;
            d.line.write(w);
        }

        float l = 0.0f, r = 0.0f;
        for (int i = 0; i < kLines; ++i)
        {
            const float raw = lines[(size_t) i].readLinear(lengthCur[(size_t) i] - 1.0);
            const size_t u = (size_t) i;
            const float st = dampB0[u] * raw + dampB1[u] * dampX1[u] - dampA1[u] * dampY1[u];
            dampX1[u] = raw;
            dampY1[u] = st;
            v[i] = st;
            l += st;
            r += (i & 1) ? -st : st;
        }
        outL[s] = l * outGain;
        outR[s] = r * outGain;

        hadamard16(v);
        for (int i = 0; i < kLines; ++i)
            lines[(size_t) i].write(v[i] + x * kInSign[i] * 0.25f);
    }
}

} // namespace space
