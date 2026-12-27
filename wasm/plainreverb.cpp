// WebAssembly wrapper for PlainReverb: the same DSP sources the VST3 uses, behind the
// small C interface every demo plugin exposes (see wasm/build.sh and wasm/widechorus.cpp).
//
//   plug_set(index, value)   parameter in manifest order, in plain units (s, 0..1, ms, Hz, 0/1)
//   plug_meter(i)            none
//   plug_decay(hz)           how long a pitch lasts (reverb::Engine::decayAt), for wasm/equiv/decay-curve.mjs

#include "ReverbEngine.cpp"
#include "SpatialEngine.cpp" // Room's reflections are SpacePan's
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

reverb::Engine engine;
reverb::Params params;
float buf[4][kMaxBlock];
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

// Order must match plainreverb/manifest.json (and ReverbProcessor::params)
PLUG_EXPORT ("plug_set") void plug_set (int index, float v)
{
    switch (index)
    {
        case 0:  params.type = (reverb::Type) std::clamp ((int) std::lround (v), 0, reverb::kNumTypes - 1); break;
        case 1:  params.decay = v; break;
        case 2:  params.size = v; break;
        case 3:  params.preDelay = v * 0.001; break;
        case 4:  params.diffusion = v; break;
        case 5:  params.modulation = v; break;
        case 6:  params.lowRatio = v; break;
        case 7:  params.lowHz = v; break;
        case 8:  params.highRatio = v; break;
        case 9:  params.highHz = v; break;
        case 10: params.rangeLowHz = v; break;
        case 11: params.rangeHighHz = v; break;
        case 12: params.width = v; break;
        case 13: params.ducking = v; break;
        case 14: params.mix = v; break;
        case 15: params.freeze = v > 0.5f; break;
        default: break;
    }
}

PLUG_EXPORT ("plug_process") void plug_process (int n)
{
    n = std::clamp (n, 0, kMaxBlock);
    engine.setParams (params);
    // As in the plugin: a broken sample in the visitor's file would circulate for ever, so it counts as silence
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < n; ++i)
            buf[2 + c][i] = std::abs (buf[c][i]) < 1.0e4f ? buf[c][i] : 0.0f;
    engine.process (buf[2], buf[3], n);
}

PLUG_EXPORT ("plug_meter") float plug_meter (int) { return 0.0f; }
PLUG_EXPORT ("plug_decay") double plug_decay (double hz) { return reverb::Engine::decayAt (params, hz); }
}
