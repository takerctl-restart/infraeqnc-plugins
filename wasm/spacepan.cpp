// WebAssembly wrapper for SpacePan: the same DSP sources the VST3 uses, behind the
// small C interface every demo plugin exposes (see wasm/build.sh and wasm/widechorus.cpp).
//
//   plug_set(index, value)   parameter in manifest order, in plain units (deg, m, 0..1, Hz, dB)
//   plug_meter(i)            0 = how stereo the input is (0..1), which the room view uses to draw one or two sources

#include "SpatialEngine.cpp"
#include "FdnReverb.cpp"
#include <algorithm>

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
constexpr int kNumParams = 15;
float values[kNumParams] = { 0.0f, 1.5f, 0.5f, 0.6f, kItdBandFullHz, 10.0f, 0.35f, 1.0f, -3.0f, 0.0f, -9.0f, -9.0f, 0.5f, 0.0f, 1.0f };
float buf[4][kMaxBlock];

// Same mapping as SpacePanProcessor::processBlock
space::Params params()
{
    space::Params p;
    p.azimuthDeg = values[0];
    p.distance = values[1];
    p.width = values[2];
    p.depth = values[3];
    p.itdFullBand = values[4] >= kItdBandFullHz - 0.5f;
    if (!p.itdFullBand)
        p.itdCrossoverHz = values[4];
    p.roomSize = values[5];
    p.absorption = values[6];
    p.decay = values[7];
    p.roomPresenceDb = values[8];
    p.directDb = values[9];
    p.earlyDb = values[10];
    p.lateDb = values[11];
    p.mix = values[12];
    p.doppler = values[13] > 0.5f;
    p.dopplerAmount = values[14];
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
