#pragma once

// Late reverberation: 16-line feedback delay network with a Hadamard mixing
// matrix. Left and right outputs tap the lines with orthogonal sign patterns,
// so the two ears receive an uncorrelated, enveloping tail.
//
// High frequencies die away sooner, as walls and air absorb them. Relative to
// rt60 (the value at 500 Hz), the reverb time is about 85 % at 2 kHz, 60 % at
// 4 kHz, 40 % at 8 kHz and 25 % at 16 kHz.

#include "DspUtil.h"
#include <array>

namespace space {

struct FdnTargets
{
    double predelaySeconds = 0.01;
    // Added on top of the predelay without gliding: a change crossfades (Doppler switched on or off)
    double extraDelaySeconds = 0.0;
    double meanFreePath = 4.0; // m, sets the line lengths
    double rt60 = 0.6;         // s, at 500 Hz and below
    double energy = 0.4;       // energy per ear at 1 kHz, relative to a unit impulse
};

class FdnReverb
{
public:
    static constexpr int kLines = 16;

    void prepare(double sampleRate);
    void reset();

    // Call once per sub-block. Changes glide smoothly.
    void setTargets(const FdnTargets& t, int samplesInBlock);

    // Writes (not adds) n samples.
    void process(const float* in, float* outL, float* outR, int n);

private:
    void updateLoop();

    double fs = 48000.0;
    FdnTargets target;
    bool snap = true;

    DelayLine predelay;
    double predelayCur = 0;
    double extraFrom = 0, extraTo = 0;   // samples
    int extraFadePos = -1, extraFadeLen = 960;

    struct Diffuser
    {
        DelayLine line;
        int length = 1;
    };
    std::array<Diffuser, 4> diffusers;

    std::array<DelayLine, kLines> lines;
    std::array<double, kLines> lengthCur {};
    // Per-line loop filter: gain times a first-order high-frequency shelf.
    std::array<float, kLines> dampB0 {}, dampB1 {}, dampA1 {}, dampX1 {}, dampY1 {};
    float outGain = 0.0f;
    double rt60Cur = 0.6, energyCur = 0.4;
};

} // namespace space
