// WebAssembly wrapper for ClearDrive: the same DSP sources the VST3 uses, behind the
// small C interface every demo plugin exposes (see wasm/build.sh and wasm/widechorus.cpp).
//
//   plug_set(index, value)   parameter in manifest order, in plain units (dB, Hz, 0..1, 0/1)
//   plug_meter(i)            none
//   plug_tone(hz)            the tone curve the editor draws, in dB (drive::toneResponseDb), for wasm/equiv/tone-curve.mjs
//   plug_cab(hz)             the cabinet's part of it (drive::cabResponseDb), likewise

#include "DriveEngine.cpp"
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

drive::DriveEngine engine;
drive::Params params;
float buf[4][kMaxBlock];
} // namespace

extern "C"
{
PLUG_EXPORT ("plug_init") void plug_init (double sampleRate)
{
    engine.prepare (sampleRate);
    engine.setParams (params);
}

PLUG_EXPORT ("plug_buffer") float* plug_buffer (int ch) { return buf[ch & 3]; }
PLUG_EXPORT ("plug_max_block") int plug_max_block() { return kMaxBlock; }
PLUG_EXPORT ("plug_latency") int plug_latency() { return engine.latencySamples(); }

// Order must match cleardrive/manifest.json (and ClearDriveProcessor::processBlock)
PLUG_EXPORT ("plug_set") void plug_set (int index, float v)
{
    switch (index)
    {
        case 0:  params.gainDb = v; break;
        case 1:  params.tightHz = v; break;
        case 2:  params.lowDb = v; break;
        case 3:  params.midDb = v; break;
        case 4:  params.highDb = v; break;
        case 5:  params.harmonics = v; break;
        case 6:  params.mudDb = v; break;
        case 7:  params.presenceDb = v; break;
        case 8:  params.leadDb = v; break;
        case 9:  params.leadHz = v; break;
        case 10: params.hiCutHz = v; break;
        case 11: params.airDb = v; break;
        case 12: params.cab = v > 0.5f; break;
        case 13: params.width = v; break;
        case 14: params.gateDb = v; break;
        case 15: params.outputDb = v; break;
        default: break;
    }
}

PLUG_EXPORT ("plug_process") void plug_process (int n)
{
    n = std::clamp (n, 0, kMaxBlock);
    engine.setParams (params);
    engine.process (buf[0], buf[1], buf[2], buf[3], n);
}

PLUG_EXPORT ("plug_meter") float plug_meter (int) { return 0.0f; }

PLUG_EXPORT ("plug_tone") double plug_tone (double hz) { return drive::toneResponseDb (params, hz); }
PLUG_EXPORT ("plug_cab") double plug_cab (double hz) { return drive::cabResponseDb (hz); }
}
