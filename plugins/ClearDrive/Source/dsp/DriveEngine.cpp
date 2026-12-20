#include "DriveEngine.h"

namespace drive {

namespace {

constexpr int kSubBlock = 32;
constexpr double kSmoothMs = 30.0;

// Interstage filters, between the two clip stages.
constexpr double kInterHpHz = 120.0;
constexpr double kInterLpHz = 7000.0;      // low and mid bands
constexpr double kInterLpHighHz = 14000.0; // high band keeps its top end

// Clip asymmetry at Harmonics = 100 %.
constexpr double kBias1 = 0.6;
constexpr double kBias2 = 0.25;

// Output level: about -18 dBFS rms and -4 dBFS peak at the default settings.
constexpr double kBandSum = 0.1;

// Width
constexpr double kDoublerMs = 18.0;
constexpr double kDoublerDepthMs = 1.2; // +-4 cent at 0.31 Hz
constexpr double kDoublerRateHz = 0.31;
constexpr double kSideHpHz = 150.0;
constexpr double kEqShift = 0.08;       // +-8 % around 2.5 kHz
constexpr double kEqDb = 3.0;

// Gate
constexpr double kGateReleaseMs = 50.0;
constexpr double kGateHoldMs = 30.0;
constexpr double kGateOpenMs = 1.0;
constexpr double kGateCloseMs = 60.0;
constexpr double kGateHysteresis = 0.5; // closes 6 dB below the threshold

double logCosh(double v)
{
    const double a = std::abs(v);
    return a + std::log1p(std::exp(-2.0 * a)) - 0.6931471805599453;
}

double coeff(double ms, double rate) { return std::exp(-1000.0 / (ms * rate)); }

} // namespace

// ---------------------------------------------------------------- ToneStack

void ToneStack::prepare(double sampleRate)
{
    fs = sampleRate;
    dcBlock.setHighPass(20.0, fs);
    reset();
}

void ToneStack::reset()
{
    for (Biquad* b : { &deEmphasis, &mud, &presence, &lead, &cabLow, &cabBox, &cabMid, &cabHigh, &hiCut, &air })
        b->reset();
    dcBlock.reset();
}

void ToneStack::update(const Params& p, double cabAmount)
{
    const double top = 0.45 * fs;
    deEmphasis.setHighShelf(kEmphasisHz, kEmphasisDb, fs);
    mud.setPeak(300.0, 1.0, p.mudDb, fs);
    presence.setPeak(4000.0, 0.8, p.presenceDb, fs);
    lead.setPeak(p.leadHz, kLeadQ, p.leadDb, fs);
    cabLow.setPeak(100.0, 1.2, 3.0 * cabAmount, fs);
    cabBox.setPeak(400.0, 1.0, -3.0 * cabAmount, fs);
    cabMid.setPeak(2500.0, 1.0, 2.0 * cabAmount, fs);
    cabHigh.setPeak(std::min(5000.0, top), 1.2, 2.5 * cabAmount, fs);
    hiCut.setLowPass(std::min(p.hiCutHz, top), fs);
    air.setHighShelf(std::min(12000.0, 0.4 * fs), p.airDb, fs);
}

double toneResponseDb(const Params& p, double hz, double sampleRate)
{
    Biquad tight, preLead;
    tight.setHighPass(p.tightHz, sampleRate);
    preLead.setPeak(p.leadHz, kLeadQ, p.leadDb * kLeadPreShare, sampleRate);
    ToneStack tone;
    tone.prepare(sampleRate);
    tone.update(p, p.cab ? 1.0 : 0.0);
    // The emphasis shelves before and after the clipping cancel for a quiet signal
    double db = tight.magnitudeDb(hz, sampleRate) + preLead.magnitudeDb(hz, sampleRate) + tone.dcBlock.magnitudeDb(hz, sampleRate);
    for (const Biquad* b : { &tone.mud, &tone.presence, &tone.lead, &tone.cabLow, &tone.cabBox, &tone.cabMid, &tone.cabHigh,
                             &tone.hiCut, &tone.air })
        db += b->magnitudeDb(hz, sampleRate);
    return db;
}

double cabResponseDb(double hz, double sampleRate)
{
    ToneStack tone;
    tone.prepare(sampleRate);
    tone.update(Params {}, 1.0);
    double db = 0.0;
    for (const Biquad* b : { &tone.cabLow, &tone.cabBox, &tone.cabMid, &tone.cabHigh })
        db += b->magnitudeDb(hz, sampleRate);
    return db;
}

double ToneStack::process(double x)
{
    x = dcBlock.process(x);
    x = deEmphasis.process(x);
    x = mud.process(x);
    x = presence.process(x);
    x = lead.process(x);
    x = cabLow.process(x);
    x = cabBox.process(x);
    x = cabMid.process(x);
    x = cabHigh.process(x);
    x = hiCut.process(x);
    return air.process(x);
}

// ---------------------------------------------------------------- Clipping

double DriveEngine::Clipper::process(double x, double bias)
{
    const double tb = std::tanh(bias);
    const double s = 1.0 - tb * tb;
    const double dx = x - x1;
    double y;
    if (std::abs(dx) < 1e-7)
        y = (std::tanh(0.5 * (x + x1) + bias) - tb) / s;
    else
    {
        const double fNow = logCosh(x + bias) - x * tb;
        const double fPrev = logCosh(x1 + bias) - x1 * tb;
        y = (fNow - fPrev) / (dx * s);
    }
    x1 = x;
    return y;
}

double DriveEngine::Band::process(double x, double g1, double g2, double bias1, double bias2)
{
    double y = stage1.process(x * g1, bias1);
    y = interLp.process(interHp.process(y));
    return stage2.process(y * g2, bias2);
}

// ---------------------------------------------------------------- Engine

void DriveEngine::prepare(double sampleRate)
{
    fs = sampleRate;
    const double hi = fs * Oversampler16::kFactor;
    splitLow.setup(kLowSplitHz, hi);
    splitHigh.setup(kHighSplitHz, hi);
    lowAllpass.setup(kHighSplitHz, hi);
    for (int b = 0; b < 3; ++b)
    {
        bands[b].interHp.setHighPass(kInterHpHz, hi);
        bands[b].interLp.setLowPass(b == 2 ? kInterLpHighHz : kInterLpHz, hi);
    }
    tone.prepare(fs);
    doubler.prepare((int) std::ceil((kDoublerMs + kDoublerDepthMs) * 0.001 * fs) + 8);
    for (auto& f : sideHp)
        f.setHighPass(kSideHpHz, fs);
    eqLeft.setPeak(2500.0 * (1.0 - kEqShift), 1.5, kEqDb, fs);
    eqRight.setPeak(2500.0 * (1.0 + kEqShift), 1.5, kEqDb, fs);
    reset();
}

void DriveEngine::reset()
{
    tight.reset();
    preEmphasis.reset();
    preLead.reset();
    os.reset();
    splitLow.reset();
    splitHigh.reset();
    lowAllpass.reset();
    for (auto& b : bands)
    {
        b.stage1 = {};
        b.stage2 = {};
        b.interHp.reset();
        b.interLp.reset();
    }
    tone.reset();
    doubler.reset();
    for (auto& f : sideHp)
        f.reset();
    eqLeft.reset();
    eqRight.reset();
    gateEnv = 0.0;
    gateGain = 1.0;
    gateHold = 0;
    gateOpen = true;
    lfoPhase = 0.0;
    first = true;
}

void DriveEngine::updateFilters()
{
    tight.setHighPass(cur.tightHz, fs);
    preEmphasis.setHighShelf(kEmphasisHz, -kEmphasisDb, fs);
    preLead.setPeak(cur.leadHz, kLeadQ, cur.leadDb * kLeadPreShare, fs);
    Params p = target;
    p.mudDb = cur.mudDb;
    p.presenceDb = cur.presenceDb;
    p.leadDb = cur.leadDb;
    p.leadHz = cur.leadHz;
    p.hiCutHz = cur.hiCutHz;
    p.airDb = cur.airDb;
    tone.update(p, cur.cab);
}

void DriveEngine::process(const float* inL, const float* inR, float* outL, float* outR, int numSamples)
{
    for (int pos = 0; pos < numSamples; pos += kSubBlock)
    {
        const int n = std::min(kSubBlock, numSamples - pos);
        processBlock(inL + pos, inR ? inR + pos : nullptr, outL + pos, outR + pos, n);
    }
}

void DriveEngine::processBlock(const float* inL, const float* inR, float* outL, float* outR, int n)
{
    const Smoothed goal { target.gainDb, target.tightHz, target.lowDb, target.midDb, target.highDb,
                          target.harmonics, target.mudDb, target.presenceDb, target.leadDb, target.leadHz, target.hiCutHz, target.airDb,
                          target.cab ? 1.0 : 0.0, target.width, target.outputDb };
    const Smoothed start = first ? goal : cur;
    if (first)
        cur = goal;
    else
    {
        // One step of a 30 ms one-pole per sub-block; gains ramp linearly inside it.
        const double a = coeff(kSmoothMs, fs / n);
        auto step = [a](double& c, double g) { c = g + a * (c - g); };
        step(cur.gainDb, goal.gainDb);
        step(cur.tightHz, goal.tightHz);
        step(cur.lowDb, goal.lowDb);
        step(cur.midDb, goal.midDb);
        step(cur.highDb, goal.highDb);
        step(cur.harmonics, goal.harmonics);
        step(cur.mudDb, goal.mudDb);
        step(cur.presenceDb, goal.presenceDb);
        step(cur.leadDb, goal.leadDb);
        step(cur.leadHz, goal.leadHz);
        step(cur.hiCutHz, goal.hiCutHz);
        step(cur.airDb, goal.airDb);
        step(cur.cab, goal.cab);
        step(cur.width, goal.width);
        step(cur.outputDb, goal.outputDb);
    }
    first = false;
    updateFilters();

    const double half0 = start.gainDb * 0.5, half1 = cur.gainDb * 0.5;
    const double g2a = dbToGain(half0), g2b = dbToGain(half1);
    const double offA[3] = { start.lowDb, start.midDb, start.highDb };
    const double offB[3] = { cur.lowDb, cur.midDb, cur.highDb };
    double g1a[3], g1b[3];
    for (int b = 0; b < 3; ++b)
    {
        g1a[b] = dbToGain(half0 + offA[b]);
        g1b[b] = dbToGain(half1 + offB[b]);
    }
    const double bias1 = kBias1 * cur.harmonics, bias2 = kBias2 * cur.harmonics;
    const double outA = dbToGain(start.outputDb) * kBandSum, outB = dbToGain(cur.outputDb) * kBandSum;
    const double wA = start.width, wB = cur.width;

    const bool gateOn = target.gateDb > kGateOffDb;
    const double thr = dbToGain(target.gateDb);
    const double rel = coeff(kGateReleaseMs, fs);
    const double openC = coeff(kGateOpenMs, fs), closeC = coeff(kGateCloseMs, fs);
    const int holdSamples = (int) (kGateHoldMs * 0.001 * fs);
    const double lfoStep = kDoublerRateHz / fs;
    const double baseDelay = kDoublerMs * 0.001 * fs, depth = kDoublerDepthMs * 0.001 * fs;

    double up[Oversampler16::kFactor], down[Oversampler16::kFactor];
    for (int i = 0; i < n; ++i)
    {
        const double t = (i + 1.0) / n;
        double x = inR ? 0.5 * ((double) inL[i] + (double) inR[i]) : (double) inL[i];
        x = tight.process(x);

        // Gate on the clean input, before any gain. Turned off, it opens at its own pace instead of jumping.
        const double ax = std::abs(x);
        gateEnv = ax > gateEnv ? ax : ax + rel * (gateEnv - ax);
        if (! gateOn)
        {
            gateOpen = true;
            gateHold = 0;
        }
        else if (gateEnv > thr)
        {
            gateOpen = true;
            gateHold = holdSamples;
        }
        else if (gateEnv < thr * kGateHysteresis)
        {
            if (gateHold > 0)
                --gateHold;
            else
                gateOpen = false;
        }
        const double goalGain = gateOpen ? 1.0 : 0.0;
        gateGain = goalGain + (gateOpen ? openC : closeC) * (gateGain - goalGain);
        x *= gateGain;

        x = preLead.process(preEmphasis.process(x));
        os.upsample(x, up);

        const double g2 = g2a + t * (g2b - g2a);
        double g1[3];
        for (int b = 0; b < 3; ++b)
            g1[b] = g1a[b] + t * (g1b[b] - g1a[b]);

        for (int k = 0; k < Oversampler16::kFactor; ++k)
        {
            if (target.multiband)
            {
                double low, rest, mid, high;
                splitLow.process(up[k], low, rest);
                splitHigh.process(rest, mid, high);
                low = lowAllpass.allpass(low);
                down[k] = bands[0].process(low, g1[0], g2, bias1, bias2)
                        + bands[1].process(mid, g1[1], g2, bias1, bias2)
                        + bands[2].process(high, g1[2], g2, bias1, bias2);
            }
            else
                down[k] = bands[1].process(up[k], g1[1], g2, bias1, bias2);
        }

        const double m = tone.process(os.downsample(down)) * (outA + t * (outB - outA));

        // Width: the side signal holds a delayed, detuned copy above 150 Hz and
        // a +-8 % shift of a 2.5 kHz bell. Left plus right is always 2 m.
        doubler.write(m);
        lfoPhase += lfoStep;
        if (lfoPhase >= 1.0)
            lfoPhase -= 1.0;
        const double d = doubler.readCubic(baseDelay + depth * std::sin(2.0 * kPi * lfoPhase));
        const double dHp = sideHp[1].process(sideHp[0].process(d));
        const double eqDiff = eqLeft.process(m) - eqRight.process(m);
        const double side = (wA + t * (wB - wA)) * 0.5 * (dHp + eqDiff);

        outL[i] = (float) (m + side);
        outR[i] = (float) (m - side);
    }
}

} // namespace drive
