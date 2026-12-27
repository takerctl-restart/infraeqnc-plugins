#include "ReverbEngine.h"

#include <algorithm>
#include <cmath>

namespace reverb {

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kMaxPre = 0.5;
constexpr double kMaxScale = 2.5;
constexpr double kMaxModSeconds = 0.0012;
constexpr double kGlide = 0.05;      // s
constexpr double kSizeGlide = 0.25;  // s, slower: moving the walls bends the pitch of what circulates
constexpr float kSmearGain = 0.5f;
constexpr double kSmearMs[2][2] = { { 1.13, 2.71 }, { 1.29, 2.93 } };

// Room: the room SpacePan opens with, a stereo pair of sources in front of the listener
constexpr double kRoomMetres = 10.0, kRoomAbsorption = 0.35, kRoomHead = 0.6;
constexpr double kRoomSourceDeg = 22.5, kRoomSourceMetres = 1.5;
constexpr double kPresenceHz = 2500.0, kPresenceDb = -3.0; // where a small room's sound piles up

// What makes the four types different. The knobs do the rest.
struct TypeShape
{
    double lineMinMs, lineSpread;  // shortest line, and the longest relative to it
    double stepMs[Engine::kSteps]; // length of the diffuser's steps
    float direct;                  // diffuser heard before the first trip round the lines
    float earlyShare;              // part of the energy that is early reflections
    double room[3];                // m: width, depth, height, for Hall's early reflections
    double modRate;                // Hz
};

constexpr TypeShape kShapes[kNumTypes] = {
    { 18.0, 3.0, { 4.0, 8.0, 15.0 }, 0.3f, 0.28f, { 1, 1, 1 }, 0.60 },
    { 36.0, 2.7, { 11.0, 21.0, 38.0 }, 0.5f, 0.18f, { 21.0, 33.0, 14.0 }, 0.35 },
    { 14.0, 4.4, { 2.3, 4.9, 11.7 }, 0.7f, 0.0f, { 1, 1, 1 }, 0.70 },
    { 92.0, 2.8, { 37.0, 71.0, 140.0 }, 0.5f, 0.0f, { 1, 1, 1 }, 0.22 },
};

const TypeShape& shapeOf(Type t) { return kShapes[(int) t]; }

// Fixed pseudo-random numbers: the same reverb every time and on every machine
struct Lcg
{
    uint32_t s;
    double next() { s = s * 1664525u + 1013904223u; return (s >> 8) / 16777216.0; }
};

// How each ear listens to the lines (and to the first 16 as diffuser channels): signs orthogonal between the
// ears, so the two sides are unrelated. Not rows of the mixing matrix: such a row would undo the last mix.
constexpr float kEarL[Engine::kLines] = { -1, -1, -1, 1, 1, 1, 1, -1, -1, -1, -1, 1, -1, -1, -1, 1,
                                          1, 1, 1, -1, 1, 1, 1, -1, 1, 1, 1, 1, 1, -1, -1, -1 };
constexpr float kEarR[Engine::kLines] = { 1, 1, 1, -1, -1, -1, 1, -1, -1, -1, 1, -1, -1, -1, -1, 1,
                                          1, -1, -1, -1, 1, 1, -1, 1, -1, -1, 1, 1, 1, 1, -1, 1 };

double sizeScale(double size) { return std::pow(kMaxScale, 2.0 * std::clamp(size, 0.0, 1.0) - 1.0); }

double prewarp(double hz, double fs) { return 2.0 * fs * std::tan(kPi * std::min(hz, 0.47 * fs) / fs); }

// Decay rates (dB per second) of the three regions. The low corner stays below the high one, so the two
// shelves never add up to less loss than the longer of the decay times asks for.
struct Rates { double mid, low, high, lowHz, highHz; };

Rates ratesOf(const Params& p)
{
    const double decay = std::clamp(p.decay, 0.05, 60.0);
    const double highHz = std::clamp(p.highHz, 500.0, 20000.0);
    return { 60.0 / decay, 60.0 / (decay * std::clamp(p.lowRatio, 0.1, 4.0)),
             60.0 / (decay * std::clamp(p.highRatio, 0.05, 2.0)),
             std::clamp(p.lowHz, 20.0, 0.5 * highHz), highHz };
}

double shelfDb(double gainDb, double hz, double cornerHz, bool high)
{
    // |(jw + w0 r) / (jw + w0 / r)|^2 with r = sqrt(gain): the gain at DC, 1 far above; mirrored for the high shelf
    const double r = std::pow(10.0, gainDb / 40.0);
    const double x = high ? cornerHz / hz : hz / cornerHz;
    return 10.0 * std::log10((x * x + r * r) / (x * x + 1.0 / (r * r)));
}

} // namespace

void Engine::Ring::prepare(int maxDelay)
{
    int size = 1;
    while (size < maxDelay + 4)
        size <<= 1;
    data.assign((size_t) size, 0.0f);
    mask = size - 1;
    pos = 0;
    valid = 0;
}

void Engine::Ring::writeChunk(const float* x, int n)
{
    const int at = (pos + 1) & mask, before = std::min(n, mask + 1 - at);
    std::copy(x, x + before, data.data() + at);
    std::copy(x + before, x + n, data.data());
    pos = (pos + n) & mask;
    valid = std::min(valid + n, mask + 1);
}

// `count` samples in time order, the first of them `delay` before the first sample of the chunk of n written
// last. Straight from the buffer, or through scratch where the buffer wraps.
const float* Engine::Ring::span(int delay, int count, int n, float* scratch) const
{
    const int start = (pos - n + 1 - delay) & mask;
    const int oldest = delay + n - 1;
    if (start + count <= mask + 1 && oldest < valid)
        return data.data() + start;
    for (int i = 0; i < count; ++i)
        scratch[i] = at(oldest - i);
    return scratch;
}

// The chunk of n written last, delayed by an amount that moves evenly from one value to another
void Engine::Ring::read(double from, double to, int n, float* out) const
{
    const double inc = (to - from) / n;
    for (int s = 0; s < n; ++s)
        out[s] = linear(from + inc * (s + 1) + (n - 1 - s));
}

void Engine::Section::set(double hz, double q, double fs, bool highPass)
{
    const double w = 2.0 * kPi * std::min(hz, 0.49 * fs) / fs;
    const double cw = std::cos(w), alpha = std::sin(w) / (2.0 * q), a0 = 1.0 + alpha;
    const double side = highPass ? 1.0 + cw : 1.0 - cw;
    b0 = b2 = (float) (side / 2.0 / a0);
    b1 = (float) ((highPass ? -side : side) / a0);
    a1 = (float) (-2.0 * cw / a0);
    a2 = (float) ((1.0 - alpha) / a0);
}

double Engine::decayAt(const Params& p, double hz)
{
    const Rates r = ratesOf(p);
    // One trip round a line of the network's middle length
    const TypeShape& s = shapeOf(p.type);
    const double len = s.lineMinMs * 0.001 * std::sqrt(s.lineSpread) * sizeScale(p.size);
    const double loss = len * r.mid - shelfDb(len * (r.mid - r.low), hz, r.lowHz, false)
                        - shelfDb(len * (r.mid - r.high), hz, r.highHz, true);
    return 60.0 * len / std::max(1e-9, loss);
}

void Engine::prepare(double sampleRate)
{
    fs = sampleRate;
    double longestLine = 0, longestStep[kSteps] {};
    for (const auto& s : kShapes)
    {
        longestLine = std::max(longestLine, s.lineMinMs * s.lineSpread * 1.05);
        for (int k = 0; k < kSteps; ++k)
            longestStep[k] = std::max(longestStep[k], s.stepMs[k]);
    }
    const int lineMax = (int) std::ceil((longestLine * 0.001 * kMaxScale + 2.0 * kMaxModSeconds) * fs) + 2 * kChunk + 8;
    int size = 1;
    while (size < lineMax)
        size <<= 1;
    lineMask = size - 1;
    lineData.assign((size_t) size * kLines, 0.0f);

    for (int k = 0; k < kSteps; ++k)
        for (auto& r : diff[(size_t) k])
            r.prepare((int) (longestStep[k] * 0.001 * kMaxScale * fs) + kChunk + 4);
    for (int c = 0; c < 2; ++c)
    {
        pre[c].prepare((int) (kMaxPre * fs) + 4);
        early[c].prepare((int) (0.4 * fs) + kChunk + 4);
        presence[c].setPeak(kPresenceHz, 1.0, kPresenceDb, fs);
        for (int k = 0; k < 2; ++k)
            earlySmear[c][k].prepare((int) (kSmearMs[c][k] * 0.001 * fs) + 4);
    }
    reset();
}

void Engine::reset()
{
    linePos = 0;
    clearNetwork();
    for (int c = 0; c < 2; ++c)
    {
        pre[c].clear();
    }
    lowCut.clear();
    highCut.clear();
    Lcg rnd { 77u };
    for (int i = 0; i < kLines; ++i)
    {
        phaseA[(size_t) i] = rnd.next();
        phaseB[(size_t) i] = rnd.next();
        phaseR[(size_t) i] = rnd.next();
    }
    envIn = envWet = duckDb = 0;
    duckGain = 1;
    typeFade = preFade = 1.0f;
    freezeAmount = 0;
    lowCutSet = highCutSet = -1;
    loopKey[0] = -1;
    snap = true;
}

void Engine::clearNetwork()
{
    lineValid = 0;
    for (auto& step : diff)
        for (auto& r : step)
            r.clear();
    for (int c = 0; c < 2; ++c)
    {
        early[c].clear();
        for (auto& r : earlySmear[c])
            r.clear();
        earlyLp[c] = 0;
        presence[c].reset();
        for (auto& reflection : headTaps[(size_t) c])
            for (auto& t : reflection)
                t.x1 = t.y1 = t.lp = 0;
    }
    lx.fill(0); ly.fill(0); hx.fill(0); hy.fill(0);
}

void Engine::setType(Type t)
{
    type = t;
    const TypeShape& s = shapeOf(t);
    Lcg rnd { 4021u + 97u * (uint32_t) t };
    // Lengths spread evenly on a log scale, each moved a little at random so that no two share a period
    for (int i = 0; i < kLines; ++i)
    {
        const double u = (i + 0.7 * (rnd.next() - 0.5)) / (kLines - 1);
        baseLen[(size_t) i] = s.lineMinMs * 0.001 * std::pow(s.lineSpread, std::clamp(u, 0.0, 1.03)) * fs;
    }
    // Neighbouring lines would otherwise meet in the same butterfly
    for (int i = kLines - 1; i > 0; --i)
        std::swap(baseLen[(size_t) i], baseLen[(size_t) (rnd.next() * (i + 1))]);
    for (int k = 0; k < kSteps; ++k)
    {
        auto& len = diffLen[(size_t) k];
        for (int i = 0; i < kDiff; ++i)
            len[(size_t) i] = s.stepMs[k] * 0.001 * fs * (i + rnd.next()) / kDiff;
        for (int i = kDiff - 1; i > 0; --i)
            std::swap(len[(size_t) i], len[(size_t) (rnd.next() * (i + 1))]);
    }

    // Early reflections: left and right input stand in front to either side, the two ears are apart like a
    // pair of microphones. Times count from the direct sound, which is not part of the reverb.
    loopKey[0] = -1;
    if (s.earlyShare == 0.0f || t == Type::room)
        return; // none, or Room's own (placeHeadTaps)
    const double W = s.room[0], D = s.room[1], H = s.room[2];
    for (int in = 0; in < 2; ++in)
        for (int ear = 0; ear < 2; ++ear)
        {
            const double sx = W * (in == 0 ? 0.27 : 0.71), sy = D * 0.74, sz = H * 0.41;
            const double ex = W * 0.48 + (ear == 0 ? -0.045 : 0.045) * W, ey = D * 0.31, ez = H * 0.47;
            const double direct = std::sqrt((sx - ex) * (sx - ex) + (sy - ey) * (sy - ey) + (sz - ez) * (sz - ez));
            std::array<Tap, 32> all {}; // this runs in the audio thread: no memory is asked for
            size_t found = 0;
            for (int nx = -2; nx <= 2; ++nx)
                for (int ny = -2; ny <= 2; ++ny)
                    for (int nz = -1; nz <= 1; ++nz)
                    {
                        const int order = std::abs(nx) + std::abs(ny) + std::abs(nz);
                        if (order == 0 || order > 2)
                            continue;
                        auto image = [](double pos, double len, int k) { return (k & 1) ? (k + 1) * len - pos : k * len + pos; };
                        const double dx = image(sx, W, nx) - ex, dy = image(sy, D, ny) - ey, dz = image(sz, H, nz) - ez;
                        const double dist = std::sqrt(dx * dx + dy * dy + dz * dz);
                        all[found++] = { (float) ((dist - direct) / 343.0 * 1000.0), (float) (std::pow(0.8, order) * direct / dist) };
                    }
            std::sort(all.begin(), all.begin() + (std::ptrdiff_t) found, [](const Tap& a, const Tap& b) { return a.ms < b.ms; });
            double energy = 0;
            for (int i = 0; i < kTaps; ++i)
                energy += all[(size_t) i].gain * all[(size_t) i].gain;
            for (int i = 0; i < kTaps; ++i)
                taps[(size_t) in][(size_t) ear][(size_t) i] =
                    { all[(size_t) i].ms, (float) (all[(size_t) i].gain * std::sqrt(s.earlyShare / (2.0 * energy))) };
        }
}

void Engine::setLoop()
{
    const Rates r = ratesOf(cur);
    const double key[8] = { r.mid, r.low, r.high, r.lowHz, r.highHz, scale, (double) freezeAmount, (double) (int) type };
    if (std::equal(key, key + 8, loopKey))
        return;
    std::copy(key, key + 8, loopKey);

    const double k2 = 2.0 * fs, live = 1.0 - freezeAmount;
    const double wl = prewarp(r.lowHz, fs), wh = prewarp(r.highHz, fs);
    double meanG2 = 0;
    for (size_t i = 0; i < kLines; ++i)
    {
        const double len = baseLen[i] * scale / fs;
        const double mid = std::pow(10.0, -live * len * r.mid / 20.0);
        // Low shelf (s + w r) / (s + w / r), r = sqrt(gain)
        const double rl = std::pow(10.0, std::clamp(live * len * (r.mid - r.low), -80.0, 80.0) / 40.0);
        const double zl = wl * rl, pl = wl / rl, dl = k2 + pl;
        lb0[i] = (float) (mid * (k2 + zl) / dl);
        lb1[i] = (float) (mid * (zl - k2) / dl);
        la1[i] = (float) ((pl - k2) / dl);
        // High shelf (1 + s r / w) / (1 + s / (w r))
        const double rh = std::pow(10.0, std::clamp(live * len * (r.mid - r.high), -80.0, 80.0) / 40.0);
        const double nz = k2 * rh / wh, np = k2 / (wh * rh), dh = 1.0 + np;
        hb0[i] = (float) ((1.0 + nz) / dh);
        hb1[i] = (float) ((1.0 - nz) / dh);
        ha1[i] = (float) ((1.0 - np) / dh);
        // The level is worked out as if nothing were frozen, so that Freeze does not touch it
        const double at1k = -len * r.mid + shelfDb(len * (r.mid - r.low), 1000.0, r.lowHz, false) + shelfDb(len * (r.mid - r.high), 1000.0, r.highHz, true);
        meanG2 += std::pow(10.0, at1k / 10.0) / kLines;
    }
    // The reverb of a steady sound is as loud as the sound itself, whatever the decay time: energy of all
    // the trips is 1 / (1 - g^2), measured at 1 kHz.
    const TypeShape& s = shapeOf(type);
    const double trips = meanG2 / std::max(1e-6, 1.0 - meanG2) + s.direct * s.direct;
    lateTarget = std::sqrt((1.0 - s.earlyShare) / (2.0 * trips));
}

// Room's reflections for the size as it is now
void Engine::placeHeadTaps(bool jump)
{
    if (type != Type::room)
    {
        lateFrom = lateDelay = 0;
        headScale = -1.0;
        return;
    }
    const bool still = scale == headScale && ! jump;
    headScale = scale;
    lateFrom = lateDelay;
    for (auto& input : headTaps)
        for (auto& reflection : input)
            for (auto& t : reflection)
            {
                t.delayFrom = t.delay;
                t.gainFrom = t.gain;
            }
    if (still)
        return;
    const auto room = space::Room::fromSize(kRoomMetres * scale);
    const double base = std::ceil(0.001 * fs); // the nearer ear hears a sound before the middle of the head does
    double after = 0;
    for (int in = 0; in < 2; ++in)
    {
        std::array<space::TapTarget, space::kNumTaps> found;
        after += 0.5 * space::computeTaps(room, in == 0 ? -kRoomSourceDeg : kRoomSourceDeg, kRoomSourceMetres, kRoomHead,
                                          kRoomAbsorption, fs, base, 1.0, found);
        double sum = 0;
        for (size_t i = 1; i < found.size(); ++i)
            sum += 0.5 * (found[i].gain[0] * found[i].gain[0] + found[i].gain[1] * found[i].gain[1]);
        const double norm = std::sqrt(shapeOf(type).earlyShare / (2.0 * sum));
        for (size_t i = 0; i < kHeadTaps; ++i)
            for (size_t e = 0; e < 2; ++e)
            {
                HeadTap& t = headTaps[(size_t) in][i][e];
                t.delay = found[i + 1].delay[e];
                t.gain = (float) (norm * found[i + 1].gain[e]);
                t.lpA = space::onePoleCoeff(found[i + 1].lowpassHz, fs);
                t.shelf = space::ShelfCoeffs::make(found[i + 1].alpha[e], fs);
                if (jump)
                {
                    t.delayFrom = t.delay;
                    t.gainFrom = t.gain;
                }
            }
    }
    // The tail follows the reflections instead of covering them
    lateDelay = std::round(after * fs);
    if (jump)
        lateFrom = lateDelay;
}

void Engine::addHeadTaps(int input, int ear, float* out, int n)
{
    float x[kChunk], scratch[kSpan];
    for (auto& reflection : headTaps[(size_t) input])
    {
        HeadTap& t = reflection[(size_t) ear];
        const Ring& ring = early[input];
        if (t.delay != t.delayFrom)
            ring.read(t.delayFrom, t.delay, n, x);
        else
        {
            const int whole = (int) t.delay;
            const float f = (float) (t.delay - whole), a = f - 1.0f, b = f - 2.0f, c = f + 1.0f;
            const float k3 = -f * a * b / 6.0f, k2 = c * a * b * 0.5f, k1 = -c * f * b * 0.5f, k0 = c * f * a / 6.0f;
            const float* y = ring.span(whole + 2, n + 3, n, scratch);
            for (int s = 0; s < n; ++s)
                x[s] = k3 * y[s + 3] + k2 * y[s + 2] + k1 * y[s + 1] + k0 * y[s];
        }
        const float dg = (t.gain - t.gainFrom) / (float) n;
        for (int s = 0; s < n; ++s)
        {
            const float y = t.shelf.b0 * x[s] + t.shelf.b1 * t.x1 - t.shelf.a1 * t.y1;
            t.x1 = x[s];
            t.y1 = y;
            t.lp = y + t.lpA * (t.lp - y);
            out[s] += t.lp * (t.gainFrom + (float) (s + 1) * dg);
        }
    }
}

// Moves the diffuser's delays towards whole numbers of samples, where reading loses nothing
void Engine::placeDiffuser(double k)
{
    const double wanted = sizeScale(target.size);
    for (size_t step = 0; step < kSteps; ++step)
        for (size_t i = 0; i < kDiff; ++i)
        {
            const double len = std::floor(diffLen[step][i] * wanted);
            double& c = diffCur[step][i];
            c = std::abs(len - c) < 1e-3 ? len : c + k * (len - c);
        }
}

void Engine::glide(int n)
{
    if (snap)
    {
        cur = target;
        setType(target.type);
        scale = sizeScale(cur.size);
        scalePrev = scale;
        placeDiffuser(1.0);
        preFrom = preTo = std::round(std::clamp(cur.preDelay, 0.0, kMaxPre) * fs);
        freezeAmount = cur.freeze ? 1.0f : 0.0f;
    }
    const double k = snap ? 1.0 : 1.0 - std::exp(-n / (kGlide * fs));
    auto lin = [k](double& c, double t) { c = std::abs(t - c) < 1e-6 ? t : c + k * (t - c); };
    auto log = [this, k](double& c, double t) { c = snap || std::abs(t / c - 1.0) < 1e-5 ? t : c * std::pow(t / c, k); };
    log(cur.decay, std::clamp(target.decay, 0.05, 60.0));
    log(cur.lowRatio, std::clamp(target.lowRatio, 0.1, 4.0));
    log(cur.highRatio, std::clamp(target.highRatio, 0.05, 2.0));
    log(cur.lowHz, std::clamp(target.lowHz, 20.0, 20000.0));
    log(cur.highHz, std::clamp(target.highHz, 20.0, 20000.0));
    log(cur.rangeLowHz, std::clamp(target.rangeLowHz, 5.0, 20000.0));
    log(cur.rangeHighHz, std::clamp(target.rangeHighHz, 20.0, 20000.0));
    lin(cur.diffusion, std::clamp(target.diffusion, 0.0, 1.0));
    lin(cur.modulation, std::clamp(target.modulation, 0.0, 1.0));
    lin(cur.width, std::clamp(target.width, 0.0, 1.5));
    lin(cur.ducking, std::clamp(target.ducking, 0.0, 1.0));
    lin(cur.mix, std::clamp(target.mix, 0.0, 1.0));

    // Type: down in 20 ms, move everything, up again
    const bool held = target.freeze && ! snap; // a held sound keeps its place: type and size wait until it is let go
    if (target.type != type && ! held)
    {
        typeFade = std::max(0.0f, typeFade - (float) (n / (0.02 * fs)));
        if (typeFade == 0.0f)
        {
            // The old echoes would jump to other places in time: start from silence instead
            setType(target.type);
            clearNetwork();
            scale = scalePrev = sizeScale(target.size);
            placeDiffuser(1.0);
        }
    }
    else
        typeFade = std::min(1.0f, typeFade + (float) (n / (0.02 * fs)));
    cur.type = type;

    const double wanted = sizeScale(target.size), ks = 1.0 - std::exp(-n / (kSizeGlide * fs));
    if (! held)
    {
        scale = std::abs(wanted - scale) < 1e-6 ? wanted : scale + ks * (wanted - scale);
        if (! snap && target.type == type)
            placeDiffuser(ks);
    }

    const float fr = (float) (n / (0.05 * fs));
    freezeAmount = std::clamp(freezeAmount + (target.freeze ? fr : -fr), 0.0f, 1.0f);

    const double p = std::round(std::clamp(target.preDelay, 0.0, kMaxPre) * fs);
    if (preFade >= 1.0f && std::abs(p - preTo) > 0.5)
    {
        preFrom = preTo;
        preTo = p;
        preFade = 0.0f;
    }

    if (cur.rangeLowHz != lowCutSet)
        lowCut.set(lowCutSet = cur.rangeLowHz, fs, true);
    if (cur.rangeHighHz != highCutSet)
        highCut.set(highCutSet = cur.rangeHighHz, fs, false);
    setLoop();
    // Held: the level stays as it was, whatever Decay is set to meanwhile; then it glides to the new one
    if (snap || typeFade == 0.0f)
        lateGain = (float) lateTarget;
    else if (freezeAmount < 1.0f)
        lateGain += (float) k * ((float) lateTarget - lateGain);
}

void Engine::process(float* left, float* right, int n)
{
    if (lineData.empty())
        return; // not prepared yet
    while (n > 0)
    {
        const int m = std::min(n, kChunk);
        chunk(left, right, m);
        left += m;
        right += m;
        n -= m;
    }
}

void Engine::chunk(float* left, float* right, int n)
{
    const bool first = snap;
    scalePrev = scale;
    const auto diffFrom = diffCur;
    const Type typeBefore = type;
    glide(n);
    const bool moved = first || type != typeBefore; // delays jumped while nothing was heard
    placeHeadTaps(moved);
    snap = false;
    const TypeShape& shape = shapeOf(type);
    const float step = 1.0f / (float) n;

    // Into the reverb
    float in[2][kChunk], wet[2][kChunk];
    const float lowTo = cur.rangeLowHz > 20.5 ? 1.0f : 0.0f, highTo = cur.rangeHighHz < 19500.0 ? 1.0f : 0.0f;
    if (first)
    {
        lowOn = lowTo;
        highOn = highTo;
    }
    const float onStep = (float) (1.0 / (0.02 * fs));
    auto toward = [onStep](float& v, float to) { v = v < to ? std::min(to, v + onStep) : std::max(to, v - onStep); };
    const float preStep = (float) (1.0 / (0.05 * fs));
    for (int s = 0; s < n; ++s)
    {
        toward(lowOn, lowTo);
        toward(highOn, highTo);
        const bool fading = preFade < 1.0f;
        for (int c = 0; c < 2; ++c)
        {
            float x = (c == 0 ? left : right)[s];
            // The filters run even while they are off, so switching one in does not start it from nothing
            const float lo = lowCut.process(c, x);
            x += lowOn * (lo - x);
            const float hi = highCut.process(c, x);
            x += highOn * (hi - x);
            pre[c].write(x);
            float y = pre[c].linear(preTo);
            if (fading)
                y = pre[c].linear(preFrom) * (1.0f - preFade) + y * preFade;
            in[c][s] = y;
        }
        if (fading)
            preFade = std::min(1.0f, preFade + preStep);
    }

    // Freeze shuts the door; after a change of type it opens again gently
    const float heard = typeFade * typeFade * (3.0f - 2.0f * typeFade); // no corners in the fade
    const float gate = (1.0f - freezeAmount) * heard;
    if (first)
        gatePrev = gate;
    for (int c = 0; c < 2; ++c)
        for (int s = 0; s < n; ++s)
            in[c][s] *= gatePrev + (float) (s + 1) * step * (gate - gatePrev);
    gatePrev = gate;

    // Early reflections
    float scratch[kSpan];
    early[0].writeChunk(in[0], n);
    early[1].writeChunk(in[1], n);
    for (int e = 0; e < 2; ++e)
    {
        float* out = wet[e];
        std::fill(out, out + n, 0.0f);
        if (shape.earlyShare == 0.0f)
            continue;
        for (int c = 0; c < 2; ++c)
        {
            if (type == Type::room)
            {
                addHeadTaps(c, e, out, n);
                continue;
            }
            for (const Tap& t : taps[(size_t) c][(size_t) e])
            {
                const double base = t.ms * 0.001 * fs, delay = base * scale;
                if (scale != scalePrev)
                {
                    early[c].read(base * scalePrev, delay, n, scratch);
                    for (int s = 0; s < n; ++s)
                        out[s] += t.gain * scratch[s];
                    continue;
                }
                const int whole = (int) delay;
                const float g1 = t.gain * (float) (delay - whole), g0 = t.gain - g1;
                const float* x = early[c].span(whole + 1, n + 1, n, scratch); // x[s + 1] is `whole` ago, x[s] one more
                for (int s = 0; s < n; ++s)
                    out[s] += g0 * x[s + 1] + g1 * x[s];
            }
        }
        const float lp = (float) std::exp(-2.0 * kPi * std::min(9000.0, 0.4 * fs) / fs);
        for (int k = 0; k < 2; ++k)
        {
            auto& r = earlySmear[e][k];
            const int len = (int) (kSmearMs[e][k] * 0.001 * fs) - 1;
            for (int s = 0; s < n; ++s)
            {
                const float d = r.at(len), into = out[s] + kSmearGain * d;
                out[s] = d - kSmearGain * into;
                r.write(into);
            }
        }
        if (type != Type::room) // Room's walls have dulled each reflection already
            for (int s = 0; s < n; ++s)
                out[s] = earlyLp[e] = out[s] + lp * (earlyLp[e] - out[s]);
    }
    if (type == Type::room)
        for (int c = 0; c < 2; ++c)
        {
            if (lateFrom != lateDelay)
                early[c].read(lateFrom, lateDelay, n, in[c]);
            else
            {
                const float* x = early[c].span((int) lateDelay, n, n, scratch);
                std::copy(x, x + n, in[c]);
            }
        }

    // Diffuser: at each step every channel waits its own time, then a butterfly mixes them. Diffusion turns the
    // butterflies from "leave as is" (0) to an even mix (1); any angle keeps the energy.
    const double angle = cur.diffusion * kPi / 4.0;
    const float ca = (float) std::cos(angle), sa = (float) std::sin(angle);
    alignas(32) float d[kDiff][kChunk];
    for (int i = 0; i < kDiff; ++i)
        for (int s = 0; s < n; ++s)
            d[i][s] = in[i & 1][s] * 0.35355339f;
    for (int k = 0; k < kSteps; ++k)
    {
        for (int i = 0; i < kDiff; ++i)
        {
            auto& ring = diff[(size_t) k][(size_t) i];
            ring.writeChunk(d[i], n);
            const double to = diffCur[(size_t) k][(size_t) i], from = moved ? to : diffFrom[(size_t) k][(size_t) i];
            if (from != to)
                ring.read(from, to, n, d[i]);
            else
            {
                const float* x = ring.span((int) to, n, n, scratch);
                std::copy(x, x + n, d[i]);
            }
        }
        for (int len = 1; len < kDiff; len <<= 1)
            for (int i = 0; i < kDiff; i += len << 1)
                for (int j = i; j < i + len; ++j)
                {
                    float* p = d[j];
                    float* q = d[j + len];
                    for (int s = 0; s < n; ++s)
                    {
                        const float a = p[s], b = q[s];
                        p[s] = ca * a + sa * b;
                        q[s] = sa * a - ca * b;
                    }
                }
    }

    // Lines. Each is longer than a chunk, so a whole chunk is read before any of it is written.
    alignas(32) float v[kChunk][kLines];
    const int size = lineMask + 1;
    const double depth = cur.modulation * cur.modulation * kMaxModSeconds * fs * (1.0 - freezeAmount);
    for (int i = 0; i < kLines; ++i)
    {
        const size_t u = (size_t) i;
        const double rate = shape.modRate * (0.6 + 0.8 * i / (kLines - 1));
        phaseA[u] += rate * n / fs;
        phaseB[u] += rate * 0.377 * n / fs;
        phaseA[u] -= std::floor(phaseA[u]);
        phaseB[u] -= std::floor(phaseB[u]);
        const double drift = 0.6 * std::sin(2 * kPi * phaseA[u]) + 0.4 * std::sin(2 * kPi * phaseB[u]);
        double len = baseLen[u] * scale + depth * drift;
        // Frozen: whole samples, where reading loses nothing
        len += freezeAmount * (std::round(baseLen[u] * scale) - len);
        len = std::max(len, kChunk + 4.0);
        if (moved)
            readFrom[u] = len;
        const double from = readFrom[u], inc = (len - from) * step;
        readFrom[u] = len;
        const float* line = lineData.data() + (size_t) i * (size_t) size;
        for (int s = 0; s < n; ++s)
        {
            const double pos = from + inc * (s + 1);
            const int whole = (int) pos;
            const float t = (float) (pos - whole);
            const int p = linePos + s + 1 - whole;
            const float ym1 = line[(p + 1) & lineMask], y0 = line[p & lineMask], y1 = line[(p - 1) & lineMask],
                        y2 = line[(p - 2) & lineMask];
            const float tm1 = t - 1.0f, tm2 = t - 2.0f, tp1 = t + 1.0f;
            v[s][i] = -t * tm1 * tm2 * (1.0f / 6.0f) * ym1 + tp1 * tm1 * tm2 * 0.5f * y0 - tp1 * t * tm2 * 0.5f * y1
                      + tp1 * t * tm1 * (1.0f / 6.0f) * y2;
        }
        if (lineValid <= lineMask) // nothing older than the last clearing
            for (int s = 0; s < n; ++s)
                if (from + inc * (s + 1) + 2.0 > lineValid + s)
                    v[s][i] = 0.0f;
    }

    // Slowly turning pairs of lines into each other keeps single tones from standing out in long tails
    std::array<float, kLines / 2> cFrom = rotCos, sFrom = rotSin;
    for (int i = 0; i < kLines / 2; ++i)
    {
        const size_t u = (size_t) i;
        phaseR[u] += (0.11 + 0.023 * i) * n / fs;
        phaseR[u] -= std::floor(phaseR[u]);
        const double a = 0.8 * std::sin(2 * kPi * phaseR[u]);
        rotCos[u] = (float) std::cos(a);
        rotSin[u] = (float) std::sin(a);
    }
    if (first)
    {
        cFrom = rotCos;
        sFrom = rotSin;
        lateGainPrev = lateGain;
    }

    // Losses of the trip, then what the ears hear
    alignas(32) float w[kLines][kChunk];
    for (int s = 0; s < n; ++s)
    {
        float* x = v[s];
        for (int i = 0; i < kLines; ++i)
        {
            const size_t u = (size_t) i;
            const float a = lb0[u] * x[i] + lb1[u] * lx[u] - la1[u] * ly[u];
            lx[u] = x[i];
            ly[u] = a;
            const float b = hb0[u] * a + hb1[u] * hx[u] - ha1[u] * hy[u];
            hx[u] = a;
            hy[u] = b;
            x[i] = b;
        }
        for (int i = 0; i < kLines; ++i)
            w[i][s] = x[i];
    }
    float out[2][kChunk] {};
    for (int i = 0; i < kLines; ++i)
        for (int s = 0; s < n; ++s)
        {
            out[0][s] += kEarL[i] * w[i][s];
            out[1][s] += kEarR[i] * w[i][s];
        }
    for (int i = 0; i < kDiff; ++i)
        for (int s = 0; s < n; ++s)
        {
            out[0][s] += shape.direct * kEarL[i] * d[i][s];
            out[1][s] += shape.direct * kEarR[i] * d[i][s];
        }
    for (int c = 0; c < 2; ++c)
        for (int s = 0; s < n; ++s)
            wet[c][s] += (lateGainPrev + (float) (s + 1) * step * (lateGain - lateGainPrev)) * out[c][s];
    lateGainPrev = lateGain;

    // Mix the lines and send them round again together with what comes in
    for (int i = 0; i < kLines / 2; ++i)
    {
        const size_t u = (size_t) i;
        float* p = w[i];
        float* q = w[i + kLines / 2];
        const float dc = (rotCos[u] - cFrom[u]) * step, ds = (rotSin[u] - sFrom[u]) * step;
        for (int s = 0; s < n; ++s)
        {
            const float c = cFrom[u] + (float) (s + 1) * dc, e = sFrom[u] + (float) (s + 1) * ds;
            const float a = p[s], b = q[s];
            p[s] = c * a - e * b;
            q[s] = e * a + c * b;
        }
    }
    for (int len = 1; len < kLines; len <<= 1)
        for (int i = 0; i < kLines; i += len << 1)
            for (int j = i; j < i + len; ++j)
            {
                float* p = w[j];
                float* q = w[j + len];
                for (int s = 0; s < n; ++s)
                {
                    const float a = p[s], b = q[s];
                    p[s] = a + b;
                    q[s] = a - b;
                }
            }
    constexpr float norm = 0.17677669f; // 1 / sqrt(32), rounded down: a held sound must never grow
    for (int i = 0; i < kLines; ++i)
    {
        const float* x = d[i & (kDiff - 1)];
        const float gain = 0.70710678f * ((i & kDiff) && (i & 1) ? -1.0f : 1.0f);
        for (int s = 0; s < n; ++s)
            w[i][s] = w[i][s] * norm + gain * x[s];
        float* line = lineData.data() + (size_t) i * (size_t) size;
        const int at = (linePos + 1) & lineMask, before = std::min(n, size - at);
        std::copy(w[i], w[i] + before, line + at);
        std::copy(w[i] + before, w[i] + n, line);
    }
    if (type == Type::room)
        for (int c = 0; c < 2; ++c)
            for (int s = 0; s < n; ++s)
                wet[c][s] = presence[c].process(wet[c][s]);
    linePos = (linePos + n) & lineMask;
    lineValid = std::min(lineValid + n, lineMask + 1);

    // Out: width, ducking, mix
    const float dry = cur.mix >= 1.0 ? 0.0f : (float) std::cos(cur.mix * kPi / 2.0);
    const float wetG = (float) std::sin(cur.mix * kPi / 2.0) * heard;
    const float width = (float) cur.width;
    if (first)
    {
        dryPrev = dry;
        wetPrev = wetG;
        widthPrev = width;
    }
    const float attack = (float) std::exp(-1.0 / (0.005 * fs)), release = (float) std::exp(-1.0 / (0.12 * fs));
    const float smooth = (float) std::exp(-1.0 / (0.01 * fs));
    // How much of what is heard is the input: 1 while it plays into silence, 0 when only the tail is left.
    // A ratio, so the same setting works at any level.
    const float share = envIn / (envIn + envWet + 1e-6f);
    duckDb = (float) cur.ducking * -24.0f * std::min(1.0f, 1.5f * share);
    const float duckTo = std::pow(10.0f, duckDb / 20.0f);
    for (int s = 0; s < n; ++s)
    {
        const float g = (float) (s + 1) * step;
        const float a = std::max(std::abs(left[s]), std::abs(right[s])), b = std::max(std::abs(wet[0][s]), std::abs(wet[1][s]));
        envIn = a + (a > envIn ? attack : release) * (envIn - a);
        envWet = b + (b > envWet ? attack : release) * (envWet - b);
        duckGain = duckTo + smooth * (duckGain - duckTo);
        const float wg = (wetPrev + g * (wetG - wetPrev)) * duckGain, dr = dryPrev + g * (dry - dryPrev);
        const float mid = 0.5f * (wet[0][s] + wet[1][s]);
        const float side = 0.5f * (wet[0][s] - wet[1][s]) * (widthPrev + g * (width - widthPrev));
        left[s] = dr * left[s] + wg * (mid + side);
        right[s] = dr * right[s] + wg * (mid - side);
    }
    dryPrev = dry;
    wetPrev = wetG;
    widthPrev = width;
}

} // namespace reverb
