#pragma once

#include "DspUtil.h"
#include "Oversampler.h"

namespace drive {

struct Params
{
    double gainDb = 36.0;      // 0..66, split equally over the two clip stages
    double tightHz = 80.0;     // input high-pass, 12 dB/oct
    double lowDb = 0.0;        // drive offset of the band below 120 Hz
    double midDb = 0.0;        // 120 Hz .. 2.5 kHz
    double highDb = -6.0;      // above 2.5 kHz
    double harmonics = 0.3;    // 0..1, share of even harmonics (clip asymmetry)
    double mudDb = -4.0;       // 300 Hz bell, Q 1.0
    double presenceDb = 0.0;   // 4 kHz bell, Q 0.8
    double leadDb = 0.0;       // 0..12, bell after the clipping; half of it also before
    double leadHz = 2000.0;    // 1..4 kHz, Q 0.8
    double hiCutHz = 10000.0;  // 12 dB/oct low-pass
    double airDb = 0.0;        // 12 kHz shelf
    bool cab = true;
    double width = 0.0;        // 0..1, doubling in the side signal only
    double gateDb = -80.0;     // -80 turns the gate off
    double outputDb = 0.0;
    bool multiband = true;     // false clips the whole band at once (tests only)
};

inline constexpr double kLowSplitHz = 120.0;
inline constexpr double kHighSplitHz = 2500.0;
inline constexpr double kEmphasisHz = 3000.0;
inline constexpr double kEmphasisDb = 6.0;
inline constexpr double kGateOffDb = -79.9;
inline constexpr double kLeadQ = 0.8;
inline constexpr double kLeadPreShare = 0.5; // share of Lead Boost applied before the clipping

// What the tone controls do to a quiet signal, in dB at hz: Tight, Lead (before and after the clipping),
// Mud, Presence, the cabinet, Hi-Cut, Air and the 20 Hz DC blocker, from the same filters the engine runs. The editor draws it.
// It leaves out the clipping itself and the fixed filters inside it.
double toneResponseDb(const Params& p, double hz, double sampleRate = 48000.0);
// The cabinet's part of it alone (Cab on), in dB at hz
double cabResponseDb(double hz, double sampleRate = 48000.0);

// Everything after the clipping that sets the tone: de-emphasis, Mud,
// Presence, Lead, the cabinet, Hi-Cut and Air. Runs at the base sample rate.
class ToneStack
{
public:
    void prepare(double sampleRate);
    void reset();
    // cabAmount 0..1 fades the cabinet resonances in and out without clicks.
    void update(const Params& p, double cabAmount);
    double process(double x);

private:
    friend double toneResponseDb(const Params&, double, double);
    friend double cabResponseDb(double, double);
    double fs = 48000.0;
    Biquad deEmphasis, mud, presence, lead, cabLow, cabBox, cabMid, cabHigh, hiCut, air;
    OnePole dcBlock;
};

class DriveEngine
{
public:
    void prepare(double sampleRate);
    void reset();
    void setParams(const Params& p) { target = p; }
    // inR may be null for a mono input. Stereo inputs are summed to mono.
    void process(const float* inL, const float* inR, float* outL, float* outR, int numSamples);
    int latencySamples() const { return Oversampler16::kLatency; }

private:
    struct Smoothed
    {
        double gainDb, tightHz, lowDb, midDb, highDb, harmonics, mudDb, presenceDb, leadDb, leadHz, hiCutHz, airDb,
            cab, width, outputDb;
    };

    // Clipper tanh(g x + b) - tanh(b), scaled to unity small-signal gain, with
    // first-order antiderivative anti-aliasing.
    struct Clipper
    {
        double x1 = 0.0;
        double process(double x, double bias);
    };

    struct Band
    {
        Clipper stage1, stage2;
        Biquad interHp;
        OnePole interLp;
        double process(double x, double g1, double g2, double bias1, double bias2);
    };

    void updateFilters();
    void processBlock(const float* inL, const float* inR, float* outL, float* outR, int n);

    double fs = 48000.0;
    Params target;
    Smoothed cur {};
    bool first = true;

    Biquad tight, preEmphasis, preLead;
    Oversampler16 os;
    Crossover splitLow, splitHigh, lowAllpass;
    Band bands[3];
    ToneStack tone;

    // Gate
    double gateEnv = 0.0, gateGain = 1.0;
    int gateHold = 0;
    bool gateOpen = true;

    // Width: a delayed, slowly detuned copy goes into the side signal only.
    DelayLine doubler;
    Biquad sideHp[2], eqLeft, eqRight;
    double lfoPhase = 0.0;
};

} // namespace drive
