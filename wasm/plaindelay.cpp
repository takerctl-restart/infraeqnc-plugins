// WebAssembly wrapper for PlainDelay: the same DSP sources the VST3 uses, behind the
// small C interface every demo plugin exposes (see wasm/build.sh and wasm/widechorus.cpp).
//
//   plug_set(index, value)   parameter in manifest order, in plain units (ms, 0..1, Hz, 0/1, note numbers); the last one
//                            is the song's tempo, which a host would tell the plugin
//   plug_meter(i)            none
//   plug_time(side)          the time in seconds, for wasm/equiv/delay-times.mjs

#include "DelayEngine.cpp"
#include "Notes.h"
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

delay::Engine engine;
delay::Params params;
float buf[4][kMaxBlock];
float timeMs[2] = { 375.0f, 250.0f };
int note[2] = { 10, 8 };
bool linked = true, synced = true;
double bpm = 120.0;

// As in DelayProcessor::params
void setTimes()
{
    auto time = [] (int side) { return synced ? delay::noteSeconds (note[side], bpm) : timeMs[side] * 0.001; };
    params.timeL = time (0);
    params.timeR = linked ? params.timeL : time (1);
}
} // namespace

extern "C"
{
PLUG_EXPORT ("plug_init") void plug_init (double sampleRate)
{
    setTimes();
    engine.setParams (params);
    engine.prepare (sampleRate);
}

// The demo calls this after stopping: with Feedback past 100 % the repeats would go on for ever
PLUG_EXPORT ("plug_reset") void plug_reset() { engine.reset(); }
PLUG_EXPORT ("plug_buffer") float* plug_buffer (int ch) { return buf[ch & 3]; }
PLUG_EXPORT ("plug_max_block") int plug_max_block() { return kMaxBlock; }
PLUG_EXPORT ("plug_latency") int plug_latency() { return 0; }

// Order must match plaindelay/manifest.json (and DelayProcessor::params)
PLUG_EXPORT ("plug_set") void plug_set (int index, float v)
{
    switch (index)
    {
        case 0:  params.routing = v > 0.5f ? delay::Routing::pingPong : delay::Routing::stereo; break;
        case 1:  params.character = v > 0.5f ? delay::Character::tape : delay::Character::clean; break;
        case 2:  timeMs[0] = v; break;
        case 3:  timeMs[1] = v; break;
        case 4:  note[0] = (int) std::lround (v); break;
        case 5:  note[1] = (int) std::lround (v); break;
        case 6:  linked = v > 0.5f; break;
        case 7:  synced = v > 0.5f; break;
        case 8:  params.feedback = v; break;
        case 9:  params.smear = v; break;
        case 10: params.drive = v; break;
        case 11: params.wobble = v; break;
        case 12: params.rangeLowHz = v; break;
        case 13: params.rangeHighHz = v; break;
        case 14: params.width = v; break;
        case 15: params.ducking = v; break;
        case 16: params.mix = v; break;
        case 17: params.rightFirst = v > 0.5f; break;
        case 18: bpm = v; break;
        default: break;
    }
    setTimes();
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
PLUG_EXPORT ("plug_time") double plug_time (int side) { return side == 0 ? params.timeL : params.timeR; }
}
