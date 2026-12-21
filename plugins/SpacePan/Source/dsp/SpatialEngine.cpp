#include "SpatialEngine.h"

namespace space {

namespace {

constexpr double kMaxReflectionSeconds = 0.75;
constexpr double kParamGlideSeconds = 0.03;
// A reflection moves to a new delay by a crossfade of this length (no pitch bend)
constexpr double kReflectionFadeSeconds = 0.02;
// Smaller delay changes than this (in samples) wait for the next crossfade
constexpr double kReflectionMoveSamples = 0.25;
// After a crossfade the reflections hold their delays this long. Fading again at once would walk the
// phase as steadily as a gliding delay and bend the pitch the same way; holding keeps the pitch exact
// between the short fades. All reflections of a source fade together, so the holds line up.
constexpr double kReflectionHoldSeconds = 0.06;
constexpr double kReverbHighPassHz = 100.0;
// Walls absorb high frequencies: 6 dB/oct roll-off from these frequencies
// for reflections off one wall and off two walls.
constexpr double kWallCutoffHz[2] = { 8000.0, 6000.0 };
// A source outside the room is heard through the wall: quieter and duller. The loss grows from
// nothing at the wall to its full amount this far outside, so a source crossing the wall glides.
constexpr double kWallFadeMeters = 0.5;
constexpr double kWallLossDb = -9.0;
constexpr double kWallOpenHz = 20000.0;    // the wall's roll-off as the source reaches it
constexpr double kWallClosedHz = 2500.0;   // and at the full loss
// Short allpass chains that blur the early reflections the way real, slightly
// uneven walls do, so sharp attacks do not come back as distinct copies.
// Different lengths per ear keep the two sides apart.
constexpr double kEarlyDiffuserMs[2][3] = { { 1.13, 1.87, 2.71 }, { 1.29, 2.03, 2.93 } };
constexpr float kEarlyDiffuserGain = 0.5f;
constexpr double kStereoEnvSeconds = 0.3;
constexpr double kStereoGlideSeconds = 0.2;
// Bell EQ on the room sound only, for the 2-3 kHz range that tends to pile up.
constexpr double kPresenceHz = 2500.0;
constexpr double kPresenceQ = 1.0;

// Air absorption is negligible close to the listener; further away the
// highs roll off gradually.
double airCutoffHz(double r)
{
    if (r <= 2.0)
        return 1e9;
    return 22000.0 / (1.0 + (r - 2.0) / 15.0);
}

double distanceGain(double r) { return 1.0 / std::max(r, 1.0); }

// highItdShare: how much of the time difference the band above the ITD
// crossover gets (direct sound only). 1 = all frequencies, 0 = none.
void fillHeadTap(TapTarget& tap, double lateralDeg, double depth, double sampleRate,
                 double delaySamples, double gain, double lowpassHz, double highItdShare = 1.0)
{
    const HeadPose pose = headPose(lateralDeg, depth);
    for (int e = 0; e < 2; ++e)
    {
        const double itd = pose.ear[e].delaySeconds * sampleRate;
        tap.delay[e] = delaySamples + itd;
        tap.delayHigh[e] = delaySamples + highItdShare * itd;
        tap.gain[e] = (float) (gain * pose.ear[e].gain);
        tap.alpha[e] = pose.ear[e].alpha;
    }
    tap.lowpassHz = lowpassHz;
}

} // namespace

Room Room::fromSize(double size, double earX, double earY)
{
    Room r;
    r.width = size;
    r.length = size * 1.3;
    r.height = std::clamp(size * 0.35, 2.5, 12.0);
    // Centred left to right, so the room answers a source on the left as it does one on the right
    // (the side walls' echoes reach the two ears, not one); nearer the back wall than the front.
    r.refX = r.width * kDefaultEarX;
    r.refY = r.length * kDefaultEarY;
    r.listenerX = r.width * std::clamp(earX, kMinEar, kMaxEar);
    r.listenerY = r.length * std::clamp(earY, kMinEar, kMaxEar);
    r.listenerZ = std::min(1.6, r.height * 0.5);
    return r;
}

double Room::rt60(double absorption, double decay) const
{
    const double sabine = 0.161 * volume() / (surface() * std::max(0.01, absorption));
    return std::clamp(sabine * decay, 0.1, 20.0);
}

WallLoss wallLoss(const Room& room, double lateralDeg, double distance)
{
    const double phi = lateralDeg * kPi / 180.0;
    const double x = room.listenerX + distance * std::sin(phi), y = room.listenerY + distance * std::cos(phi);
    const double outside = std::hypot(x - std::clamp(x, 0.0, room.width), y - std::clamp(y, 0.0, room.length));
    const double amount = std::clamp(outside / kWallFadeMeters, 0.0, 1.0);
    if (amount <= 0.0)
        return {};
    return { dbToGain(kWallLossDb * amount),
             std::exp(std::log(kWallOpenHz) + amount * (std::log(kWallClosedHz) - std::log(kWallOpenHz))) };
}

double computeTaps(const Room& room, double lateralDeg, double distance, double depth,
                   double absorption, double sampleRate, double baseDelay, double highItdShare,
                   std::array<TapTarget, kNumTaps>& taps)
{
    const double phi = lateralDeg * kPi / 180.0;
    const WallLoss wall = wallLoss(room, lateralDeg, distance);

    // Direct sound, with the near-field level difference between the ears.
    {
        const double sx = distance * std::sin(phi), sy = distance * std::cos(phi);
        fillHeadTap(taps[0], lateralDeg, depth, sampleRate, baseDelay, wall.gain * distanceGain(distance),
                    std::min(airCutoffHz(distance), wall.lowpassHz), highItdShare);
        for (int e = 0; e < 2; ++e)
        {
            const double ex = (e == 0 ? -kHeadRadius : kHeadRadius);
            const double rEar = std::hypot(sx - ex, sy);
            taps[0].gain[e] *= (float) std::pow(distance / rEar, depth);
        }
    }

    // Source inside the room, at the same height as the listener's ears. A source outside enters the
    // room at the nearest point just inside the wall: its reflections start there, after the extra
    // way from the source to that point.
    const double m = 0.1;
    const double sx = room.listenerX + distance * std::sin(phi), sy = room.listenerY + distance * std::cos(phi);
    const double src[3] = {
        std::clamp(sx, m, room.width - m),
        std::clamp(sy, m, room.length - m),
        room.listenerZ,
    };
    const double entry = std::hypot(sx - src[0], sy - src[1]);
    const double dims[3] = { room.width, room.length, room.height };
    const double lis[3] = { room.listenerX, room.listenerY, room.listenerZ };

    // Image coordinates per axis with their reflection count, up to order 2.
    double img[3][5];
    int ord[3][5];
    for (int a = 0; a < 3; ++a)
    {
        const double s = src[a], L = dims[a];
        const double c[5] = { s, -s, 2 * L - s, 2 * L + s, -2 * L + s };
        const int o[5] = { 0, 1, 1, 2, 2 };
        for (int i = 0; i < 5; ++i)
        {
            img[a][i] = c[i];
            ord[a][i] = o[i];
        }
    }

    const double reflect = std::sqrt(std::max(0.0, 1.0 - absorption));
    int t = 1;
    double secondOrderSum = 0.0;
    int secondOrderCount = 0;
    for (int ix = 0; ix < 5; ++ix)
        for (int iy = 0; iy < 5; ++iy)
            for (int iz = 0; iz < 5; ++iz)
            {
                const int order = ord[0][ix] + ord[1][iy] + ord[2][iz];
                if (order < 1 || order > 2)
                    continue;
                const double dx = img[0][ix] - lis[0];
                const double dy = img[1][iy] - lis[1];
                const double dz = img[2][iz] - lis[2];
                const double toImage = std::sqrt(dx * dx + dy * dy + dz * dz);
                const double r = toImage + entry;
                const double lateral = std::asin(std::clamp(dx / toImage, -1.0, 1.0)) * 180.0 / kPi;
                const double extra = std::max(0.0, (r - distance) / kSpeedOfSound);
                const double gain = wall.gain * std::pow(reflect, order) * distanceGain(r);
                const double lp = std::min({ airCutoffHz(r), wall.lowpassHz,
                                             order == 1 ? kWallCutoffHz[0] : kWallCutoffHz[1] });
                fillHeadTap(taps[(size_t) t], lateral, depth, sampleRate,
                            baseDelay + extra * sampleRate, gain, lp);
                ++t;
                if (order == 2)
                {
                    secondOrderSum += extra;
                    ++secondOrderCount;
                }
            }
    return secondOrderSum / std::max(1, secondOrderCount);
}

// ---------------------------------------------------------------------------

void SourceRenderer::prepare(double sampleRate, int maxDelaySamples, int extraDelaySamples)
{
    fs = sampleRate;
    fadeLen = std::max(1, (int) std::lround(kReflectionFadeSeconds * fs));
    holdLen = (int) std::lround(kReflectionHoldSeconds * fs);
    line.prepare(maxDelaySamples + extraDelaySamples);
    // The direct sound only needs the head delays (and the Doppler delay).
    const int directMax = (int) std::ceil(4.0 * kHeadRadius / kSpeedOfSound * fs) + 16 + extraDelaySamples;
    lowLine.prepare(directMax);
    highLine.prepare(directMax);
    split.setup(crossoverHz, fs);
    reset();
}

void SourceRenderer::reset()
{
    line.reset();
    lowLine.reset();
    highLine.reset();
    split.reset();
    shared = sharedStep = sharedFrom = sharedTo = 0;
    sharedFadePos = -1;
    sharedPending = false;
    for (auto& tap : taps)
        for (auto& e : tap.ear)
            e = Ear {};
    snap = true;
}

void SourceRenderer::setCrossover(double hz)
{
    hz = std::clamp(hz, 100.0, 0.4 * fs);
    if (std::abs(hz - crossoverHz) < 0.001 * crossoverHz)
        return;
    // New coefficients only; the filter state carries on, so a gliding
    // crossover stays click-free.
    crossoverHz = hz;
    split.setup(hz, fs);
}

void SourceRenderer::setTargets(const std::array<TapTarget, kNumTaps>& targets, int n)
{
    for (int t = 0; t < kNumTaps; ++t)
    {
        const TapTarget& tt = targets[(size_t) t];
        const float lpA = onePoleCoeff(tt.lowpassHz, fs);
        for (int e = 0; e < 2; ++e)
        {
            Ear& ear = taps[(size_t) t].ear[e];
            if (snap)
            {
                ear.delay = tt.delay[e];
                ear.delayHigh = tt.delayHigh[e];
                ear.gain = tt.gain[e];
                ear.delayStep = 0;
                ear.delayHighStep = 0;
                ear.gainStep = 0;
            }
            else
            {
                ear.gainStep = (tt.gain[e] - ear.gain) / (float) n;
                if (t == 0)
                {
                    ear.delayStep = (tt.delay[e] - ear.delay) / n;
                    ear.delayHighStep = (tt.delayHigh[e] - ear.delayHigh) / n;
                }
                else
                {
                    ear.delayTo = tt.delay[e];   // taken up by the next crossfade
                    if (std::abs(ear.delayTo - ear.delay) > kReflectionMoveSamples)
                        reflectionsMoved = true;
                }
            }
            ear.shelf = ShelfCoeffs::make(tt.alpha[e], fs);
            ear.lpA = lpA;
        }
    }
    if (snap)
    {
        for (int t = 1; t < kNumTaps; ++t)
            for (auto& ear : taps[(size_t) t].ear)
                ear.delayTo = ear.fadeTo = ear.delay;
        fadePos = -1;
        holdLeft = 0;
        reflectionsMoved = false;
    }
    snap = false;
}

void SourceRenderer::jumpSharedDelay(double samples)
{
    shared = sharedTo = samples;
    sharedStep = 0;
    sharedFadePos = -1;
    sharedPending = false;
}

void SourceRenderer::setSharedDelay(double samples, int n, bool glide)
{
    if (sharedFadePos >= 0)
    {
        // A crossfade is running. A glide waits for the next block; a switch (Doppler on or off again within
        // the fade) is kept and crossfaded to as soon as this one ends, or it would be lost.
        if (!glide)
        {
            sharedPending = true;
            sharedPendingTo = samples;
        }
        return;
    }
    if (glide)
    {
        sharedStep = (samples - shared) / std::max(1, n);
    }
    else if (samples != shared)
    {
        sharedFrom = shared;
        sharedTo = samples;
        sharedStep = 0;
        sharedFadePos = 0;
    }
}

void SourceRenderer::process(const float* in, float inGain, float* directL, float* directR,
                             float* earlyL, float* earlyR, int n)
{
    for (int s = 0; s < n; ++s)
    {
        const float x0 = in[s] * inGain;
        line.write(x0);
        float lo, hi;
        split.process(x0, lo, hi);
        lowLine.write(lo);
        highLine.write(hi);
        if (fadePos < 0 && holdLeft <= 0 && reflectionsMoved)
        {
            fadePos = 0;
            reflectionsMoved = false;
            for (int t = 1; t < kNumTaps; ++t)
                for (auto& ear : taps[(size_t) t].ear)
                    ear.fadeTo = ear.delayTo;
        }
        const float w = fadePos < 0 ? 0.0f : (float) fadePos / (float) fadeLen;
        // Reads at a tap's own delay plus the shared (Doppler) delay
        const float sw = sharedFadePos < 0 ? 0.0f : (float) sharedFadePos / (float) fadeLen;
        auto read = [&](const DelayLine& d, double delay) {
            if (sharedFadePos < 0)
                return d.readCubic(shared + delay);
            const float a = d.readCubic(sharedFrom + delay), b = d.readCubic(sharedTo + delay);
            return a + sw * (b - a);
        };
        for (int t = 0; t < kNumTaps; ++t)
        {
            float* outs[2] = { t == 0 ? directL : earlyL, t == 0 ? directR : earlyR };
            for (int e = 0; e < 2; ++e)
            {
                Ear& ear = taps[(size_t) t].ear[e];
                float x;
                if (t == 0)
                    x = read(lowLine, ear.delay) + read(highLine, ear.delayHigh);
                else if (fadePos < 0 || ear.fadeTo == ear.delay)
                    x = read(line, ear.delay);
                else
                {
                    const float from = read(line, ear.delay), to = read(line, ear.fadeTo);
                    x = from + w * (to - from);
                }
                ear.delayHigh += ear.delayHighStep;
                const float y = ear.shelf.b0 * x + ear.shelf.b1 * ear.x1 - ear.shelf.a1 * ear.y1;
                ear.x1 = x;
                ear.y1 = y;
                ear.lp = (1.0f - ear.lpA) * y + ear.lpA * ear.lp;
                outs[e][s] += ear.lp * ear.gain;
                ear.delay += ear.delayStep;
                ear.gain += ear.gainStep;
            }
        }
        if (fadePos >= 0 && ++fadePos >= fadeLen)
        {
            for (int t = 1; t < kNumTaps; ++t)
                for (auto& ear : taps[(size_t) t].ear)
                    ear.delay = ear.fadeTo;
            fadePos = -1;
            holdLeft = holdLen;
        }
        else if (holdLeft > 0)
            --holdLeft;
        shared += sharedStep;
        if (sharedFadePos >= 0 && ++sharedFadePos >= fadeLen)
        {
            shared = sharedTo;
            sharedFadePos = -1;
            if (sharedPending)
            {
                sharedPending = false;
                if (sharedPendingTo != shared)
                {
                    sharedFrom = shared;
                    sharedTo = sharedPendingTo;
                    sharedStep = 0;
                    sharedFadePos = 0;
                }
            }
        }
    }
}

// ---------------------------------------------------------------------------

void SpatialEngine::prepare(double sampleRate)
{
    fs = sampleRate;
    baseDelay = (int) std::ceil(kHeadRadius / kSpeedOfSound * fs) + 2;
    dopplerCentre = (int) std::ceil(kDopplerMaxAmount * kDopplerSpanMeters / kSpeedOfSound * fs);
    const int maxDelay = (int) (kMaxReflectionSeconds * fs) + baseDelay * 2 + 8;
    for (auto& r : renderer)
        r.prepare(fs, maxDelay, 2 * dopplerCentre + 4);
    late.prepare(fs);
    for (auto& hp : earlyHp)
        hp.setHighPass(kReverbHighPassHz, fs);
    lateHp.setHighPass(kReverbHighPassHz, fs);
    for (int e = 0; e < 2; ++e)
        earlyDiffuser[e].prepare(kEarlyDiffuserMs[e], 3, fs, kEarlyDiffuserGain);
    presenceDb = 1e9; // forces the EQ coefficients on the first chunk
    reset();
}

void SpatialEngine::updatePresence(double db)
{
    if (std::abs(db - presenceDb) < 0.01)
        return;
    presenceDb = db;
    for (auto& f : earlyPresence)
        f.setPeak(kPresenceHz, kPresenceQ, db, fs);
    latePresence.setPeak(kPresenceHz, kPresenceQ, db, fs);
}

void SpatialEngine::reset()
{
    for (auto& r : renderer)
        r.reset();
    late.reset();
    for (auto& hp : earlyHp)
        hp.reset();
    lateHp.reset();
    for (auto& d : earlyDiffuser)
        d.reset();
    for (auto& f : earlyPresence)
        f.reset();
    latePresence.reset();
    sideEnv = midEnv = stereo = 0.0;
    stereoAtomic.store(0.0f);
    snap = true;
}

void SpatialEngine::process(const float* inL, const float* inR, float* outL, float* outR, int n)
{
    for (int pos = 0; pos < n; pos += kChunk)
    {
        const int len = std::min(kChunk, n - pos);
        processChunk(inL + pos, inR ? inR + pos : nullptr, outL + pos, outR + pos, len);
    }
}

void SpatialEngine::setParams(const Params& p)
{
    target = p;
    if (p.pathInRoom)
    {
        const Room room = Room::fromSize(p.roomSize, p.listenerX, p.listenerY);
        const auto heard = seenFromEar({ p.azimuthDeg, p.distance }, room.refX - room.listenerX, room.refY - room.listenerY);
        target.azimuthDeg = heard.azimuthDeg;
        target.distance = heard.distance;
    }
}

void SpatialEngine::smoothParams(int n)
{
    const double shareTarget = target.itdFullBand ? 1.0 : 0.0;
    if (snap)
    {
        cur = target;
        highItdShare = shareTarget;
        return;
    }
    const double k = 1.0 - std::exp(-n / (kParamGlideSeconds * fs));
    auto lin = [k](double& c, double t) { c += k * (t - c); };
    auto logs = [k](double& c, double t) { c = std::exp(std::log(c) + k * (std::log(t) - std::log(c))); };
    lin(cur.azimuthDeg, target.azimuthDeg);
    logs(cur.distance, target.distance);
    lin(cur.width, target.width);
    lin(cur.depth, target.depth);
    logs(cur.roomSize, target.roomSize);
    lin(cur.absorption, target.absorption);
    logs(cur.decay, target.decay);
    lin(cur.directDb, target.directDb);
    lin(cur.earlyDb, target.earlyDb);
    lin(cur.lateDb, target.lateDb);
    lin(cur.mix, target.mix);
    lin(cur.roomPresenceDb, target.roomPresenceDb);
    logs(cur.itdCrossoverHz, target.itdCrossoverHz);
    lin(highItdShare, shareTarget);
    lin(cur.dopplerAmount, target.dopplerAmount);
    lin(cur.listenerX, target.listenerX);
    lin(cur.listenerY, target.listenerY);
}

// The shared delay for Doppler: the centre of the range plus the moving distance's lead over the
// reference distance. Switching on or off crossfades to the new delay instead of sweeping to it.
void SpatialEngine::updateDoppler(int n)
{
    const bool on = target.doppler;
    if (snap || on != dopplerActive)
    {
        movingDistance = referenceDistance = cur.distance;
        const double d = on ? (double) dopplerCentre : 0.0;
        for (auto& r : renderer)
        {
            if (snap)
                r.jumpSharedDelay(d);
            else
                r.setSharedDelay(d, n, false);
        }
        sharedDelay = d;
        dopplerActive = on;
        return;
    }
    if (!on)
        return;
    const double maxStep = kDopplerMaxSpeed * n / fs;
    movingDistance += std::clamp(cur.distance - movingDistance, -maxStep, maxStep);
    const double maxReturn = kDopplerReturnSpeed * n / fs;
    referenceDistance += std::clamp((1.0 - std::exp(-n / (kDopplerReturnSeconds * fs))) * (movingDistance - referenceDistance),
                                    -maxReturn, maxReturn);
    referenceDistance = std::clamp(referenceDistance, movingDistance - kDopplerSpanMeters, movingDistance + kDopplerSpanMeters);
    const double amount = std::clamp(cur.dopplerAmount, 0.0, kDopplerMaxAmount);
    sharedDelay = dopplerCentre + amount * (movingDistance - referenceDistance) / kSpeedOfSound * fs;
    for (auto& r : renderer)
        r.setSharedDelay(sharedDelay, n, true);
}

void SpatialEngine::processChunk(const float* inL, const float* inR, float* outL, float* outR, int n)
{
    float a[kChunk], b[kChunk];
    for (int s = 0; s < n; ++s)
    {
        a[s] = inL[s];
        b[s] = inR ? inR[s] : 0.0f;
    }

    // How far the input is from mono. A mono signal on a stereo track
    // collapses to one source instead of two identical ones apart.
    if (inR)
    {
        double side = 0, mid = 0;
        for (int s = 0; s < n; ++s)
        {
            const double m = 0.5 * (a[s] + b[s]), d = 0.5 * (a[s] - b[s]);
            mid += m * m;
            side += d * d;
        }
        const double ke = 1.0 - std::exp(-n / (kStereoEnvSeconds * fs));
        midEnv += ke * (mid / n - midEnv);
        sideEnv += ke * (side / n - sideEnv);
        if (midEnv + sideEnv > 1e-12)
        {
            const double goal = std::clamp(4.0 * std::sqrt(sideEnv / (midEnv + sideEnv)), 0.0, 1.0);
            const double ks = 1.0 - std::exp(-n / (kStereoGlideSeconds * fs));
            stereo += ks * (goal - stereo);
        }
    }
    else
    {
        stereo = 0.0;
    }
    stereoAtomic.store((float) stereo, std::memory_order_relaxed);

    smoothParams(n);
    updateDoppler(n);
    updatePresence(cur.roomPresenceDb);

    const Room room = Room::fromSize(cur.roomSize, cur.listenerX, cur.listenerY);
    std::array<TapTarget, kNumTaps> taps;
    double lateDelay = 0.0;

    float dirL[kChunk] {}, dirR[kChunk] {}, erL[kChunk] {}, erR[kChunk] {};
    float lateIn[kChunk];

    if (inR)
    {
        const double spread = cur.width * kMaxSpreadDeg * stereo;
        // Keeps a mono input at its level and an uncorrelated stereo input at its power.
        const float g = (float) (0.5 + (std::sqrt(0.5) - 0.5) * stereo);
        const double az[2] = { std::clamp(cur.azimuthDeg - spread, -90.0, 90.0),
                               std::clamp(cur.azimuthDeg + spread, -90.0, 90.0) };
        for (int i = 0; i < 2; ++i)
        {
            lateDelay += 0.5 * computeTaps(room, az[i], cur.distance, cur.depth, cur.absorption,
                                           fs, baseDelay, highItdShare, taps);
            renderer[i].setCrossover(cur.itdCrossoverHz);
            renderer[i].setTargets(taps, n);
            renderer[i].process(i == 0 ? a : b, g, dirL, dirR, erL, erR, n);
        }
        for (int s = 0; s < n; ++s)
            lateIn[s] = latePresence.process(lateHp.process(g * (a[s] + b[s])));
    }
    else
    {
        lateDelay = computeTaps(room, cur.azimuthDeg, cur.distance, cur.depth, cur.absorption,
                                fs, baseDelay, highItdShare, taps);
        renderer[0].setCrossover(cur.itdCrossoverHz);
        renderer[0].setTargets(taps, n);
        renderer[0].process(a, 1.0f, dirL, dirR, erL, erR, n);
        for (int s = 0; s < n; ++s)
            lateIn[s] = latePresence.process(lateHp.process(a[s]));
    }

    FdnTargets ft;
    const double rt = room.rt60(cur.absorption, cur.decay);
    const double criticalDistance = 0.057 * std::sqrt(room.volume() / rt);
    // The late tail takes the Doppler delay's centre only: it is diffuse, so following the motion
    // would add nothing but a smeared pitch.
    ft.predelaySeconds = lateDelay + (double) baseDelay / fs;
    ft.extraDelaySeconds = (dopplerActive ? (double) dopplerCentre : 0.0) / fs;
    ft.meanFreePath = 4.0 * room.volume() / room.surface();
    ft.rt60 = rt;
    // The tail is fed through the wall too when the source is outside.
    const double wallGain = wallLoss(room, cur.azimuthDeg, cur.distance).gain;
    ft.energy = wallGain * wallGain / (criticalDistance * criticalDistance);
    late.setTargets(ft, n);

    float tailL[kChunk], tailR[kChunk];
    late.process(lateIn, tailL, tailR, n);

    const float dry = (float) std::min(1.0, 2.0 * (1.0 - cur.mix));
    const float wet = (float) std::min(1.0, 2.0 * cur.mix);
    const float dirT = dry * dbToGain(cur.directDb);
    const float erT = wet * dbToGain(cur.earlyDb);
    const float lateT = wet * dbToGain(cur.lateDb);
    if (snap)
    {
        directGain = dirT;
        earlyGain = erT;
        lateGain = lateT;
    }
    const float dD = (dirT - directGain) / n, dE = (erT - earlyGain) / n, dLt = (lateT - lateGain) / n;

    for (int s = 0; s < n; ++s)
    {
        directGain += dD;
        earlyGain += dE;
        lateGain += dLt;
        const float el = earlyPresence[0].process(earlyHp[0].process(earlyDiffuser[0].process(erL[s])));
        const float er = earlyPresence[1].process(earlyHp[1].process(earlyDiffuser[1].process(erR[s])));
        outL[s] = directGain * dirL[s] + earlyGain * el + lateGain * tailL[s];
        outR[s] = directGain * dirR[s] + earlyGain * er + lateGain * tailR[s];
    }
    snap = false;
}

} // namespace space
