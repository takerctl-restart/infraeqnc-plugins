// WebAssembly wrapper for FineTune: the same DSP header the VST3 uses, behind the
// small C interface every demo plugin exposes (see wasm/widechorus.cpp for the full list).
//
//   plug_set(index, value)   0 = A4 reference (Hz), 1 = division (1..96),
//                            2 = steps, 3 = fine (cents)  -- the order of finetune/manifest.json
//   plug_meter(i)            none (always 0)

#include "FineTuneDSP.h"

#if defined(__wasm__)
 #define PLUG_EXPORT(name) __attribute__ ((export_name (name)))
#else
 #define PLUG_EXPORT(name)
#endif

namespace
{
constexpr int kMaxBlock = 1024;

ft::Engine engine;
ft::Params params;
float buf[4][kMaxBlock];
} // namespace

extern "C"
{
PLUG_EXPORT ("plug_init") void plug_init (double sampleRate) { engine.prepare (sampleRate, 2, kMaxBlock); }
PLUG_EXPORT ("plug_buffer") float* plug_buffer (int ch) { return buf[ch & 3]; }
PLUG_EXPORT ("plug_max_block") int plug_max_block() { return kMaxBlock; }
PLUG_EXPORT ("plug_latency") int plug_latency() { return engine.latency(); }

PLUG_EXPORT ("plug_set") void plug_set (int index, float v)
{
    switch (index)
    {
        case 0: params.refHz = v; break;
        case 1: params.division = std::clamp ((int) std::lround (v), ft::minDivision, ft::maxDivision); break;
        case 2: params.steps = (int) std::lround (v); break;
        case 3: params.fineCents = v; break;
        default: break;
    }
}

PLUG_EXPORT ("plug_process") void plug_process (int n)
{
    n = std::clamp (n, 0, kMaxBlock);
    std::copy_n (buf[0], n, buf[2]);
    std::copy_n (buf[1], n, buf[3]);
    float* io[2] = { buf[2], buf[3] };
    engine.setCents (ft::totalCents (params));
    engine.process (io, 2, n);
}

PLUG_EXPORT ("plug_meter") float plug_meter (int) { return 0.0f; }
}
