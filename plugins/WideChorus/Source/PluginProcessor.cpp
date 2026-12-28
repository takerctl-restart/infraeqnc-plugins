#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "infraeqnc/ParamText.h"
#include "infraeqnc/State.h"

namespace
{
using APF  = juce::AudioParameterFloat;
using APB  = juce::AudioParameterBool;
using Attr = juce::AudioParameterFloatAttributes;

juce::NormalisableRange<float> skewed (float lo, float hi, float centre)
{
    juce::NormalisableRange<float> r (lo, hi);
    r.setSkewForCentre (centre);
    return r;
}

Attr withText (std::function<juce::String (float)> f, std::function<float (const juce::String&)> read = ix::typedNumber)
{
    return Attr().withStringFromValueFunction ([f] (float v, int) { return f (v); }).withValueFromStringFunction (read);
}

juce::String hzText (float v)
{
    return v >= 1000.0f ? juce::String (v / 1000.0f, 2) + " kHz" : juce::String (juce::roundToInt (v)) + " Hz";
}
juce::String pctText (float v) { return juce::String (juce::roundToInt (v * 100.0f)) + " %"; }
juce::String msText  (float v) { return juce::String (v, 1) + " ms"; }
} // namespace

juce::AudioProcessorValueTreeState::ParameterLayout WideChorusProcessor::createLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> ps;
    const wc::Params d;

    ps.push_back (std::make_unique<APB> (juce::ParameterID { "wideOn", 1 }, "Wide On", d.wideOn));
    ps.push_back (std::make_unique<APF> (juce::ParameterID { "width", 1 }, "Width",
                                         juce::NormalisableRange<float> (0.0f, 1.0f), d.width, withText (pctText, ix::typedPercent)));
    ps.push_back (std::make_unique<APF> (juce::ParameterID { "monoBelow", 1 }, "Mono Below",
                                         skewed (20.0f, 3000.0f, 300.0f), d.monoBelowHz, withText (hzText)));
    ps.push_back (std::make_unique<APF> (juce::ParameterID { "sideTone", 1 }, "Side Tone",
                                         skewed (1000.0f, 20000.0f, 6000.0f), d.sideToneHz, withText (hzText)));

    ps.push_back (std::make_unique<APB> (juce::ParameterID { "chorusOn", 1 }, "Chorus On", d.chorusOn));
    ps.push_back (std::make_unique<APF> (juce::ParameterID { "rate", 1 }, "Rate",
                                         skewed (0.05f, 5.0f, 0.8f), d.rateHz,
                                         withText ([] (float v) { return juce::String (v, 2) + " Hz"; })));
    ps.push_back (std::make_unique<APF> (juce::ParameterID { "depth", 1 }, "Depth",
                                         juce::NormalisableRange<float> (0.0f, 1.0f), d.depth, withText (pctText, ix::typedPercent)));
    ps.push_back (std::make_unique<APF> (juce::ParameterID { "delay", 1 }, "Delay",
                                         juce::NormalisableRange<float> (5.0f, 40.0f), d.delayMs, withText (msText)));
    ps.push_back (std::make_unique<APF> (juce::ParameterID { "mix", 1 }, "Mix",
                                         juce::NormalisableRange<float> (0.0f, 1.0f), d.mix, withText (pctText, ix::typedPercent)));

    ps.push_back (std::make_unique<APF> (juce::ParameterID { "output", 1 }, "Output",
                                         juce::NormalisableRange<float> (-24.0f, 12.0f), d.outputDb,
                                         withText ([] (float v) { return juce::String (v, 1) + " dB"; })));

    return { ps.begin(), ps.end() };
}

WideChorusProcessor::WideChorusProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "WideChorus", createLayout())
{
    p.wideOn    = apvts.getRawParameterValue ("wideOn");
    p.width     = apvts.getRawParameterValue ("width");
    p.monoBelow = apvts.getRawParameterValue ("monoBelow");
    p.sideTone  = apvts.getRawParameterValue ("sideTone");
    p.chorusOn  = apvts.getRawParameterValue ("chorusOn");
    p.rate      = apvts.getRawParameterValue ("rate");
    p.depth     = apvts.getRawParameterValue ("depth");
    p.delay     = apvts.getRawParameterValue ("delay");
    p.mix       = apvts.getRawParameterValue ("mix");
    p.output    = apvts.getRawParameterValue ("output");

    // Hosts may ask for the latency before prepareToPlay; report the value at 48 kHz until then
    engine.prepare (48000.0);
    setLatencySamples (engine.getLatency());
}

bool WideChorusProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto in  = layouts.getMainInputChannelSet();
    const auto out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo()
        && (in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo());
}

wc::Params WideChorusProcessor::readParams() const
{
    wc::Params r;
    r.wideOn      = p.wideOn->load() > 0.5f;
    r.width       = p.width->load();
    r.monoBelowHz = p.monoBelow->load();
    r.sideToneHz  = p.sideTone->load();
    r.chorusOn    = p.chorusOn->load() > 0.5f;
    r.rateHz      = p.rate->load();
    r.depth       = p.depth->load();
    r.delayMs     = p.delay->load();
    r.mix         = p.mix->load();
    r.outputDb    = p.output->load();
    return r;
}

void WideChorusProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    const auto size = (size_t) juce::jmax (512, samplesPerBlock);
    left.assign (size, 0.0f);
    right.assign (size, 0.0f);

    engine.prepare (sampleRate);
    engine.setParams (readParams());

    meterLL = meterRR = meterLR = 0.0;
    meterCoeff = std::exp (-1.0 / (0.3 * sampleRate)); // ~300 ms integration
    setLatencySamples (engine.getLatency());
}

void WideChorusProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int numIn  = getTotalNumInputChannels();
    const int total  = buffer.getNumSamples();
    if (buffer.getNumChannels() < 2 || numIn < 1)
        return;

    engine.setParams (readParams());

    float* outL = buffer.getWritePointer (0);
    float* outR = buffer.getWritePointer (1);
    const float* inL = buffer.getReadPointer (0);
    const float* inR = numIn >= 2 ? buffer.getReadPointer (1) : inL; // mono input: L == R

    const int chunkMax = (int) left.size();
    for (int start = 0; start < total; start += chunkMax)
    {
        const int n = juce::jmin (chunkMax, total - start);

        engine.process (inL + start, inR + start, left.data(), right.data(), n);

        for (int i = 0; i < n; ++i)
        {
            const double l = left[(size_t) i], r = right[(size_t) i];
            meterLL = meterCoeff * meterLL + l * l;
            meterRR = meterCoeff * meterRR + r * r;
            meterLR = meterCoeff * meterLR + l * r;
            scope.push ((float) l, (float) r);
            outL[start + i] = left[(size_t) i];
            outR[start + i] = right[(size_t) i];
        }
    }

    constexpr double eps = 1e-12;
    const double denom = std::sqrt (meterLL * meterRR);
    correlation.store (denom > eps ? (float) (meterLR / denom) : 1.0f);
    balanceDb.store ((meterLL > eps || meterRR > eps)
                         ? (float) (10.0 * std::log10 ((meterLL + eps) / (meterRR + eps)))
                         : 0.0f);
}

juce::AudioProcessorEditor* WideChorusProcessor::createEditor()
{
    return new WideChorusEditor (*this);
}

void WideChorusProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void WideChorusProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    ix::restoreState (apvts, data, sizeInBytes);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new WideChorusProcessor();
}
