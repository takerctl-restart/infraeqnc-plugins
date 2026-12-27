#pragma once

// Stereo reverb. The input passes a low and a high cut and the pre-delay, then feeds two paths:
//   early  the first reflections of a box-shaped room (image sources, first and second order), each input
//          channel from its own side, so the stereo picture survives into the reverb. Hall hears them with
//          two microphones, Room with a head (SpacePan's), each reflection from its own direction
//   late   a 16-channel diffuser (three steps of delays and butterflies) into a 32-line feedback delay network
// Every mixing step is orthogonal, so the only losses are the ones the decay times ask for.
// No latency. Free of JUCE: the plugin, the demo page and a host can all build it.

#include "HeadModel.h"
#include "SpatialEngine.h"
#include <array>
#include <cstdint>
#include <vector>

namespace reverb {

enum class Type { room, hall, plate, vast };
inline constexpr int kNumTypes = 4;

struct Params
{
    Type type = Type::hall;
    double decay = 2.4;       // s, time to fall by 60 dB in the middle of the spectrum, 0.2..30
    double size = 0.5;        // 0..1, 0.5 is the type's own size
    double preDelay = 0.0;    // s, 0..0.5
    double diffusion = 1.0;   // 0..1, how smeared the echoes are before they start to circulate
    double modulation = 0.25; // 0..1, slow drift of the delays
    double width = 1.0;       // 0..1.5
    double lowRatio = 1.2;    // decay time below lowHz, relative to decay
    double lowHz = 250.0;
    double highRatio = 0.4;   // decay time above highHz, relative to decay
    double highHz = 5000.0;
    // The range that gets reverb, 24 dB per octave outside it. Only what enters the reverb is cut, the dry
    // sound stays whole. 20 and 20000 are off.
    double rangeLowHz = 20.0;
    double rangeHighHz = 20000.0;
    double ducking = 0.0;     // 0..1, how far the reverb steps back while the input plays (24 dB at 1)
    double mix = 0.3;         // 0..1, equal power
    bool freeze = false;      // hold what is circulating, let nothing new in
};

class Engine
{
public:
    static constexpr int kLines = 32;
    static constexpr int kDiff = 16;
    static constexpr int kSteps = 3;
    static constexpr int kChunk = 32;
    static constexpr int kSpan = kChunk + 8;

    void prepare(double sampleRate);
    void reset();
    void setParams(const Params& p) { target = p; }

    // In place; right may equal left for a mono channel's scratch copy, never null.
    void process(float* left, float* right, int n);

    // The decay time the network is set up to give at a frequency, for the display
    static double decayAt(const Params& p, double hz);

    // How far ducking holds the reverb down now, dB (0 or less)
    float duckingDb() const { return duckDb; }

private:
    struct Ring
    {
        std::vector<float> data;
        int mask = 0, pos = 0;
        int valid = 0; // samples written since clear(); older ones read as silence, so clearing costs nothing
        void prepare(int maxDelay);
        void clear() { valid = 0; }
        void write(float x) { pos = (pos + 1) & mask; data[(size_t) pos] = x; valid = valid <= mask ? valid + 1 : valid; }
        void writeChunk(const float* x, int n);
        const float* span(int delay, int count, int n, float* scratch) const;
        void read(double from, double to, int n, float* out) const;
        float at(int d) const { return d < valid ? data[(size_t) ((pos - d) & mask)] : 0.0f; }
        float linear(double d) const { const int i = (int) d; const float t = (float) (d - i); return at(i) + t * (at(i + 1) - at(i)); }
    };

    struct Section // second order, both channels
    {
        float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
        float z[2][2] {};
        void set(double hz, double q, double fs, bool highPass);
        float process(int ch, float x)
        {
            const float y = b0 * x + z[ch][0];
            z[ch][0] = b1 * x - a1 * y + z[ch][1];
            z[ch][1] = b2 * x - a2 * y;
            return y;
        }
    };

    struct Cut // fourth-order Butterworth
    {
        Section s[2];
        void set(double hz, double fs, bool highPass)
        {
            s[0].set(hz, 0.54119610, fs, highPass);
            s[1].set(hz, 1.30656296, fs, highPass);
        }
        void clear()
        {
            for (auto& x : s)
                for (auto& c : x.z)
                    c[0] = c[1] = 0;
        }
        float process(int ch, float x) { return s[1].process(ch, s[0].process(ch, x)); }
    };

    struct Tap { float ms, gain; };
    static constexpr int kTaps = 14;

    // One reflection on its way to one ear, for Room
    struct HeadTap
    {
        double delayFrom = 0, delay = 0;
        float gainFrom = 0, gain = 0, lpA = 0;
        space::ShelfCoeffs shelf;
        float x1 = 0, y1 = 0, lp = 0;
    };
    static constexpr int kHeadTaps = space::kNumTaps - 1; // without the direct sound

    void chunk(float* left, float* right, int n);
    void glide(int n);
    void setLoop();
    void placeHeadTaps(bool jump);
    void addHeadTaps(int input, int ear, float* out, int n);
    void setType(Type t);
    void clearNetwork();
    void placeDiffuser(double k);

    double fs = 48000.0;
    Params target, cur;
    bool snap = true;

    // Changing the type mutes the reverb for a moment and moves the delays while it is silent
    Type type = Type::hall;
    float typeFade = 1.0f;

    Cut lowCut, highCut;
    double lowCutSet = -1, highCutSet = -1;
    float lowOn = 0, highOn = 0; // each cut fades in and out over 20 ms at its end of the range

    Ring pre[2];
    double preFrom = 0, preTo = 0;
    float preFade = 1.0f;

    Ring early[2];
    std::array<std::array<std::array<Tap, kTaps>, 2>, 2> taps {}; // [input][ear]
    std::array<std::array<std::array<HeadTap, 2>, kHeadTaps>, 2> headTaps {}; // [input][reflection][ear]
    double headScale = -1.0, lateFrom = 0, lateDelay = 0; // samples the late path waits behind the early one
    space::Biquad presence[2];
    Ring earlySmear[2][2];
    float earlyLp[2] {};

    std::array<std::array<Ring, kDiff>, kSteps> diff;
    std::array<std::array<double, kDiff>, kSteps> diffLen {}, diffCur {}; // at scale 1, and as it is now, samples

    std::vector<float> lineData;
    int lineMask = 0, linePos = 0, lineValid = 0;
    std::array<double, kLines> baseLen {}; // at scale 1, samples
    std::array<double, kLines> readFrom {};
    std::array<double, kLines> phaseA {}, phaseB {}, phaseR {};
    double scale = 1.0, scalePrev = 1.0;
    float freezeAmount = 0.0f;
    float gatePrev = 1.0f; // of what enters the network

    // Loss of one trip round each line: gain, a low shelf and a high shelf
    std::array<float, kLines> lb0 {}, lb1 {}, la1 {}, lx {}, ly {};
    std::array<float, kLines> hb0 {}, hb1 {}, ha1 {}, hx {}, hy {};
    std::array<float, kLines / 2> rotCos {}, rotSin {};
    double loopKey[8] {};
    double lateTarget = 0.0;
    float lateGain = 0.0f, lateGainPrev = 0.0f;

    float envIn = 0, envWet = 0, duckDb = 0, duckGain = 1;
    float dryPrev = 1, wetPrev = 0, widthPrev = 1;
};

} // namespace reverb
