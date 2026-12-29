#include "DelayEngine.h"

#include <algorithm>
#include <cmath>

namespace delay {

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kFadeSeconds = 0.03;     // Clean: from the old time to the new
constexpr double kGlideSeconds = 0.18;    // Tape: how lazily the head follows
constexpr double kSwitchSeconds = 0.02;
constexpr double kWowSeconds = 0.0016, kFlutterSeconds = 0.00012; // at wobble 1
constexpr double kWowHz[2] = { 0.53, 0.61 }, kFlutterHz[2] = { 6.3, 7.1 };
constexpr double kTapeTopHz = 7500.0;     // what one pass over the tape leaves at the top
constexpr float kSmearGain = 0.6f;
constexpr double kSmearMs[2][4] = { { 7.3, 12.1, 19.7, 31.3 }, { 8.1, 13.3, 21.1, 29.9 } };
constexpr float kLoopTop = 0.9f;          // Clean: the loop is held below this level
constexpr float kDuckDb = -24.0f;

double softIntegral(double x) // of tanh
{
    const double a = std::abs(x);
    return a + std::log1p(std::exp(-2.0 * a)) - 0.69314718055994531;
}

void toward(float& v, float to, float step) { v = v < to ? std::min(to, v + step) : std::max(to, v - step); }

} // namespace

void Engine::Line::prepare(int maxDelay)
{
    int size = 1;
    while (size < maxDelay + 8)
        size <<= 1;
    data.assign((size_t) size, 0.0f);
    mask = size - 1;
    pos = valid = 0;
}

float Engine::Line::cubic(double d) const
{
    const int n = (int) d;
    const float t = (float) (d - n);
    if (t == 0.0f)
        return at(n);
    const float a = t - 1.0f, b = t - 2.0f, c = t + 1.0f;
    return -t * a * b / 6.0f * at(n - 1) + c * a * b * 0.5f * at(n) - c * t * b * 0.5f * at(n + 1) + c * t * a / 6.0f * at(n + 2);
}

void Engine::Filter::set(double hz, double fs)
{
    const double g = std::tan(kPi * std::min(hz, 0.49 * fs) / fs), a = 1.0 / (1.0 + g * (g + std::sqrt(2.0)));
    g1 = (float) a;
    g2 = (float) (g * a);
    g3 = (float) (g * g * a);
}

void Engine::prepare(double sampleRate)
{
    fs = std::max(8000.0, sampleRate);
    for (int c = 0; c < 2; ++c)
    {
        sides[c].line.prepare((int) ((kMaxSeconds + 2.0 * (kWowSeconds + kFlutterSeconds)) * fs) + 8);
        for (size_t i = 0; i < kSmearStages; ++i)
            sides[c].smear[i].prepare((int) (kSmearMs[c][i] * 0.001 * fs) + 2);
    }
    reset();
}

void Engine::reset()
{
    for (int c = 0; c < 2; ++c)
    {
        auto& s = sides[c];
        s.line.valid = 0; // older samples read as silence: nothing to clear in the audio thread
        for (auto& l : s.smear)
            l.valid = 0;
        for (auto* f : { &s.low, &s.high, &s.tapeTop })
            f->s1 = f->s2 = 0;
        s.dcX = s.dcY = 0;
        s.satX = s.satF = 0;
        s.phaseWow = 0.25 * c;
        s.phaseFlutter = 0.4 * c;
    }
    limiter = envIn = envWet = 0;
    duckGain = 1;
    lowSet = highSet = -1;
    snap = true;
}

// One pass through the loop, both characters blended while the switch moves
float Engine::loop(int side, float x)
{
    Side& s = sides[side];
    // Range
    const float lo = s.low.process(x, true);
    x += lowOn * (lo - x);
    const float hi = s.high.process(x, false);
    x += highOn * (hi - x);

    // Tape: tanh, as the slope of its integral between two samples, which keeps the overtones from folding back
    if (tape > 0.0f)
    {
        const double in = (double) x * drive, f = softIntegral(in), dx = in - s.satX;
        const double y = std::abs(dx) > 1.0e-5 ? (f - s.satF) / dx : std::tanh(0.5 * (in + s.satX));
        s.satX = in;
        s.satF = f;
        const float worn = s.tapeTop.process((float) (y / drive), false);
        x += tape * (worn - x);
    }

    // Smear: allpasses blended in, so that the time of the repeat stays the one that was set
    if (smearNow > 0.0f)
    {
        float y = x;
        for (int i = 0; i < kSmearStages; ++i)
        {
            auto& l = s.smear[(size_t) i];
            const float d = l.at(smearLength[side][i] - 1);
            const float in = y + kSmearGain * d;
            y = d - kSmearGain * in;
            l.write(in);
        }
        x += smearNow * (y - x);
    }

    // Nothing below hearing may pile up in the loop
    const float y = x - s.dcX + dcPole * s.dcY;
    s.dcX = x;
    s.dcY = y;
    return y;
}

void Engine::process(float* left, float* right, int n)
{
    if (sides[0].line.data.empty())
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
    const Params p = target;
    const bool first = snap;
    snap = false;
    const float step = 1.0f / (float) n, switchStep = (float) (1.0 / (kSwitchSeconds * fs));
    auto smooth = [&](float& v, double to) { v = first ? (float) to : v + (float) ((1.0 - std::exp(-n / (0.03 * fs))) * (to - v)); };

    // Settings
    const float pingTo = p.routing == Routing::pingPong ? 1.0f : 0.0f, rightTo = p.rightFirst ? 1.0f : 0.0f, tapeTo = p.character == Character::tape ? 1.0f : 0.0f;
    const double lowHz = std::clamp(p.rangeLowHz, 20.0, 20000.0), highHz = std::clamp(p.rangeHighHz, 20.0, 20000.0);
    const float lowTo = lowHz > 20.5 ? 1.0f : 0.0f, highTo = highHz < 19500.0 ? 1.0f : 0.0f;
    if (first)
    {
        ping = pingTo;
        onRight = rightTo;
        tape = tapeTo;
        lowOn = lowTo;
        highOn = highTo;
        cur = p;
        cur.rangeLowHz = lowHz;
        cur.rangeHighHz = highHz;
        for (auto& s : sides)
            s.tapeTop.set(kTapeTopHz, fs);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < kSmearStages; ++i)
                smearLength[c][i] = std::max(1, (int) (kSmearMs[c][i] * 0.001 * fs));
        dcPole = (float) (1.0 - 2.0 * kPi * 6.0 / fs);
    }
    const double k = first ? 1.0 : 1.0 - std::exp(-n / (0.03 * fs));
    const double slow = first ? 1.0 : 1.0 - std::exp(-n / (0.1 * fs));
    cur.rangeLowHz *= std::pow(lowHz / cur.rangeLowHz, slow);
    cur.rangeHighHz *= std::pow(highHz / cur.rangeHighHz, slow);
    if (std::abs(cur.rangeLowHz - lowSet) > 1.0e-3 * lowSet || lowSet < 0)
        for (auto& s : sides)
            s.low.set(lowSet = cur.rangeLowHz, fs);
    if (std::abs(cur.rangeHighHz - highSet) > 1.0e-3 * highSet || highSet < 0)
        for (auto& s : sides)
            s.high.set(highSet = cur.rangeHighHz, fs);
    const float smearTo = (float) std::clamp(p.smear, 0.0, 1.0);
    if (first || (smearNow < 1.0e-4f && smearTo == 0.0f))
        smearNow = smearTo;
    if (smearNow == 0.0f) // what was in the blur must not come back when it is next turned up
        for (auto& s : sides)
            for (auto& l : s.smear)
                l.valid = 0;
    const float smearPull = (float) (1.0 - std::exp(-1.0 / (0.05 * fs)));
    smooth(drive, std::pow(10.0, 0.6 * std::clamp(p.drive, 0.0, 1.0))); // up to 12 dB into the tape

    // Times
    double head[2][2]; // Tape's head at the start and the end of the chunk
    for (int c = 0; c < 2; ++c)
    {
        auto& s = sides[c];
        const double wanted = std::round(std::clamp(c == 0 ? p.timeL : p.timeR, 0.001, kMaxSeconds) * fs);
        if (first)
        {
            s.from = s.to = s.glide = wanted;
            s.fade = 1.0f;
        }
        else if (s.fade >= 1.0f && wanted != s.to)
        {
            s.from = s.to;
            s.to = wanted;
            s.fade = 0.0f;
        }
        auto wobble = [&] {
            return std::clamp(p.wobble, 0.0, 1.0) * fs * (kWowSeconds * std::sin(2 * kPi * s.phaseWow) + kFlutterSeconds * std::sin(2 * kPi * s.phaseFlutter));
        };
        head[c][0] = std::max(4.0, s.glide + wobble());
        const double pull = 1.0 - std::exp(-n / (kGlideSeconds * fs));
        s.glide += std::abs(wanted - s.glide) < 0.01 ? wanted - s.glide : pull * (wanted - s.glide);
        s.phaseWow += kWowHz[c] * n / fs;
        s.phaseFlutter += kFlutterHz[c] * n / fs;
        s.phaseWow -= std::floor(s.phaseWow);
        s.phaseFlutter -= std::floor(s.phaseFlutter);
        head[c][1] = std::max(4.0, s.glide + wobble());
    }

    const float fb = (float) std::clamp(p.feedback, 0.0, 1.2);
    const float dry = p.mix >= 1.0 ? 0.0f : (float) std::cos(std::clamp(p.mix, 0.0, 1.0) * kPi / 2.0);
    const float wet = (float) std::sin(std::clamp(p.mix, 0.0, 1.0) * kPi / 2.0), width = (float) std::clamp(p.width, 0.0, 1.0);
    if (first)
    {
        fbPrev = fb;
        dryPrev = dry;
        wetPrev = wet;
        widthPrev = width;
    }
    const float fbNow = fbPrev + (float) k * (fb - fbPrev), dryNow = dryPrev + (float) k * (dry - dryPrev);
    const float wetNow = wetPrev + (float) k * (wet - wetPrev), widthNow = widthPrev + (float) k * (width - widthPrev);

    const float fadeStep = (float) (1.0 / (kFadeSeconds * fs));
    const float release = (float) std::exp(-1.0 / (0.15 * fs));
    const float duckAttack = (float) std::exp(-1.0 / (0.005 * fs)), duckRelease = (float) std::exp(-1.0 / (0.12 * fs)), duckSmooth = (float) std::exp(-1.0 / (0.01 * fs));
    // How much of what is heard is the input: a ratio, so the same setting works at any level
    const float share = envIn / (envIn + envWet + 1.0e-6f);
    const float duckTo = std::pow(10.0f, (float) std::clamp(p.ducking, 0.0, 1.0) * kDuckDb * std::min(1.0f, 1.5f * share) / 20.0f);

    for (int i = 0; i < n; ++i)
    {
        const float g = (float) (i + 1) * step;
        toward(ping, pingTo, switchStep);
        toward(onRight, rightTo, switchStep);
        toward(tape, tapeTo, switchStep);
        toward(lowOn, lowTo, switchStep);
        toward(highOn, highTo, switchStep);
        smearNow += smearPull * (smearTo - smearNow);

        float out[2];
        for (int c = 0; c < 2; ++c)
        {
            auto& s = sides[c];
            // The line holds everything up to the sample before this one, so a delay of d reads d - 1
            float x = 0.0f;
            if (tape < 1.0f)
            {
                x = s.line.at((int) s.to - 1);
                if (s.fade < 1.0f)
                {
                    const float w = s.fade * s.fade * (3.0f - 2.0f * s.fade);
                    x = s.line.at((int) s.from - 1) * (1.0f - w) + x * w;
                }
            }
            if (tape > 0.0f)
                x += tape * (s.line.cubic(head[c][0] + (double) g * (head[c][1] - head[c][0]) - 1.0) - x);
            s.fade = std::min(1.0f, s.fade + fadeStep);
            out[c] = loop(c, x);
        }

        const float gain = fbPrev + g * (fbNow - fbPrev), l = left[i], r = right[i], mono = 0.5f * (l + r);
        float back[2] = { gain * (out[0] + ping * (out[1] - out[0])), gain * (out[1] + ping * (out[0] - out[1])) };
        // Clean's limiter: only what comes round again is held, so what is played passes untouched
        const float peak = std::max(std::abs(back[0]), std::abs(back[1]));
        limiter = peak > limiter ? peak : peak + release * (limiter - peak);
        if (limiter > kLoopTop)
            for (float& b : back)
                b *= kLoopTop / limiter;
        sides[0].line.write(l + ping * ((1.0f - onRight) * mono - l) + back[0]);
        sides[1].line.write(r + ping * (onRight * mono - r) + back[1]);

        const float inPeak = std::max(std::abs(l), std::abs(r)), wetPeak = std::max(std::abs(out[0]), std::abs(out[1]));
        envIn = inPeak + (inPeak > envIn ? duckAttack : duckRelease) * (envIn - inPeak);
        envWet = wetPeak + (wetPeak > envWet ? duckAttack : duckRelease) * (envWet - wetPeak);
        duckGain = duckTo + duckSmooth * (duckGain - duckTo);
        const float d = dryPrev + g * (dryNow - dryPrev), w = (wetPrev + g * (wetNow - wetPrev)) * duckGain;
        const float mid = 0.5f * (out[0] + out[1]), side = 0.5f * (out[0] - out[1]) * (widthPrev + g * (widthNow - widthPrev));
        left[i] = d * l + w * (mid + side);
        right[i] = d * r + w * (mid - side);
    }
    fbPrev = fbNow;
    dryPrev = std::abs(dryNow - dry) < 1.0e-6f ? dry : dryNow;
    wetPrev = std::abs(wetNow - wet) < 1.0e-6f ? wet : wetNow;
    widthPrev = widthNow;
}

} // namespace delay
