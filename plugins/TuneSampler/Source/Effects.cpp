#include "Effects.h"
#include "Guard.h"

namespace fx {
namespace {

using Coeffs = juce::dsp::IIR::ArrayCoefficients<float>;

float gainFrom(const juce::XmlElement& e, const char* name, const char* unitAttr, bool decibelsByDefault, float fallback)
{
    if (!e.hasAttribute(name))
        return fallback;
    const auto unit = e.getStringAttribute(unitAttr).toLowerCase();
    const bool db = unit.isEmpty() ? decibelsByDefault : unit.startsWith("decibel") || unit == "db";
    const float v = limited(guard::number(e, name));
    return db ? juce::Decibels::decibelsToGain(v, -100.0f) : v;
}

// A setting from the element, or the type's default
void read(Effect& fx, const juce::XmlElement& e, Param p, const char* name, float fallback)
{
    fx.params[(size_t) p] = limited(guard::number(e, name, fallback));
}

class Filter : public Effect
{
public:
    Filter(const juce::String& t, const juce::XmlElement& e) : Effect(t)
    {
        const bool peakOrShelf = t == "peak" || t == "low_shelf" || t == "high_shelf";
        read(*this, e, frequency, "frequency", t == "low_shelf" ? 200.0f : t == "high_shelf" ? 5000.0f
                                                : t == "notch" || t == "peak" ? 10000.0f : 22000.0f);
        read(*this, e, resonance, e.hasAttribute("resonance") ? "resonance" : e.hasAttribute("Q") ? "Q" : "q", 0.7f);
        gainInDecibels = peakOrShelf && e.getStringAttribute("gainUnit").toLowerCase().startsWith("decibel");
        params[gain] = limited(guard::number(e, "gain", gainInDecibels ? 0.0 : 1.0));
        stages = t == "lowpass" || t == "lowpass_4pl" ? 2 : 1;
    }
    void prepare(double r, int) override
    {
        // The coefficients and the filters' memory get their size here, not on the audio thread
        rate = r;
        update({ params[frequency].load(), params[resonance].load(), params[gain].load() });
        reset();
    }
    void reset() override
    {
        for (auto& stage : filters)
            for (auto& f : stage)
                f.reset();
    }
    void process(juce::AudioBuffer<float>& b, int n) override
    {
        const std::array<float, 3> now { params[frequency].load(), params[resonance].load(), params[gain].load() };
        if (now != last)
            update(now);
        for (int s = 0; s < stages; ++s)
            for (int ch = 0; ch < 2; ++ch)
            {
                auto* d = b.getWritePointer(ch);
                for (int i = 0; i < n; ++i)
                    d[i] = filters[(size_t) s][(size_t) ch].processSample(d[i]);
            }
    }

private:
    void update(const std::array<float, 3>& now)
    {
        last = now;
        const float f = (float) juce::jlimit(20.0, rate * 0.45, (double) now[0]);
        const float q = juce::jlimit(0.05f, 18.0f, now[1]);
        const float g = juce::jlimit(0.0001f, 64.0f, gainInDecibels ? juce::Decibels::decibelsToGain(now[2], -100.0f) : now[2]);
        std::array<std::array<float, 6>, 2> c {};
        auto six = [](const auto& a) {
            std::array<float, 6> r {};
            std::copy(a.begin(), a.end(), r.begin());
            return r;
        };
        if (stages == 2)
        {
            // Four poles: two Butterworth sections, the second one carrying the resonance
            c[0] = Coeffs::makeLowPass(rate, f, 0.5412f);
            c[1] = Coeffs::makeLowPass(rate, f, 1.3066f * q / 0.7f);
        }
        else if (type == "lowpass_1pl")
            c[0] = six(Coeffs::makeFirstOrderLowPass(rate, f));
        else if (type == "highpass") c[0] = Coeffs::makeHighPass(rate, f, q);
        else if (type == "bandpass") c[0] = Coeffs::makeBandPass(rate, f, q);
        else if (type == "notch") c[0] = Coeffs::makeNotch(rate, f, q);
        else if (type == "peak") c[0] = Coeffs::makePeakFilter(rate, f, q, g);
        else if (type == "low_shelf") c[0] = Coeffs::makeLowShelf(rate, f, q, g);
        else c[0] = Coeffs::makeHighShelf(rate, f, q, g);
        for (int s = 0; s < stages; ++s)
            for (auto& filter : filters[(size_t) s])
            {
                if (type == "lowpass_1pl")
                    *filter.coefficients = std::array<float, 4> { c[0][0], c[0][1], c[0][2], c[0][3] };
                else
                    *filter.coefficients = c[(size_t) s];
            }
    }

    int stages = 1;
    double rate = 48000.0;
    std::array<float, 3> last {};
    std::array<std::array<juce::dsp::IIR::Filter<float>, 2>, 2> filters {};
};

class Gain : public Effect
{
public:
    Gain(const juce::XmlElement& e) : Effect("gain")
    {
        // The level is in dB unless levelUnit says linear; about -6 dB when not given
        params[gain] = gainFrom(e, "level", "levelUnit", true, 0.5f);
    }
    void prepare(double, int) override { current = level(); }
    void process(juce::AudioBuffer<float>& b, int n) override
    {
        const float target = level();
        b.applyGainRamp(0, n, current, target);
        current = target;
    }

private:
    float level() const { return juce::jlimit(-16.0f, 16.0f, params[gain].load()); }   // at most +24 dB
    float current = 1.0f;
};

class Reverb : public Effect
{
public:
    Reverb(const juce::XmlElement& e) : Effect("reverb")
    {
        read(*this, e, roomSize, "roomSize", 0.7f);
        read(*this, e, damping, "damping", 0.3f);
        read(*this, e, wetLevel, "wetLevel", 0.0f);
    }
    void prepare(double rate, int) override { reverb.setSampleRate(rate); reverb.reset(); }
    void reset() override { reverb.reset(); }
    void process(juce::AudioBuffer<float>& b, int n) override
    {
        juce::Reverb::Parameters p;
        p.roomSize = juce::jlimit(0.0f, 1.0f, params[roomSize].load());
        p.damping = juce::jlimit(0.0f, 1.0f, params[damping].load());
        p.wetLevel = juce::jlimit(0.0f, 1.0f, params[wetLevel].load());
        p.dryLevel = 1.0f;
        p.width = 1.0f;
        reverb.setParameters(p);
        reverb.processStereo(b.getWritePointer(0), b.getWritePointer(1), n);
    }

private:
    juce::Reverb reverb;
};

class Delay : public Effect
{
public:
    Delay(const juce::XmlElement& e) : Effect("delay")
    {
        read(*this, e, delayTime, "delayTime", 0.7f);
        read(*this, e, feedback, "feedback", 0.2f);
        read(*this, e, stereoOffset, "stereoOffset", 0.0f);
        read(*this, e, feedbackCutoff, "feedbackCutoff", 22000.0f);
        read(*this, e, wetLevel, "wetLevel", 0.5f);
    }
    void prepare(double r, int) override
    {
        rate = r;
        for (auto& line : lines)
            line.assign((size_t) (rate * 20.1) + 4, 0.0f);
        reset();
    }
    void reset() override
    {
        for (auto& line : lines)
            std::fill(line.begin(), line.end(), 0.0f);
        lowState = { 0.0f, 0.0f };
        time.reset(rate, 0.05);
        time.setCurrentAndTargetValue(params[delayTime] * (float) rate);
    }
    void process(juce::AudioBuffer<float>& b, int n) override
    {
        const int size = (int) lines[0].size();
        if (size < 8)
            return;
        time.setTargetValue(juce::jlimit(1.0f, 20.0f * (float) rate, params[delayTime] * (float) rate));
        const float offset = params[stereoOffset] * 0.001f * (float) rate;   // milliseconds, the right side later
        const float fb = juce::jlimit(0.0f, 0.99f, params[feedback].load());
        const float wet = juce::jlimit(-4.0f, 4.0f, params[wetLevel].load());
        const float lp = 1.0f - std::exp(-juce::MathConstants<float>::twoPi
                                         * juce::jlimit(20.0f, (float) rate * 0.45f, params[feedbackCutoff].load()) / (float) rate);
        for (int i = 0; i < n; ++i)
        {
            const float t = time.getNextValue();
            for (int ch = 0; ch < 2; ++ch)
            {
                auto& line = lines[(size_t) ch];
                // In doubles: at this size a float rounds a position just below the end up to the end
                const double d = juce::jlimit(1.0, size - 2.0, (double) t + (ch == 1 ? offset : 0.0f));
                double readPos = write - d;
                if (readPos < 0.0)
                    readPos += size;
                const int i0 = std::min((int) readPos, size - 1), i1 = (i0 + 1) % size;
                const float frac = (float) (readPos - i0);
                const float delayed = line[(size_t) i0] + frac * (line[(size_t) i1] - line[(size_t) i0]);
                lowState[(size_t) ch] += lp * (delayed - lowState[(size_t) ch]);
                float* s = b.getWritePointer(ch) + i;
                line[(size_t) write] = *s + fb * lowState[(size_t) ch];
                *s += wet * delayed;
            }
            write = (write + 1) % size;
        }
    }

private:
    double rate = 48000.0;
    std::array<std::vector<float>, 2> lines;
    std::array<float, 2> lowState {};
    int write = 0;
    juce::SmoothedValue<float> time;
};

template <typename Processor>
class Modulated : public Effect
{
public:
    Modulated(const juce::String& t, const juce::XmlElement& e) : Effect(t)
    {
        read(*this, e, mix, "mix", 0.5f);
        read(*this, e, modDepth, "modDepth", 0.2f);
        read(*this, e, modRate, "modRate", 0.2f);
        read(*this, e, centerFrequency, "centerFrequency", 400.0f);
        read(*this, e, feedback, "feedback", t == "phaser" ? 0.7f : 0.0f);
    }
    void prepare(double rate, int maxBlock) override
    {
        processor.prepare({ rate, (juce::uint32) maxBlock, 2 });
        sampleRate = rate;
    }
    void reset() override { processor.reset(); }
    void process(juce::AudioBuffer<float>& b, int n) override
    {
        processor.setRate(juce::jlimit(0.0f, 10.0f, params[modRate].load()));
        processor.setDepth(juce::jlimit(0.0f, 1.0f, params[modDepth].load()));
        processor.setMix(juce::jlimit(0.0f, 1.0f, params[mix].load()));
        if constexpr (std::is_same_v<Processor, juce::dsp::Phaser<float>>)
        {
            processor.setCentreFrequency(juce::jlimit(20.0f, (float) sampleRate * 0.45f, params[centerFrequency].load()));
            processor.setFeedback(juce::jlimit(-0.95f, 0.95f, params[feedback].load()));
        }
        else
            processor.setCentreDelay(7.0f);
        juce::dsp::AudioBlock<float> block(b.getArrayOfWritePointers(), 2, (size_t) n);
        processor.process(juce::dsp::ProcessContextReplacing<float>(block));
    }

private:
    Processor processor;
    double sampleRate = 48000.0;
};

std::unique_ptr<Effect> make(const juce::XmlElement& e)
{
    const auto t = e.getStringAttribute("type").toLowerCase();
    std::unique_ptr<Effect> fx;
    if (t == "lowpass" || t == "lowpass_4pl" || t == "lowpass_1pl" || t == "highpass" || t == "bandpass" || t == "notch"
        || t == "peak" || t == "low_shelf" || t == "high_shelf")
        fx = std::make_unique<Filter>(t, e);
    else if (t == "gain") fx = std::make_unique<Gain>(e);
    else if (t == "reverb") fx = std::make_unique<Reverb>(e);
    else if (t == "delay") fx = std::make_unique<Delay>(e);
    else if (t == "chorus") fx = std::make_unique<Modulated<juce::dsp::Chorus<float>>>(t, e);
    else if (t == "phaser") fx = std::make_unique<Modulated<juce::dsp::Phaser<float>>>(t, e);
    if (fx != nullptr)
        fx->enabled = !e.getStringAttribute("enabled", "true").equalsIgnoreCase("false");
    return fx;
}

} // namespace

float limited(double value) { return (float) juce::jlimit(-1.0e6, 1.0e6, guard::finite(value)); }

int paramFromBinding(const juce::String& nameIn)
{
    const auto name = nameIn.toUpperCase();
    static const std::pair<const char*, Param> names[] = {
        { "FX_FILTER_FREQUENCY", frequency }, { "FX_FILTER_RESONANCE", resonance }, { "FX_FILTER_Q", resonance },
        { "FX_FILTER_GAIN", gain }, { "LEVEL", gain }, { "FX_REVERB_WET_LEVEL", wetLevel },
        { "FX_REVERB_ROOM_SIZE", roomSize }, { "FX_REVERB_DAMPING", damping }, { "FX_MIX", mix },
        { "FX_MOD_DEPTH", modDepth }, { "FX_MOD_RATE", modRate }, { "FX_CENTER_FREQUENCY", centerFrequency },
        { "FX_FEEDBACK", feedback }, { "FX_FEEDBACK_CUTOFF", feedbackCutoff }, { "FX_DELAY_TIME", delayTime },
        { "FX_STEREO_OFFSET", stereoOffset }, { "FX_WET_LEVEL", wetLevel } };
    for (auto [n, p] : names)
        if (name == n)
            return p;
    return -1;
}

Chain::Chain(const juce::XmlElement* effects)
{
    // Far more than an instrument has; a delay holds 20 s of sound, so those are counted apart
    constexpr int maxEffects = 64, maxDelays = 8;
    int delays = 0;
    if (effects != nullptr)
        for (const auto* e : effects->getChildWithTagNameIterator("effect"))
        {
            if (size() >= maxEffects)
                break;
            const bool delay = e->getStringAttribute("type").equalsIgnoreCase("delay");
            slots.push_back(delay && ++delays > maxDelays ? nullptr : make(*e));
        }
}

void Chain::prepare(double rate, int maxBlock)
{
    for (auto& s : slots)
        if (s != nullptr)
            s->prepare(rate, maxBlock);
}

void Chain::reset()
{
    for (auto& s : slots)
        if (s != nullptr)
            s->reset();
}

void Chain::process(juce::AudioBuffer<float>& stereo, int numSamples)
{
    for (auto& s : slots)
        if (s != nullptr && s->enabled)
            s->process(stereo, numSamples);
}

} // namespace fx
