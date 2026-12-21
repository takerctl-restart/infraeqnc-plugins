#pragma once

// Pan and room engine. Each input channel is a point source in a shoebox room.
// For every source the engine renders the direct sound and 24 image-source
// reflections, each through the head model from its own direction, then adds
// a diffuse late tail from the FDN. No JUCE dependency, so it can be tested
// on its own.

#include "DspUtil.h"
#include "Path.h"
#include "FdnReverb.h"
#include "HeadModel.h"

#include <array>
#include <atomic>

namespace space {

struct Params
{
    double azimuthDeg = 0.0;  // -90 left .. +90 right
    double distance = 1.5;    // m
    double width = 0.5;       // 0..1, spread of a stereo input
    double depth = 0.6;       // 0..1, strength of the head cues
    double roomSize = 10.0;   // m, room width
    double absorption = 0.35; // 0..1, wall absorption coefficient
    double decay = 1.0;       // multiplier on the computed reverb time
    double directDb = 0.0;
    double earlyDb = -9.0;
    double lateDb = -9.0;
    double mix = 0.5;         // 0 direct only, 0.5 both at full level, 1 room only

    // Level of the room sound (early and late) at 2.5 kHz, bell EQ with Q 1.
    double roomPresenceDb = -3.0;

    // Interaural time difference of the direct sound. With itdFullBand it
    // applies to all frequencies. Otherwise only below itdCrossoverHz
    // (24 dB/oct crossover), and above it the ears differ by head shadow alone,
    // which combs less when the mix is summed to mono.
    bool itdFullBand = true;
    double itdCrossoverHz = 1500.0;

    // Doppler: while the source moves, its pitch rises on the way in and falls on the way out.
    // A source that stands still plays on time at any distance: the extra delay follows only the
    // difference from a reference distance that catches up slowly (kDopplerReturn*).
    // dopplerAmount scales the shift; 1 = sound at 343 m/s.
    bool doppler = false;
    double dopplerAmount = 1.0; // 0..kDopplerMaxAmount

    // Where the ear sits in the room, as a share of the width (from the left wall) and of the length
    // (from the back wall).
    double listenerX = 0.5, listenerY = 0.4;
    // false: azimuthDeg and distance are the ear's own, so the source moves with the ear and only the room
    // answers differently. true: they are about the room's reference point, so the source stays in the room
    // and the ear moves away from it (SpatialEngine::setParams turns them into the ear's view).
    bool pathInRoom = false;
};

constexpr double kDopplerMaxAmount = 2.0;
// Furthest the moving distance may run ahead of the reference distance, either way, in metres
constexpr double kDopplerSpanMeters = 10.0;
// How the reference distance catches up once the source stops: with this time constant, but never
// faster than kDopplerReturnSpeed. The catching up bends the pitch the other way by at most
// kDopplerReturnSpeed / 343 m/s (about 5 cents at Amount 100 %).
constexpr double kDopplerReturnSeconds = 2.0;
constexpr double kDopplerReturnSpeed = 1.0; // m/s
// Fastest the source may move while Doppler is on (a sudden jump would sweep the pitch wildly)
constexpr double kDopplerMaxSpeed = 40.0; // m/s

struct Room
{
    double width = 10, length = 13, height = 3.5;
    double listenerX = 5.0, listenerY = 5.2, listenerZ = 1.6;
    // The reference point a path kept in the room is drawn around: where the ear sits by default
    double refX = 5.0, refY = 5.2;

    // earX, earY: where the ear sits, as shares of the width and the length (see Params)
    static Room fromSize(double size, double earX = kDefaultEarX, double earY = kDefaultEarY);
    static constexpr double kDefaultEarX = 0.5, kDefaultEarY = 0.4;
    static constexpr double kMinEar = 0.05, kMaxEar = 0.95;
    double volume() const { return width * length * height; }
    double surface() const { return 2.0 * (width * length + width * height + length * height); }
    double rt60(double absorption, double decay) const;
};

// Largest spread of a stereo input to each side of the azimuth, at width 1.
constexpr double kMaxSpreadDeg = 45.0;

struct TapTarget
{
    double delay[2] {};      // samples
    double delayHigh[2] {};  // samples, above the ITD crossover (direct sound only)
    float gain[2] {};
    double alpha[2] {};   // head-shadow shelf
    double lowpassHz = 1e9;
};

constexpr int kNumTaps = 25; // direct + 6 first-order + 18 second-order reflections

// What the wall takes from a source outside the room (none inside): a level and a 6 dB/oct roll-off.
struct WallLoss
{
    double gain = 1.0;
    double lowpassHz = 1e9;
};
WallLoss wallLoss(const Room& room, double lateralDeg, double distance);

// Fills taps[0] with the direct sound and taps[1..24] with reflections.
// highItdShare is the share of the time difference above the ITD crossover
// (1 = all frequencies). Returns the mean extra delay of the second-order
// reflections in seconds.
double computeTaps(const Room& room, double lateralDeg, double distance, double depth,
                   double absorption, double sampleRate, double baseDelay, double highItdShare,
                   std::array<TapTarget, kNumTaps>& taps);

class SourceRenderer
{
public:
    // extraDelaySamples: room for the shared Doppler delay on top of the taps' own
    void prepare(double sampleRate, int maxDelaySamples, int extraDelaySamples);
    void reset();
    void setCrossover(double hz);
    void setTargets(const std::array<TapTarget, kNumTaps>& targets, int samplesInBlock);
    // Delay added to every tap (Doppler). glide = true moves it over the block (bends the pitch);
    // false crossfades to it, as when Doppler is switched on or off.
    void setSharedDelay(double samples, int samplesInBlock, bool glide);
    void jumpSharedDelay(double samples);   // at once, for the first block after a reset

    // Adds the rendered ears to the output buffers.
    void process(const float* in, float inGain, float* directL, float* directR,
                 float* earlyL, float* earlyR, int n);

private:
    // The direct sound's delays glide (only the head's time difference moves them). A reflection's delay
    // never glides: a new value is reached by a short crossfade from the old one, so moving the source
    // does not bend the pitch of the reflections; between fades the delay holds still.
    struct Ear
    {
        double delay = 0, delayStep = 0;
        double delayTo = 0;  // reflections: the latest target, taken up by the next crossfade
        double fadeTo = 0;   // reflections: the delay the running crossfade goes to
        double delayHigh = 0, delayHighStep = 0;
        float gain = 0, gainStep = 0;
        ShelfCoeffs shelf;
        float x1 = 0, y1 = 0;
        float lpA = 0, lp = 0;
    };
    struct Tap
    {
        Ear ear[2];
    };

    double fs = 48000.0;
    bool snap = true;
    int fadeLen = 960, holdLen = 2880;
    int fadePos = -1, holdLeft = 0;   // the reflections' shared crossfade (-1 = none) and the hold after it
    bool reflectionsMoved = false;
    double shared = 0, sharedStep = 0;              // Doppler delay, gliding
    double sharedFrom = 0, sharedTo = 0;            // ... or crossfading
    int sharedFadePos = -1;
    bool sharedPending = false;                     // a switch that came during the crossfade, taken up after it
    double sharedPendingTo = 0;
    DelayLine line;
    // Band-split copies of the input for the direct sound.
    double crossoverHz = 1500.0;
    Crossover split;
    DelayLine lowLine, highLine;
    std::array<Tap, kNumTaps> taps;
};

class SpatialEngine
{
public:
    static constexpr int kChunk = 32;

    void prepare(double sampleRate);
    void reset();

    // Doppler adds a fixed delay while it is on (the centre of its range), so it changes only when switched.
    int latencySamples() const { return baseDelay + (target.doppler ? dopplerCentre : 0); }
    // A path kept in the room is turned into where the ear hears it here, so everything after this sees
    // the ear's own azimuth and distance (and they glide as the ear moves).
    void setParams(const Params& p);

    // inR may be null for a mono input. Inputs and outputs may alias.
    void process(const float* inL, const float* inR, float* outL, float* outR, int n);

    // 0 = the input is mono (left equals right), 1 = clearly stereo.
    float stereoness() const { return stereoAtomic.load(std::memory_order_relaxed); }

private:
    void processChunk(const float* inL, const float* inR, float* outL, float* outR, int n);
    void smoothParams(int n);
    void updateDoppler(int n);
    void updatePresence(double db);

    double fs = 48000.0;
    int baseDelay = 16;
    bool snap = true;

    int dopplerCentre = 0;            // samples
    bool dopplerActive = false;
    double movingDistance = 1.5;      // follows the distance at no more than kDopplerMaxSpeed
    double referenceDistance = 1.5;   // catches up with it slowly
    double sharedDelay = 0;           // samples, as last given to the renderers

    Params target, cur;
    double highItdShare = 1.0; // glides between 0 and 1 as itdFullBand changes

    SourceRenderer renderer[2];
    FdnReverb late;
    Biquad earlyHp[2], lateHp;
    AllpassChain earlyDiffuser[2];
    Biquad earlyPresence[2], latePresence;
    double presenceDb = 0.0;

    double sideEnv = 0, midEnv = 0, stereo = 0;
    std::atomic<float> stereoAtomic { 0.0f };

    float directGain = 0, earlyGain = 0, lateGain = 0;
};

} // namespace space
