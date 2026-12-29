#pragma once
// PlainEQ's sound: up to eight points in a row, each on the whole signal, on its centre or on its sides, with a gain
// that can follow the level of its own part of the sound. No latency. No JUCE: the plugin, the demo page and the tests
// build the same code.
#include <array>
#include <cmath>

namespace eq {

inline constexpr int kPoints = 8;
inline constexpr double kMinHz = 20.0, kMaxHz = 20000.0, kMaxGain = 18.0, kMinQ = 0.25, kMaxQ = 16.0;
inline constexpr std::array<int, 6> kOrders { 1, 2, 3, 4, 6, 8 }; // how steep a cut can be, 6 dB/oct for each
inline constexpr int kMaxSections = 4;

enum class Type { lowCut, lowShelf, bell, highShelf, highCut };
enum class Place { all, centre, sides };
inline constexpr bool isCut(Type t) { return t == Type::lowCut || t == Type::highCut; }

struct Point
{
    bool on = false;
    Type type = Type::bell;
    double hz = 1000.0, gainDb = 0.0, q = 1.0;
    int order = 2; // of a cut
    Place place = Place::all;
    bool dynamic = false; // cuts are never dynamic
    double thresholdDb = -30.0, releaseMs = 120.0;
    bool follows() const { return dynamic && ! isCut(type); }
};

struct Params
{
    std::array<Point, kPoints> points;
    double outputDb = 0.0;
    int listen = -1; // the point whose part of the sound is heard alone; -1 for none
};

struct Coeffs { double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0; };

// The filters are fitted to the analogue curve: poles by impulse invariance, the numerator from the analogue magnitude
// at 0 Hz, at the point's own frequency and at half the sampling rate (after M. Vicanek, "Matched Second Order Digital
// Filters", 2016), so a curve near the top of the range keeps its shape.
double analogPower(Type, double x, double gainDb, double q); // |H|^2 at x = f / f0, one second-order section
int design(const Point&, double gainDb, double sampleRate, std::array<Coeffs, kMaxSections>& out); // number of sections
double magnitudeDb(const Coeffs&, double hz, double sampleRate);

struct Biquad
{
    Coeffs c;
    double z[2][2] {};
    double run(double x, int ch)
    {
        auto& s = z[ch];
        const double y = c.b0 * x + s[0];
        s[0] = c.b1 * x - c.a1 * y + s[1];
        s[1] = c.b2 * x - c.a2 * y;
        return y;
    }
    void clear() { z[0][0] = z[0][1] = z[1][0] = z[1][1] = 0.0; }
};

class Engine
{
public:
    void setParams(const Params& p) { target = p; }
    void prepare(double sampleRate);
    void reset(); // silent, with every setting where it should be
    void process(float* l, float* r, int n);

    // As of the last block: the gain a point has now, and how loud its part of the sound is (only while it follows)
    double activeGain(int point) const { return slots[(size_t) point].active().gainNow; }
    double levelDb(int point) const;

private:
    // One point as it stands. Small moves glide. A change of kind, order, place or on/off, or a jump, sets up the other
    // half of the slot, which takes over once it has settled: a filter that is swept in an instant thumps.
    struct Voice
    {
        Point p; // where it is now, on its way to the settings
        double gainNow = 0.0, follow = 0.0;
        double tuned[3] { -1, 0, 0 };
        int sections = 0;
        std::array<Biquad, kMaxSections> s;
        void run(double& l, double& r);
    };
    struct Slot
    {
        Voice now, next;
        bool changing = false;
        int fade = 0;
        double envelope = 0.0, rise = 0.0, fall = 0.0;
        Biquad detector;
        const Voice& active() const { return changing ? next : now; }
    };
    void step(Slot&, const Point&);
    void move(Voice&, const Point&, const Slot&, bool snap);

    double fs = 48000.0;
    Params target;
    std::array<Slot, kPoints> slots;
    int countdown = 0;
    double out = 1.0, outTo = 1.0, outStep = 0.01;
    double glide = 0.02, heard = 0.0, heardStep = 0.004;
    int settle = 1440, cross = 960;
    Place heardPlace = Place::all;
    std::array<Biquad, 2> ears;
};

} // namespace eq
