#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "infraeqnc/ParamText.h"
#include "infraeqnc/State.h"

const std::array<juce::String, RelativeCompProcessor::numSets> RelativeCompProcessor::setPrefix { "full_", "low_", "mid_", "high_" };
const std::array<juce::String, RelativeCompProcessor::numSets> RelativeCompProcessor::setName   { "Full", "Low", "Mid", "High" };

namespace
{
using APF  = juce::AudioParameterFloat;
using APB  = juce::AudioParameterBool;
using APC  = juce::AudioParameterChoice;
using Attr = juce::AudioParameterFloatAttributes;

juce::NormalisableRange<float> range (float lo, float hi, float centre = 0.0f)
{
    juce::NormalisableRange<float> r (lo, hi);
    if (centre > lo && centre < hi) r.setSkewForCentre (centre);
    return r;
}

Attr text (std::function<juce::String (float)> f, std::function<float (const juce::String&)> read = ix::typedNumber)
{
    return Attr().withStringFromValueFunction ([f] (float v, int) { return f (v); }).withValueFromStringFunction (read);
}

// Levels and gains show their sign; amounts (how far a limit or the knee reaches) do not.
// Values that round to 0.0 print as 0.0, never -0.0.
juce::String dB (float v)       { if (std::abs (v) < 0.05f) v = 0.0f; return (v > 0 ? "+" : "") + juce::String (v, 1) + " dB"; }
juce::String dBAmount (float v) { return juce::String (std::abs (v) < 0.05f ? 0.0f : v, 1) + " dB"; }
juce::String ms (float v)    { return v < 10 ? juce::String (v, 1) + " ms" : juce::String (juce::roundToInt (v)) + " ms"; }
juce::String ratio (float v) { return juce::String (v, 1) + " : 1"; }
juce::String pct (float v)   { return juce::String (juce::roundToInt (v * 100)) + " %"; }
juce::String hz (float v)    { return v >= 1000 ? juce::String (v / 1000, 2) + " kHz" : juce::String (juce::roundToInt (v)) + " Hz"; }
} // namespace

juce::AudioProcessorValueTreeState::ParameterLayout RelativeCompProcessor::createLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> ps;
    const rc::Params d;

    ps.push_back (std::make_unique<APC> (juce::ParameterID { "bandMode", 1 }, "Band Mode", juce::StringArray { "Full", "3 Band" }, 1));   // 3 Band is where new instances start
    ps.push_back (std::make_unique<APB> (juce::ParameterID { "link", 1 }, "Link Bands", d.link));
    ps.push_back (std::make_unique<APB> (juce::ParameterID { "lookahead", 1 }, "Lookahead", d.lookahead));
    ps.push_back (std::make_unique<APB> (juce::ParameterID { "weighting", 1 }, "Ride Weighting", d.weighting));
    ps.push_back (std::make_unique<APF> (juce::ParameterID { "xLow", 1 }, "Crossover Low", range (40, 1000, 160), d.xLowHz, text (hz)));
    ps.push_back (std::make_unique<APF> (juce::ParameterID { "xHigh", 1 }, "Crossover High", range (500, 12000, 2500), d.xHighHz, text (hz)));
    ps.push_back (std::make_unique<APF> (juce::ParameterID { "output", 1 }, "Output", range (-24, 24), d.outputDb, text (dB)));
    const juce::StringArray slopes { "Off", "6 dB/oct", "12 dB/oct", "18 dB/oct", "24 dB/oct", "36 dB/oct", "48 dB/oct" };
    // Both pass filters cover the whole audible range (log-like: the skew centre is the geometric middle)
    ps.push_back (std::make_unique<APF> (juce::ParameterID { "hpf", 1 }, "High Pass", range (20, 20000, 632), d.hpfHz,
                                         text ([] (float v) { return v <= rc::Engine::hpfOffHz ? juce::String ("Off") : hz (v); }, ix::typedNumberOr ("off", 20.0f))));
    ps.push_back (std::make_unique<APF> (juce::ParameterID { "lpf", 1 }, "Low Pass", range (20, 20000, 632), d.lpfHz,
                                         text ([] (float v) { return v >= rc::Engine::lpfOffHz ? juce::String ("Off") : hz (v); }, ix::typedNumberOr ("off", 20000.0f))));
    ps.push_back (std::make_unique<APC> (juce::ParameterID { "hpfSlope", 1 }, "High Pass Slope", slopes, 4));
    ps.push_back (std::make_unique<APC> (juce::ParameterID { "lpfSlope", 1 }, "Low Pass Slope", slopes, 4));
    ps.push_back (std::make_unique<APB> (juce::ParameterID { "limit", 1 }, "Peak Limit", d.limiter));
    ps.push_back (std::make_unique<APF> (juce::ParameterID { "ceiling", 1 }, "Ceiling", range (-12, 0), d.ceilingDb, text (dB)));

    for (int s = 0; s < numSets; ++s)
    {
        const auto& pre = setPrefix[(size_t) s];
        const auto& nm  = setName[(size_t) s] + " ";
        const rc::BandParams b;
        auto id = [&] (const char* x) { return juce::ParameterID { pre + x, 1 }; };

        ps.push_back (std::make_unique<APB> (id ("on"), nm + "On", b.on));
        ps.push_back (std::make_unique<APC> (id ("mode"), nm + "Mode", juce::StringArray { "Comp", "Duck", "Ride" }, b.mode));
        ps.push_back (std::make_unique<APF> (id ("attack"), nm + "Attack", range (0.1f, 300, 20), b.attackMs, text (ms)));
        ps.push_back (std::make_unique<APF> (id ("release"), nm + "Release", range (5, 3000, 250), b.releaseMs, text (ms)));
        ps.push_back (std::make_unique<APF> (id ("maxCut"), nm + "Max Cut", range (0, 48), b.maxCutDb, text (dBAmount)));
        ps.push_back (std::make_unique<APF> (id ("maxBoost"), nm + "Max Boost", range (0, 24), b.maxBoostDb, text (dBAmount)));
        ps.push_back (std::make_unique<APF> (id ("thresh"), nm + "Threshold", range (-60, 0), b.threshDb, text (dB)));
        ps.push_back (std::make_unique<APF> (id ("ratio"), nm + "Ratio", range (1, 20, 4), b.ratio, text (ratio)));
        ps.push_back (std::make_unique<APF> (id ("knee"), nm + "Knee", range (0, 24), b.kneeDb, text (dBAmount)));
        ps.push_back (std::make_unique<APF> (id ("duckThresh"), nm + "Duck Threshold", range (-24, 24), b.duckThreshDb, text (dB)));
        ps.push_back (std::make_unique<APF> (id ("duckRatio"), nm + "Duck Ratio", range (1, 20, 4), b.duckRatio, text (ratio)));
        ps.push_back (std::make_unique<APF> (id ("target"), nm + "Ride Target", range (-24, 24), b.targetDb, text (dB)));
        ps.push_back (std::make_unique<APF> (id ("amount"), nm + "Ride Amount", range (0, 1), b.amount, text (pct, ix::typedPercent)));
        ps.push_back (std::make_unique<APF> (id ("floor"), nm + "Floor", range (-90, -20), b.floorDb, text (dB)));
        ps.push_back (std::make_unique<APF> (id ("gain"), nm + "Gain", range (-12, 12), b.gainDb, text (dB)));
    }
    return { ps.begin(), ps.end() };
}

RelativeCompProcessor::RelativeCompProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",     juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output",    juce::AudioChannelSet::stereo(), true)
                          .withInput  ("Sidechain", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "RelativeComp", createLayout())
{
    scratchR.assign (512, 0.0f);   // a mono block before prepareToPlay must not loop on an empty buffer
    auto get = [this] (const juce::String& id) { return apvts.getRawParameterValue (id); };
    bandMode = get ("bandMode"); link = get ("link"); lookahead = get ("lookahead"); weighting = get ("weighting");
    xLow = get ("xLow"); xHigh = get ("xHigh"); output = get ("output");
    hpf = get ("hpf"); lpf = get ("lpf"); hpfSlope = get ("hpfSlope"); lpfSlope = get ("lpfSlope");
    limit = get ("limit"); ceiling = get ("ceiling");

    for (int s = 0; s < numSets; ++s)
    {
        const auto& pre = setPrefix[(size_t) s];
        auto& p = sets[(size_t) s];
        p.on = get (pre + "on"); p.mode = get (pre + "mode");
        p.attack = get (pre + "attack"); p.release = get (pre + "release");
        p.maxCut = get (pre + "maxCut"); p.maxBoost = get (pre + "maxBoost");
        p.thresh = get (pre + "thresh"); p.ratio = get (pre + "ratio"); p.knee = get (pre + "knee");
        p.duckThresh = get (pre + "duckThresh"); p.duckRatio = get (pre + "duckRatio");
        p.target = get (pre + "target"); p.amount = get (pre + "amount");
        p.floor = get (pre + "floor"); p.gain = get (pre + "gain");
    }

    // Hosts may ask for the latency before prepareToPlay; report the value at the default rate until then
    engine.prepare (currentSampleRate.load());
    engine.setParams (readParams());
    pendingLatency.store (engine.getLatency());
    setLatencySamples (engine.getLatency());
}

bool RelativeCompProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto in  = layouts.getMainInputChannelSet();
    const auto out = layouts.getMainOutputChannelSet();
    if (in != out || (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo()))
        return false;
    if (layouts.inputBuses.size() > 1)
    {
        const auto sc = layouts.getChannelSet (true, 1);
        if (! sc.isDisabled() && sc != juce::AudioChannelSet::mono() && sc != juce::AudioChannelSet::stereo())
            return false;
    }
    return true;
}

rc::BandParams RelativeCompProcessor::readBand (int s) const
{
    const auto& p = sets[(size_t) s];
    rc::BandParams b;
    b.on           = p.on->load() > 0.5f;
    b.mode         = juce::roundToInt (p.mode->load());
    b.attackMs     = p.attack->load();
    b.releaseMs    = p.release->load();
    b.maxCutDb     = p.maxCut->load();
    b.maxBoostDb   = p.maxBoost->load();
    b.threshDb     = p.thresh->load();
    b.ratio        = p.ratio->load();
    b.kneeDb       = p.knee->load();
    b.duckThreshDb = p.duckThresh->load();
    b.duckRatio    = p.duckRatio->load();
    b.targetDb     = p.target->load();
    b.amount       = p.amount->load();
    b.floorDb      = p.floor->load();
    b.gainDb       = p.gain->load();
    return b;
}

rc::Params RelativeCompProcessor::readParams() const
{
    rc::Params p;
    p.threeBand = bandMode->load() > 0.5f;
    p.link      = link->load() > 0.5f;
    p.lookahead = lookahead->load() > 0.5f;
    p.weighting = weighting->load() > 0.5f;
    p.xLowHz    = xLow->load();
    p.xHighHz   = xHigh->load();
    p.outputDb  = output->load();
    p.hpfHz     = hpf->load();
    p.lpfHz     = lpf->load();
    p.hpfOrder  = rc::orderForSlopeIndex (juce::roundToInt (hpfSlope->load()));
    p.lpfOrder  = rc::orderForSlopeIndex (juce::roundToInt (lpfSlope->load()));
    p.limiter   = limit->load() > 0.5f;
    p.ceilingDb = ceiling->load();
    p.full = readBand (0);
    for (int b = 0; b < 3; ++b) p.bands[(size_t) b] = readBand (b + 1);
    return p;
}

void RelativeCompProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    scratchR.assign ((size_t) juce::jmax (512, samplesPerBlock), 0.0f);
    currentSampleRate.store (sampleRate);
    engine.prepare (sampleRate);
    const auto p = readParams();
    engine.setParams (p);
    pendingLatency.store (engine.getLatency());
    setLatencySamples (engine.getLatency());
}

void RelativeCompProcessor::handleAsyncUpdate()
{
    setLatencySamples (pendingLatency.load());
}

void RelativeCompProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    auto mainIn = getBusBuffer (buffer, true, 0);
    const int numCh = mainIn.getNumChannels();
    const int total = buffer.getNumSamples();
    if (numCh < 1) return;

    const float* keyL = nullptr;
    const float* keyR = nullptr;
    if (getBusCount (true) > 1 && getBus (true, 1)->isEnabled())
    {
        auto sc = getBusBuffer (buffer, true, 1);
        if (sc.getNumChannels() > 0)
        {
            keyL = sc.getReadPointer (0);
            keyR = sc.getNumChannels() > 1 ? sc.getReadPointer (1) : keyL;
        }
    }
    keyConnected.store (keyL != nullptr);

    engine.setParams (readParams());
    // pendingLatency is the latest value asked of the message thread. Comparing with it alone (not also with
    // getLatencySamples) keeps a quick on -> off from leaving the "on" value queued.
    if (engine.getLatency() != pendingLatency.load())
    {
        pendingLatency.store (engine.getLatency());
        triggerAsyncUpdate();
    }

    float* L = mainIn.getWritePointer (0);
    pushAnalyser (L, numCh >= 2 ? mainIn.getReadPointer (1) : L, keyL, keyR, total);
    if (numCh >= 2)
    {
        engine.process (L, mainIn.getWritePointer (1), keyL, keyR, total);
    }
    else
    {
        const int chunk = (int) scratchR.size();
        for (int s = 0; s < total; s += chunk)
        {
            const int n = juce::jmin (chunk, total - s);
            std::copy (L + s, L + s + n, scratchR.begin());
            engine.process (L + s, scratchR.data(), keyL ? keyL + s : nullptr, keyR ? keyR + s : nullptr, n);
        }
    }
    pushOutput (L, numCh >= 2 ? mainIn.getReadPointer (1) : L, total);

    auto publish = [] (Meter& m, const rc::BandDynamics& b)
    {
        m.gainDb.store ((float) b.gainDb());
        m.mainDb.store ((float) b.mainDb());
        m.keyDb.store ((float) b.keyDb());
    };
    const float pk = (float) engine.takeOutPeak(), lg = (float) engine.takeLimiterGain();
    if (pk > outPeak.load()) outPeak.store (pk);
    if (lg < limiterGain.load()) limiterGain.store (lg);
    publish (meters[0], engine.fullBand());
    for (int b = 0; b < 3; ++b) publish (meters[(size_t) b + 1], engine.band (b));
}

void RelativeCompProcessor::pushAnalyser (const float* L, const float* R, const float* kL, const float* kR, int n)
{
    if (! analyserOn.load (std::memory_order_relaxed)) return;
    int s1, n1, s2, n2;
    analyserFifo.prepareToWrite (n, s1, n1, s2, n2);   // drops what does not fit
    auto write = [&] (int start, int count, int offset)
    {
        for (int i = 0; i < count; ++i)
        {
            const int j = offset + i;
            fifoSelf[(size_t) (start + i)] = 0.5f * (L[j] + R[j]);
            fifoKey [(size_t) (start + i)] = kL ? 0.5f * (kL[j] + kR[j]) : 0.0f;
        }
    };
    write (s1, n1, 0);
    write (s2, n2, n1);
    analyserFifo.finishedWrite (n1 + n2);
}

void RelativeCompProcessor::pushOutput (const float* L, const float* R, int n)
{
    if (! analyserOn.load (std::memory_order_relaxed)) return;
    int s1, n1, s2, n2;
    outputFifo.prepareToWrite (n, s1, n1, s2, n2);     // drops what does not fit
    for (int i = 0; i < n1; ++i) fifoOut[(size_t) (s1 + i)] = 0.5f * (L[i] + R[i]);
    for (int i = 0; i < n2; ++i) fifoOut[(size_t) (s2 + i)] = 0.5f * (L[n1 + i] + R[n1 + i]);
    outputFifo.finishedWrite (n1 + n2);
}

int RelativeCompProcessor::pullOutput (float* out, int maxSamples)
{
    int s1, n1, s2, n2;
    outputFifo.prepareToRead (maxSamples, s1, n1, s2, n2);
    std::copy_n (fifoOut.begin() + s1, n1, out);
    std::copy_n (fifoOut.begin() + s2, n2, out + n1);
    outputFifo.finishedRead (n1 + n2);
    return n1 + n2;
}

int RelativeCompProcessor::pullAnalyser (float* self, float* key, int maxSamples)
{
    int s1, n1, s2, n2;
    analyserFifo.prepareToRead (maxSamples, s1, n1, s2, n2);
    std::copy_n (fifoSelf.begin() + s1, n1, self);
    std::copy_n (fifoKey.begin() + s1, n1, key);
    std::copy_n (fifoSelf.begin() + s2, n2, self + n1);
    std::copy_n (fifoKey.begin() + s2, n2, key + n1);
    analyserFifo.finishedRead (n1 + n2);
    return n1 + n2;
}

juce::AudioProcessorEditor* RelativeCompProcessor::createEditor()
{
    return new RelativeCompEditor (*this);
}

void RelativeCompProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void RelativeCompProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    ix::restoreState (apvts, data, sizeInBytes);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new RelativeCompProcessor();
}
