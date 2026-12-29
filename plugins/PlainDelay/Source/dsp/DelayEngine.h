#pragma once

// Stereo delay. Two lines, one per side; each repeat passes the loop once more: range, character, smear.
//   Routing  Stereo: each side repeats itself. Ping-Pong: the input starts on one side and every repeat
//            changes sides. Both use the two sides' own times, so a ping-pong can limp.
//   Clean    repeats stay as they are; a new time is reached by a crossfade, so the pitch never moves
//   Tape     repeats saturate, dull and waver a little more each time; a new time is reached by gliding, which
//            bends the pitch as a tape machine does
// Feedback may pass 100 %: the repeats then grow until the loop holds them (a limiter in Clean, the tape itself in
// Tape). No latency. Free of JUCE: the plugin, the demo page and a host can all build it.

#include <array>
#include <vector>

namespace delay {

enum class Routing { stereo, pingPong };
enum class Character { clean, tape };

inline constexpr double kMaxSeconds = 5.0;

struct Params
{
    double timeL = 0.375, timeR = 0.375; // s, 0.001..kMaxSeconds
    Routing routing = Routing::stereo;
    bool rightFirst = false;      // Ping-Pong: which side the input starts on
    Character character = Character::clean;
    double feedback = 0.45;       // 0..1.2, level of each repeat relative to the one before
    double rangeLowHz = 80.0;     // what every pass through the loop keeps, 12 dB per octave; 20 and 20000 are off
    double rangeHighHz = 9000.0;
    double smear = 0.0;           // 0..1, how far the repeats blur into each other
    double drive = 0.35;          // 0..1, Tape: how hard the tape is hit
    double wobble = 0.3;          // 0..1, Tape: wow and flutter
    double width = 1.0;           // 0..1, 0 puts both sides in the middle
    double ducking = 0.0;         // 0..1, how far the repeats step back while the input plays (24 dB at 1)
    double mix = 0.3;             // 0..1, equal power
};

class Engine
{
public:
    void prepare(double sampleRate);
    void reset();
    void setParams(const Params& p) { target = p; }
    void process(float* left, float* right, int n); // in place

private:
    static constexpr int kChunk = 32, kSmearStages = 4;

    struct Line
    {
        std::vector<float> data;
        int mask = 0, pos = 0, valid = 0;
        void prepare(int maxDelay);
        void write(float x) { pos = (pos + 1) & mask; data[(size_t) pos] = x; valid = valid <= mask ? valid + 1 : valid; }
        float at(int d) const { return d < valid ? data[(size_t) ((pos - d) & mask)] : 0.0f; }
        float cubic(double d) const;
    };
    struct Filter // second-order Butterworth in state-variable form, which stays calm while it is moved
    {
        float g1 = 0, g2 = 0, g3 = 0, s1 = 0, s2 = 0;
        void set(double hz, double fs);
        float process(float x, bool highPass)
        {
            const float v3 = x - s2, v1 = g1 * s1 + g2 * v3, v2 = s2 + g2 * s1 + g3 * v3;
            s1 = 2.0f * v1 - s1;
            s2 = 2.0f * v2 - s2;
            return highPass ? x - 1.41421356f * v1 - v2 : v2;
        }
    };
    struct Side
    {
        Line line;
        double from = 0, to = 0, glide = 0; // samples: Clean's crossfade, and where Tape's head is
        float fade = 1.0f;
        Filter low, high, tapeTop;
        float dcX = 0, dcY = 0;
        double satX = 0, satF = 0;          // the saturation's last input and its integral there
        std::array<Line, kSmearStages> smear;
        double phaseWow = 0, phaseFlutter = 0;
    };

    void chunk(float* left, float* right, int n);
    float loop(int side, float x);

    double fs = 48000.0;
    int smearLength[2][kSmearStages] {};
    float dcPole = 1.0f;
    Params target, cur;
    bool snap = true;
    Side sides[2];
    float ping = 0, onRight = 0, tape = 0;  // the switches, moving over 20 ms
    float lowOn = 0, highOn = 0, smearNow = 0, drive = 1;
    double lowSet = -1, highSet = -1;
    float limiter = 0;                      // the loop's level, for Clean's limiter
    float envIn = 0, envWet = 0, duckGain = 1;
    float dryPrev = 1, wetPrev = 0, widthPrev = 1, fbPrev = 0;
};

} // namespace delay
