// WebAssembly wrapper for SpacePan: the same DSP sources the VST3 uses, behind the
// small C interface every demo plugin exposes (see wasm/build.sh and wasm/widechorus.cpp).
//
//   plug_set(index, value)   parameter in manifest order, in plain units (deg, m, 0..1, Hz, dB)
//   plug_meter(i)            0 = how stereo the input is (0..1), which the room view uses to draw one or two sources

#include "Path.h"
#include "SpatialEngine.cpp"
#include "FdnReverb.cpp"
#include <algorithm>
#include <cmath>

// Exported names for the .wasm; a plain native build (the equivalence check in wasm/equiv) ignores them.
#if defined(__wasm__)
 #define PLUG_EXPORT(name) __attribute__ ((export_name (name)))
#else
 #define PLUG_EXPORT(name)
#endif

namespace
{
constexpr int kMaxBlock = 1024;
constexpr float kItdBandFullHz = 4000.0f; // same as SpacePanProcessor

space::SpatialEngine engine;
constexpr int kNumParams = 22;
// path, A azimuth, A distance, B azimuth, B distance, position, then the rest as before, then the ear
float values[kNumParams] = { 1.0f, -60.0f, 2.0f, 60.0f, 2.0f, 0.5f, 0.5f, 0.6f, kItdBandFullHz, 10.0f, 0.35f, 1.0f, -3.0f, 0.0f, -9.0f, -9.0f, 0.5f, 0.0f, 0.5f,
                             (float) space::Room::kDefaultEarX, (float) space::Room::kDefaultEarY, 1.0f };
float buf[4][kMaxBlock];

// Same mapping as SpacePanProcessor::processBlock
space::Params params()
{
    space::Params p;
    const auto at = space::pointOnPath ((space::PathMode) std::clamp ((int) std::lround (values[0]), 0, 2),
                                        { values[1], values[2] }, { values[3], values[4] }, values[5]);
    p.azimuthDeg = at.azimuthDeg;
    p.distance = at.distance;
    p.width = values[6];
    p.depth = values[7];
    p.itdFullBand = values[8] >= kItdBandFullHz - 0.5f;
    if (!p.itdFullBand)
        p.itdCrossoverHz = values[8];
    p.roomSize = values[9];
    p.absorption = values[10];
    p.decay = values[11];
    p.roomPresenceDb = values[12];
    p.directDb = values[13];
    p.earlyDb = values[14];
    p.lateDb = values[15];
    p.mix = values[16];
    p.doppler = values[17] > 0.5f;
    p.dopplerAmount = values[18];
    p.listenerX = values[19];
    p.listenerY = values[20];
    p.pathInRoom = values[21] < 0.5f; // Follow Ear off
    for (double* db : { &p.directDb, &p.earlyDb, &p.lateDb })
        if (*db <= -47.95)
            *db = -200.0;
    return p;
}
} // namespace

extern "C"
{
PLUG_EXPORT ("plug_init") void plug_init (double sampleRate)
{
    engine.prepare (sampleRate);
    engine.setParams (params());
}

PLUG_EXPORT ("plug_buffer") float* plug_buffer (int ch) { return buf[ch & 3]; }
PLUG_EXPORT ("plug_max_block") int plug_max_block() { return kMaxBlock; }
PLUG_EXPORT ("plug_latency") int plug_latency() { return engine.latencySamples(); }

// Order must match spacepan/manifest.json
PLUG_EXPORT ("plug_set") void plug_set (int index, float v)
{
    if (index >= 0 && index < kNumParams)
        values[index] = v;
}

PLUG_EXPORT ("plug_process") void plug_process (int n)
{
    n = std::clamp (n, 0, kMaxBlock);
    engine.setParams (params());
    engine.process (buf[0], buf[1], buf[2], buf[3], n);
}

PLUG_EXPORT ("plug_meter") float plug_meter (int i) { return i == 0 ? engine.stereoness() : 0.0f; }
}
