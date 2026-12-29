// Checks the delay by what it does to a click, a tone and noise.
//   PlainDelayTests                                         the checks
//   PlainDelayTests --render <out.wav> <in.wav> [name=value ...]   a listening example

#include "DelayEngine.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <random>
#include <string>
#include <vector>
#if defined(_M_X64) || defined(__SSE2__)
 #include <xmmintrin.h>
#endif

using namespace delay;
using Signal = std::vector<float>;

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kFs = 48000.0;
int failures = 0;

void check(bool ok, const std::string& what)
{
    std::printf("  %s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
    if (! ok)
        ++failures;
}
std::string fmt(const char* f, double a, double b = 0, double c = 0, double d = 0)
{
    char s[240];
    std::snprintf(s, sizeof s, f, a, b, c, d);
    return s;
}

struct Stereo { Signal l, r; };

Params plain() // repeats only, untouched
{
    Params p;
    p.mix = 1;
    p.rangeLowHz = 20;
    p.rangeHighHz = 20000;
    p.timeL = p.timeR = 0.25;
    p.feedback = 0.5;
    return p;
}

// change(p, second) may alter the settings as it plays
Stereo run(Params p, Stereo x, double fs = kFs, const std::function<void(Params&, double)>& change = {}, int block = 480)
{
    Engine e;
    e.setParams(p);
    e.prepare(fs);
    for (size_t i = 0; i < x.l.size(); i += (size_t) block)
    {
        if (change)
            change(p, (double) i / fs);
        e.setParams(p);
        e.process(x.l.data() + i, x.r.data() + i, (int) std::min((size_t) block, x.l.size() - i));
    }
    return x;
}

Stereo empty(double seconds, double fs = kFs) { return { Signal((size_t) (seconds * fs)), Signal((size_t) (seconds * fs)) }; }
Stereo click(double seconds, float l = 1, float r = 1, double fs = kFs)
{
    auto x = empty(seconds, fs);
    x.l[0] = l;
    x.r[0] = r;
    return x;
}
Stereo tone(double seconds, double hz, float level)
{
    auto x = empty(seconds);
    for (size_t i = 0; i < x.l.size(); ++i)
        x.l[i] = x.r[i] = (float) (level * std::sin(2 * kPi * hz * (double) i / kFs) * std::min(1.0, (double) i / 4800));
    return x;
}
Stereo noise(double seconds, float level)
{
    std::mt19937 g(1);
    std::normal_distribution<float> d(0, level);
    auto x = empty(seconds);
    for (size_t i = 0; i < x.l.size(); ++i)
    {
        x.l[i] = d(g);
        x.r[i] = d(g);
    }
    return x;
}
double rmsDb(const Signal& x, double from, double to)
{
    double e = 0;
    const size_t a = (size_t) (from * kFs), b = std::min(x.size(), (size_t) (to * kFs));
    for (size_t i = a; i < b; ++i)
        e += (double) x[i] * x[i];
    return 10 * std::log10(e / (double) (b - a) + 1e-30);
}
float peak(const Signal& x, double from, double to)
{
    float m = 0;
    for (size_t i = (size_t) (from * kFs); i < std::min(x.size(), (size_t) (to * kFs)); ++i)
        m = std::max(m, std::abs(x[i]));
    return m;
}
bool finite(const Stereo& x)
{
    for (const auto* c : { &x.l, &x.r })
        for (float v : *c)
            if (! std::isfinite(v))
                return false;
    return true;
}
double pitch(const Signal& x, double from, double to) // from rising zero crossings
{
    double firstAt = -1, last = 0;
    int count = 0;
    for (size_t i = (size_t) (from * kFs); i + 1 < (size_t) (to * kFs); ++i)
        if (x[i] <= 0 && x[i + 1] > 0)
        {
            const double at = (double) i + x[i] / (double) (x[i] - x[i + 1]);
            if (firstAt < 0) firstAt = at; else ++count;
            last = at;
        }
    return count * kFs / (last - firstAt);
}

void times()
{
    std::printf("Repeats come when they are set to, each at the set share of the one before\n");
    for (double fs : { 44100.0, 48000.0, 96000.0 })
    {
        const auto y = run(plain(), click(1.2, 1, 1, fs), fs);
        bool ok = true;
        for (int n = 1; n <= 4; ++n)
            ok = ok && std::abs(y.l[(size_t) std::lround(0.25 * n * fs)] - std::pow(0.5, n - 1)) < 0.01;
        double rest = 0;
        for (size_t i = 0; i < y.l.size(); ++i)
            if (i % (size_t) std::lround(0.25 * fs) > 200)
                rest = std::max(rest, (double) std::abs(y.l[i]));
        check(ok && rest < 0.01, fmt("%.0f Hz: 1, 0.5, 0.25, 0.125 at 0.25 s steps; %.4f elsewhere", fs, rest));
    }
    auto p = plain();
    p.timeL = 0.3;
    p.timeR = 0.2;
    const auto y = run(p, click(1));
    check(y.l[14400] > 0.99f && std::abs(y.l[9600]) < 0.01f && y.r[9600] > 0.99f && std::abs(y.r[14400]) < 0.01f, "left at 0.3 s and right at 0.2 s, each on its own side");
}

void pingPong()
{
    std::printf("Ping-pong changes sides with every repeat, also with two times\n");
    auto p = plain();
    p.routing = Routing::pingPong;
    p.timeL = 0.3;
    p.timeR = 0.2;
    const auto y = run(p, click(1.4));
    const double at[] = { 0.3, 0.5, 0.8, 1.0, 1.3 };
    for (int n = 0; n < 5; ++n)
    {
        const size_t i = (size_t) std::lround(at[n] * kFs);
        const float on = n % 2 == 0 ? y.l[i] : y.r[i], off = n % 2 == 0 ? y.r[i] : y.l[i];
        check(std::abs(on - std::pow(0.5, n)) < 0.01 && std::abs(off) < 0.01, fmt("repeat %.0f at %.1f s: %.3f, other side %.3f", n + 1, at[n], on, off));
    }
    const auto right = run(p, click(1, 0, 1));
    check(right.l[14400] > 0.49f, "a sound that comes only from the right starts on the left too");
    p.rightFirst = true;
    const auto z = run(p, click(1.4));
    const double from[] = { 0.2, 0.5, 0.7, 1.0, 1.2 };
    for (int n = 0; n < 5; ++n)
    {
        const size_t i = (size_t) std::lround(from[n] * kFs);
        const float on = n % 2 == 0 ? z.r[i] : z.l[i], off = n % 2 == 0 ? z.l[i] : z.r[i];
        check(std::abs(on - std::pow(0.5, n)) < 0.01 && std::abs(off) < 0.01, fmt("right first, repeat %.0f at %.1f s: %.3f, other side %.3f", n + 1, from[n], on, off));
    }
    auto s = plain();
    const auto a = run(s, noise(1, 0.2f));
    s.rightFirst = true;
    check(run(s, noise(1, 0.2f)).l == a.l, "in Stereo the first side changes nothing");
}

void feedback()
{
    std::printf("Feedback at 100 %% holds, above it grows to a level and stays there\n");
    for (Character c : { Character::clean, Character::tape })
    {
        const char* name = c == Character::clean ? "Clean " : "Tape ";
        auto p = plain();
        p.character = c;
        p.wobble = 0;
        p.feedback = 1.0;
        auto x = tone(40, 440, 0.1f);
        for (size_t i = 12000; i < x.l.size(); ++i)
            x.l[i] = x.r[i] = 0;
        const auto held = run(p, x);
        const double a = rmsDb(held.l, 1, 2), b = rmsDb(held.l, 38, 39);
        if (c == Character::clean)
            check(std::abs(b - a) < 0.5, name + fmt("100 %%: %.1f dB, 37 s later %.1f dB", a, b));
        else
            check(b < a + 0.5, name + fmt("100 %%: %.1f dB, 37 s later %.1f dB (the tape wears it down)", a, b));

        p.feedback = 1.2;
        p.wobble = 1;
        p.drive = 1;
        p.smear = 1;
        const auto loud = run(p, noise(30, 0.5f));
        check(finite(loud) && peak(loud.l, 0, 30) < 4.5f, name + fmt("120 %% fed with loud noise for 30 s: peak %.2f", peak(loud.l, 0, 30)));
        auto y = noise(1, 0.2f);
        y.l.resize((size_t) (40 * kFs));
        y.r.resize((size_t) (40 * kFs));
        const auto runaway = run(p, y, kFs, [](Params& q, double s) { q.feedback = s < 25 ? 1.2 : 0.5; });
        check(peak(runaway.l, 20, 25) < 1.3f && rmsDb(runaway.l, 20, 25) > -40, name + fmt("120 %% left alone: %.1f dB, peak %.2f", rmsDb(runaway.l, 20, 25), peak(runaway.l, 20, 25)));
        check(rmsDb(runaway.l, 38, 40) < -80, name + fmt("and turned down it dies away: %.0f dB", rmsDb(runaway.l, 38, 40)));
    }
}

void range()
{
    std::printf("Range takes a little more with every repeat\n");
    auto p = plain();
    p.feedback = 1;
    p.rangeLowHz = 200;
    p.rangeHighHz = 3000;
    for (double hz : { 100.0, 800.0, 6000.0 })
    {
        auto x = tone(0.2, hz, 0.2f);
        x.l.resize((size_t) (1.5 * kFs));
        x.r.resize((size_t) (1.5 * kFs));
        const auto y = run(p, x);
        const double one = rmsDb(y.l, 0.25, 0.5), three = rmsDb(y.l, 0.75, 1.0);
        check(hz == 800.0 ? three - one > -1.5 : three - one < -20, fmt("%.0f Hz: %.1f dB from the first repeat to the third", hz, three - one));
    }
}

void movingTime()
{
    std::printf("A new time: Clean keeps the pitch, Tape bends it\n");
    auto p = plain();
    p.feedback = 0;
    p.wobble = 0;
    auto change = [](Params& q, double s) { if (s >= 2) q.timeL = q.timeR = 0.4; };
    const auto clean = run(p, tone(4, 440, 0.2f), kFs, change);
    check(std::abs(pitch(clean.l, 2.05, 2.4) - 440) < 0.5, fmt("Clean: %.1f Hz just after the change", pitch(clean.l, 2.05, 2.4)));
    p.character = Character::tape;
    const auto tape = run(p, tone(4, 440, 0.2f), kFs, change);
    const double bent = pitch(tape.l, 2.0, 2.1), after = pitch(tape.l, 3.6, 3.9);
    check(bent < 400 && std::abs(after - 440) < 0.5, fmt("Tape: %.0f Hz while it moves, %.1f Hz afterwards", bent, after));
    p.wobble = 1;
    const auto wow = run(p, tone(6, 440, 0.2f));
    double lo = 1e9, hi = 0;
    for (double s = 1; s < 5.5; s += 0.05)
    {
        const double f = pitch(wow.l, s, s + 0.05);
        lo = std::min(lo, f);
        hi = std::max(hi, f);
    }
    const double cents = 1200 * std::log2(hi / lo);
    check(cents > 8 && cents < 60, fmt("Tape at full wobble: %.0f cents between the highest and the lowest", cents));
}

void noClicks()
{
    std::printf("No clicks while things change\n");
    const std::pair<const char*, std::function<void(Params&)>> changes[] = {
        { "nothing", [](Params&) {} }, { "time", [](Params& p) { p.timeL = 0.31; p.timeR = 0.4; } }, { "ping-pong", [](Params& p) { p.routing = Routing::pingPong; } },
        { "ping-pong from the right", [](Params& p) { p.routing = Routing::pingPong; p.rightFirst = true; } },
        { "tape", [](Params& p) { p.character = Character::tape; } }, { "feedback", [](Params& p) { p.feedback = 0.9; } },
        { "range", [](Params& p) { p.rangeLowHz = 300; p.rangeHighHz = 2000; } }, { "range, just past its end", [](Params& p) { p.rangeLowHz = 21; } },
        { "smear", [](Params& p) { p.smear = 1; } }, { "width", [](Params& p) { p.width = 0; } }, { "ducking", [](Params& p) { p.ducking = 1; } }, { "mix", [](Params& p) { p.mix = 0; } },
    };
    for (const auto& c : changes)
    {
        auto p = plain();
        p.mix = 0.5;
        const auto y = run(p, tone(4, 220, 0.25f), kFs, [&](Params& q, double s) { if (s >= 2 && s < 2.005) c.second(q); });
        // Above 6 kHz there is nothing but clicks
        Signal h = y.l;
        const double w = 2 * kPi * 6000 / kFs, cw = std::cos(w), al = std::sin(w) / std::sqrt(2.0), a0 = 1 + al;
        for (int pass = 0; pass < 3; ++pass)
        {
            double z1 = 0, z2 = 0;
            for (auto& s : h)
            {
                const double in = s, b = (1 + cw) / 2 / a0, out = b * in + z1;
                z1 = -2 * b * in + 2 * cw / a0 * out + z2;
                z2 = b * in - (1 - al) / a0 * out;
                s = (float) out;
            }
        }
        const double db = 20 * std::log10(peak(h, 1.5, 4) + 1e-9) - rmsDb(y.l, 1, 2);
        check(db < -45, std::string(c.first) + fmt(": %.0f dB", db));
    }
}

void therest()
{
    std::printf("Mix, ducking, width, smear, reset, blocks\n");
    auto p = plain();
    p.mix = 0;
    const auto x = noise(1, 0.2f);
    check(run(p, x).l == x.l, "Mix 0 returns the input untouched");
    double level[2][2];
    for (int d = 0; d < 2; ++d)
    {
        auto q = plain();
        q.feedback = 0.8;
        q.ducking = d;
        auto z = noise(3, 0.1f);
        z.l.resize((size_t) (5 * kFs));
        z.r.resize((size_t) (5 * kFs));
        z = run(q, z);
        level[d][0] = rmsDb(z.l, 2, 3);
        level[d][1] = rmsDb(z.l, 4, 4.5);
    }
    check(level[1][0] < level[0][0] - 8 && level[1][1] > level[0][1] - 1, fmt("ducking: %.1f dB while the input plays, %.1f dB after", level[1][0] - level[0][0], level[1][1] - level[0][1]));
    p = plain();
    p.width = 0;
    p.timeR = 0.2;
    const auto narrow = run(p, noise(1, 0.1f));
    double apart = 0;
    for (size_t i = 0; i < narrow.l.size(); ++i)
        apart = std::max(apart, (double) std::abs(narrow.l[i] - narrow.r[i]));
    check(apart < 1e-6, "width 0 puts both sides in the middle");
    p = plain();
    p.smear = 1;
    const auto blurred = run(p, click(1));
    check(peak(blurred.l, 0.2, 0.4) < 0.5f && rmsDb(blurred.l, 0.25, 0.5) > -45, fmt("smear spreads a click: peak %.2f", peak(blurred.l, 0.2, 0.4)));

    {
        // Loud with full smear, then smear off and silence; turned up again two seconds later there is nothing in it
        auto q = plain();
        q.feedback = 0;
        q.smear = 1;
        auto z = noise(1, 0.2f);
        z.l.resize((size_t) (4 * kFs));
        z.r.resize((size_t) (4 * kFs));
        z = run(q, z, kFs, [](Params& c, double s) { c.smear = s < 0.9 || s > 3 ? 1.0 : 0.0; });
        check(peak(z.l, 3, 4) < 1.0e-6f, "smear turned off and on again brings nothing old back");
        q.rangeLowHz = -5;
        q.rangeHighHz = 0;
        check(finite(run(q, noise(1, 0.2f))), "a range out of bounds does no harm");
    }
    p.character = Character::tape;
    Engine e;
    e.setParams(p);
    e.prepare(kFs);
    auto a = x, b = x;
    e.process(a.l.data(), a.r.data(), 48000);
    e.reset();
    auto quiet = empty(1);
    e.process(quiet.l.data(), quiet.r.data(), 48000);
    check(peak(quiet.l, 0, 1) == 0.0f, "after reset silence stays silent");
    e.reset();
    e.process(b.l.data(), b.r.data(), 48000);
    check(a.l == b.l, "after reset the same input gives the same output");
    check(run(p, x, kFs, {}, 32).l == run(p, x, kFs, {}, 1024).l, "blocks of 32 and 1024 give the same output");
    for (int odd : { 1, 7, 333 })
        check(std::abs(rmsDb(run(p, x, kFs, {}, odd).l, 0.5, 1) - rmsDb(a.l, 0.5, 1)) < 0.5, fmt("blocks of %.0f are as loud", odd));
    const auto t0 = std::chrono::steady_clock::now();
    run(p, noise(10, 0.1f));
    std::printf("  load at 48 kHz, everything on: %.2f %% of one core\n", std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() * 10);
}

Stereo readWav(const char* path, double& fs)
{
    std::ifstream f(path, std::ios::binary);
    std::vector<char> d((std::istreambuf_iterator<char>(f)), {});
    Stereo x;
    uint16_t format = 0, channels = 0, bits = 0;
    for (size_t p = 12; p + 8 <= d.size();)
    {
        uint32_t size;
        std::memcpy(&size, d.data() + p + 4, 4);
        const char* body = d.data() + p + 8;
        if (std::memcmp(d.data() + p, "fmt ", 4) == 0)
        {
            uint32_t rate;
            std::memcpy(&format, body, 2);
            std::memcpy(&channels, body + 2, 2);
            std::memcpy(&rate, body + 4, 4);
            std::memcpy(&bits, body + 14, 2);
            fs = rate;
        }
        else if (std::memcmp(d.data() + p, "data", 4) == 0)
        {
            size = (uint32_t) std::min((size_t) size, d.size() - p - 8);
            const size_t bytes = bits / 8u, frames = size / (bytes * channels);
            for (size_t i = 0; i < frames; ++i)
                for (size_t c = 0; c < 2; ++c)
                {
                    const char* s = body + (i * channels + std::min<size_t>(c, channels - 1u)) * bytes;
                    float v = 0;
                    if (bits == 32 && format != 1)
                        std::memcpy(&v, s, 4);
                    else
                    {
                        int32_t k = 0;
                        std::memcpy((char*) &k + 4 - bytes, s, bytes);
                        v = (float) (k / 2147483648.0);
                    }
                    (c == 0 ? x.l : x.r).push_back(v);
                }
        }
        p += 8 + size + (size & 1);
    }
    return x;
}

void writeWav(const std::string& path, const Stereo& x, double fs)
{
    std::ofstream f(path, std::ios::binary);
    auto u32 = [&f](uint32_t v) { f.write((const char*) &v, 4); };
    auto u16 = [&f](uint16_t v) { f.write((const char*) &v, 2); };
    const uint32_t bytes = (uint32_t) x.l.size() * 6;
    f << "RIFF"; u32(36 + bytes); f << "WAVEfmt "; u32(16); u16(1); u16(2);
    u32((uint32_t) fs); u32((uint32_t) fs * 6); u16(6); u16(24); f << "data"; u32(bytes);
    for (size_t i = 0; i < x.l.size(); ++i)
        for (float v : { x.l[i], x.r[i] })
        {
            const int32_t k = (int32_t) std::lround(std::clamp(v, -1.0f, 1.0f) * 8388607.0f);
            f.write((const char*) &k, 3);
        }
}

int render(int argc, char** argv)
{
    double fs = kFs, tail = 4, gain = 1, timeAt = -1, timeTo = 0.25;
    Stereo x = readWav(argv[3], fs);
    Params p;
    for (int i = 4; i < argc; ++i)
    {
        const std::string a = argv[i];
        const auto eq = a.find('=');
        const std::string k = a.substr(0, eq);
        const double v = std::atof(a.c_str() + eq + 1);
        if (k == "timeL") p.timeL = v;
        else if (k == "timeR") p.timeR = v;
        else if (k == "ping") p.routing = v > 0 ? Routing::pingPong : Routing::stereo;
        else if (k == "rightFirst") p.rightFirst = v > 0;
        else if (k == "tape") p.character = v > 0 ? Character::tape : Character::clean;
        else if (k == "feedback") p.feedback = v;
        else if (k == "rangeLow") p.rangeLowHz = v;
        else if (k == "rangeHigh") p.rangeHighHz = v;
        else if (k == "smear") p.smear = v;
        else if (k == "drive") p.drive = v;
        else if (k == "wobble") p.wobble = v;
        else if (k == "width") p.width = v;
        else if (k == "ducking") p.ducking = v;
        else if (k == "mix") p.mix = v;
        else if (k == "timeAt") timeAt = v;
        else if (k == "timeTo") timeTo = v;
        else if (k == "tail") tail = v;
        else if (k == "gain") gain = v;
        else { std::printf("unknown: %s\n", k.c_str()); return 1; }
    }
    const size_t n = x.l.size() + (size_t) (tail * fs);
    x.l.resize(n);
    x.r.resize(n);
    for (auto* c : { &x.l, &x.r }) // before the delay: the tape and the limiter hear the level a track has
        for (float& v : *c)
            v *= (float) gain;
    x = run(p, x, fs, [&](Params& q, double s) { if (timeAt >= 0 && s >= timeAt) q.timeL = q.timeR = timeTo; });
    float top = 0;
    for (size_t i = 0; i < n; ++i)
    {
        const float g = (float) std::min(1.0, (double) (n - i) / (0.5 * fs));
        x.l[i] *= g;
        x.r[i] *= g;
        top = std::max({ top, std::abs(x.l[i]), std::abs(x.r[i]) });
    }
    writeWav(argv[2], x, fs);
    std::printf("%.1f s  peak %.1f dB\n", (double) n / fs, 20 * std::log10(top + 1e-9));
    return 0;
}

} // namespace

int main(int argc, char** argv)
{
#if defined(_M_X64) || defined(__SSE2__)
    _mm_setcsr(_mm_getcsr() | 0x8040); // denormals to zero, as in a host
#endif
    if (argc > 3 && std::strcmp(argv[1], "--render") == 0)
        return render(argc, argv);
    times();
    pingPong();
    feedback();
    range();
    movingTime();
    noClicks();
    therest();
    std::printf(failures == 0 ? "\nAll checks passed\n" : "\n%d checks FAILED\n", failures);
    return failures != 0;
}
