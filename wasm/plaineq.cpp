// WebAssembly wrapper for PlainEQ: the same DSP sources the VST3 uses, behind the
// small C interface every demo plugin exposes (see wasm/build.sh and wasm/widechorus.cpp).
//
//   plug_set(index, value)   parameter in manifest order, in plain units: ten for each point, then the output, then the
//                            point heard alone (-1 for none), which the VST3 does not have as a parameter
//   plug_meter(i)            0..7 the gain each point has now, 8..15 how loud its part of the sound is, in dB
//   plug_curve(point, gain)  what the point does with that gain, as the VST3 draws it: plug_curve_size() values in dB,
//                            evenly from 20 Hz to 20 kHz. The page runs a second instance for this.

#include "EqEngine.cpp"

// Exported names for the .wasm; a plain native build (the equivalence check in wasm/equiv) ignores them.
#if defined(__wasm__)
 #define PLUG_EXPORT(name) __attribute__ ((export_name (name)))
#else
 #define PLUG_EXPORT(name)
#endif

namespace
{
constexpr int kMaxBlock = 1024, kCurve = 408, kPerPoint = 10;

eq::Engine engine;
eq::Params params;
float buf[4][kMaxBlock];
float curve[kCurve];
} // namespace

extern "C"
{
PLUG_EXPORT ("plug_init") void plug_init (double sampleRate)
{
    engine.setParams (params);
    engine.prepare (sampleRate);
}

PLUG_EXPORT ("plug_buffer") float* plug_buffer (int ch) { return buf[ch & 3]; }
PLUG_EXPORT ("plug_max_block") int plug_max_block() { return kMaxBlock; }
PLUG_EXPORT ("plug_latency") int plug_latency() { return 0; }

// Order must match plaineq/manifest.json (and PointParams::get)
PLUG_EXPORT ("plug_set") void plug_set (int index, float v)
{
    constexpr int points = eq::kPoints * kPerPoint;
    if (index == points) params.outputDb = v;
    if (index == points + 1) params.listen = (int) std::lround (v);
    if (index < 0 || index >= points) return;
    auto& p = params.points[(size_t) (index / kPerPoint)];
    const int choice = std::max (0, (int) std::lround (v));
    switch (index % kPerPoint)
    {
        case 0: p.on = v > 0.5f; break;
        case 1: p.type = (eq::Type) std::min (choice, 4); break;
        case 2: p.hz = v; break;
        case 3: p.gainDb = v; break;
        case 4: p.q = v; break;
        case 5: p.order = eq::kOrders[(size_t) std::min (choice, (int) eq::kOrders.size() - 1)]; break;
        case 6: p.place = (eq::Place) std::min (choice, 2); break;
        case 7: p.dynamic = v > 0.5f; break;
        case 8: p.thresholdDb = v; break;
        default: p.releaseMs = v; break;
    }
}

PLUG_EXPORT ("plug_process") void plug_process (int n)
{
    n = std::clamp (n, 0, kMaxBlock);
    engine.setParams (params);
    // As in the plugin: a broken sample would stay in the filters for good, so it counts as silence
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < n; ++i)
            buf[2 + c][i] = std::abs (buf[c][i]) < 1.0e4f ? buf[c][i] : 0.0f;
    engine.process (buf[2], buf[3], n);
}

PLUG_EXPORT ("plug_meter") float plug_meter (int i)
{
    const int point = i & 7;
    return (float) (i < eq::kPoints ? engine.activeGain (point) : engine.levelDb (point));
}

PLUG_EXPORT ("plug_curve_size") int plug_curve_size() { return kCurve; }
PLUG_EXPORT ("plug_curve") float* plug_curve (int point, double gainDb)
{
    constexpr double rate = 96000.0; // as in EqView: there the top of the range is free
    std::array<eq::Coeffs, eq::kMaxSections> c;
    const int n = eq::design (params.points[(size_t) (point & 7)], gainDb, rate, c);
    for (int i = 0; i < kCurve; ++i)
    {
        const double hz = eq::kMinHz * std::pow (1000.0, i / (double) (kCurve - 1));
        double db = 0.0;
        for (int k = 0; k < n; ++k) db += eq::magnitudeDb (c[(size_t) k], hz, rate);
        curve[i] = (float) db;
    }
    return curve;
}
}
