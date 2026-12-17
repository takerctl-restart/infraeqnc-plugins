// WebAssembly wrapper for WideChorus: the same DSP header the VST3 uses, behind the
// small C interface every demo plugin exposes (see wasm/build.sh).
//
//   plug_init(sampleRate)    prepare the engine
//   plug_buffer(ch)          float[kMaxBlock] buffers: 0 = in L, 1 = in R, 2 = out L, 3 = out R
//   plug_set(index, value)   parameter in manifest order, in plain units (Hz, ms, dB, 0..1, 0/1)
//   plug_process(n)          n <= kMaxBlock
//   plug_latency()           samples
//   plug_meter(i)            0 = correlation (-1..1), 1 = L/R balance in dB (same as the plugin's meters)

#include "WideChorusDSP.h"

// Exported names for the .wasm; a plain native build (the equivalence check in wasm/equiv) ignores them.
#if defined(__wasm__)
 #define PLUG_EXPORT(name) __attribute__ ((export_name (name)))
#else
 #define PLUG_EXPORT(name)
#endif

namespace
{
constexpr int kMaxBlock = 1024;

wc::Engine engine;
wc::Params params;
float buf[4][kMaxBlock];

double meterLL = 0, meterRR = 0, meterLR = 0, meterCoeff = 0.99;
float correlation = 1.0f, balanceDb = 0.0f;
} // namespace

extern "C"
{
PLUG_EXPORT ("plug_init") void plug_init (double sampleRate)
{
    engine.prepare (sampleRate);
    engine.setParams (params);
    meterLL = meterRR = meterLR = 0.0;
    meterCoeff = std::exp (-1.0 / (0.3 * sampleRate));
}

PLUG_EXPORT ("plug_buffer") float* plug_buffer (int ch) { return buf[ch & 3]; }
PLUG_EXPORT ("plug_max_block") int plug_max_block() { return kMaxBlock; }
PLUG_EXPORT ("plug_latency") int plug_latency() { return engine.getLatency(); }

// Order must match widechorus/manifest.json
PLUG_EXPORT ("plug_set") void plug_set (int index, float v)
{
    switch (index)
    {
        case 0: params.wideOn      = v > 0.5f; break;
        case 1: params.width       = v; break;
        case 2: params.monoBelowHz = v; break;
        case 3: params.sideToneHz  = v; break;
        case 4: params.chorusOn    = v > 0.5f; break;
        case 5: params.rateHz      = v; break;
        case 6: params.depth       = v; break;
        case 7: params.delayMs     = v; break;
        case 8: params.mix         = v; break;
        case 9: params.outputDb    = v; break;
        default: break;
    }
}

PLUG_EXPORT ("plug_process") void plug_process (int n)
{
    n = std::clamp (n, 0, kMaxBlock);
    engine.setParams (params);

    engine.process (buf[0], buf[1], buf[2], buf[3], n);

    for (int i = 0; i < n; ++i)
    {
        const double l = buf[2][i], r = buf[3][i];
        meterLL = meterCoeff * meterLL + l * l;
        meterRR = meterCoeff * meterRR + r * r;
        meterLR = meterCoeff * meterLR + l * r;
    }
    constexpr double eps = 1e-12;
    const double denom = std::sqrt (meterLL * meterRR);
    correlation = denom > eps ? (float) (meterLR / denom) : 1.0f;
    balanceDb = (meterLL > eps || meterRR > eps) ? (float) (10.0 * std::log10 ((meterLL + eps) / (meterRR + eps))) : 0.0f;
}

PLUG_EXPORT ("plug_meter") float plug_meter (int i)
{
    return i == 0 ? correlation : i == 1 ? balanceDb : 0.0f;
}
}
