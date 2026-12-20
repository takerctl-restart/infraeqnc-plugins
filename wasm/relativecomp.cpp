// WebAssembly wrapper for RelativeComp: the same DSP header the VST3 uses, behind the small C interface
// every demo plugin exposes (see wasm/widechorus.cpp), plus a sidechain:
//
//   plug_buffer(ch)          0 = in L, 1 = in R, 2 = out L, 3 = out R, 4 = key L, 5 = key R
//   plug_set(index, value)   relativecomp/manifest.json order: 13 global parameters, then 15 per set
//                            (Full, Low, Mid, High) in the order of rc::BandParams below
//   plug_key(connected)      1 = buffers 4 and 5 carry the other track; 0 = no sidechain (as in the plugin)
//   plug_meter(i)            set s (0 Full .. 3 High): 3s = gain change dB, 3s+1 = self level dB, 3s+2 = key level dB;
//                            12 = output peak and 13 = limiter gain since the last read (linear)
//   plug_curve(set, mode, x) the band's static curve (rc::staticGainDb) with that set's values and the given
//                            mode, for the equivalence check of the demo's graph (wasm/equiv/gain-curve.mjs)

#include "RelativeCompDSP.h"

#if defined(__wasm__)
 #define PLUG_EXPORT(name) __attribute__ ((export_name (name)))
#else
 #define PLUG_EXPORT(name)
#endif

namespace
{
constexpr int kMaxBlock = 1024;
constexpr int kGlobals = 13, kPerSet = 15;

rc::Engine engine;
rc::Params p;
float buf[6][kMaxBlock];
bool keyConnected = false;
double fsNow = 48000.0;
float outPeak = 0.0f, limGain = 1.0f;

rc::BandParams& setRef (int s) { return s == 0 ? p.full : p.bands[(size_t) s - 1]; }
} // namespace

extern "C"
{
PLUG_EXPORT ("plug_init") void plug_init (double sampleRate)
{
    fsNow = sampleRate;
    engine.prepare (sampleRate);
    engine.setParams (p);
}

PLUG_EXPORT ("plug_buffer") float* plug_buffer (int ch) { return buf[ch < 0 || ch > 5 ? 0 : ch]; }
PLUG_EXPORT ("plug_max_block") int plug_max_block() { return kMaxBlock; }
PLUG_EXPORT ("plug_latency") int plug_latency() { engine.setParams (p); return engine.getLatency(); }
PLUG_EXPORT ("plug_key") void plug_key (int connected) { keyConnected = connected != 0; }

PLUG_EXPORT ("plug_set") void plug_set (int index, float v)
{
    if (index < kGlobals)
    {
        switch (index)
        {
            case 0: p.threeBand = v > 0.5f; break;
            case 1: p.link = v > 0.5f; break;
            case 2: p.lookahead = v > 0.5f; break;
            case 3: p.weighting = v > 0.5f; break;
            case 4: p.xLowHz = v; break;
            case 5: p.xHighHz = v; break;
            case 6: p.outputDb = v; break;
            case 7: p.hpfHz = v; break;
            case 8: p.lpfHz = v; break;
            case 9: p.hpfOrder = rc::orderForSlopeIndex ((int) std::lround (v)); break;
            case 10: p.lpfOrder = rc::orderForSlopeIndex ((int) std::lround (v)); break;
            case 11: p.limiter = v > 0.5f; break;
            case 12: p.ceilingDb = v; break;
            default: break;
        }
        return;
    }
    const int s = (index - kGlobals) / kPerSet, k = (index - kGlobals) % kPerSet;
    if (s > 3) return;
    auto& b = setRef (s);
    switch (k)
    {
        case 0: b.on = v > 0.5f; break;
        case 1: b.mode = std::clamp ((int) std::lround (v), 0, 2); break;
        case 2: b.attackMs = v; break;
        case 3: b.releaseMs = v; break;
        case 4: b.maxCutDb = v; break;
        case 5: b.maxBoostDb = v; break;
        case 6: b.threshDb = v; break;
        case 7: b.ratio = v; break;
        case 8: b.kneeDb = v; break;
        case 9: b.duckThreshDb = v; break;
        case 10: b.duckRatio = v; break;
        case 11: b.targetDb = v; break;
        case 12: b.amount = v; break;
        case 13: b.floorDb = v; break;
        case 14: b.gainDb = v; break;
        default: break;
    }
}

PLUG_EXPORT ("plug_process") void plug_process (int n)
{
    n = std::clamp (n, 0, kMaxBlock);
    engine.setParams (p);
    std::copy_n (buf[0], n, buf[2]);
    std::copy_n (buf[1], n, buf[3]);
    engine.process (buf[2], buf[3], keyConnected ? buf[4] : nullptr, keyConnected ? buf[5] : nullptr, n);
    outPeak = std::max (outPeak, (float) engine.takeOutPeak());
    limGain = std::min (limGain, (float) engine.takeLimiterGain());
}

PLUG_EXPORT ("plug_curve") double plug_curve (int s, int mode, double x)
{
    auto b = setRef (std::clamp (s, 0, 3));
    b.mode = mode;
    return rc::staticGainDb (b, x);
}

PLUG_EXPORT ("plug_meter") float plug_meter (int i)
{
    if (i >= 0 && i < 12)
    {
        const auto& d = i < 3 ? engine.fullBand() : engine.band (i / 3 - 1);
        const int k = i % 3;
        return (float) (k == 0 ? d.gainDb() : k == 1 ? d.mainDb() : d.keyDb());
    }
    if (i == 12) { const float v = outPeak; outPeak = 0.0f; return v; }
    if (i == 13) { const float v = limGain; limGain = 1.0f; return v; }
    return 0.0f;
}
}
