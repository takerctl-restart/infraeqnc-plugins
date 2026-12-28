#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "infraeqnc/ParamText.h"
#include "infraeqnc/State.h"

namespace
{
// UTF-8 literal to juce::String (a plain const char* is read as ASCII)
inline juce::String U (const char* s) { return juce::String (juce::CharPointer_UTF8 (s)); }
juce::String signedNum (double v, int decimals)
{
    if (std::abs (v) < 0.5 * std::pow (10.0, -decimals)) v = 0;
    return (v > 0 ? "+" : v < 0 ? U (u8"−") : "") + juce::String (std::abs (v), decimals);
}
} // namespace

juce::AudioProcessorValueTreeState::ParameterLayout FineTuneProcessor::createLayout()
{
    using Attr = juce::AudioParameterFloatAttributes;
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> ps;

    ps.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "ref", 1 }, "A4 Reference", juce::NormalisableRange<float> (400.0f, 480.0f, 0.01f), 440.0f,
        Attr().withStringFromValueFunction ([] (float v, int) { return juce::String (v, 2) + " Hz"; }).withValueFromStringFunction (ix::typedNumber)));
    ps.push_back (std::make_unique<juce::AudioParameterInt> (juce::ParameterID { "division", 1 }, "Division", ft::minDivision, ft::maxDivision, 12));
    ps.push_back (std::make_unique<juce::AudioParameterInt> (
        juce::ParameterID { "steps", 1 }, "Steps", -ft::maxSteps, ft::maxSteps, 0,
        juce::AudioParameterIntAttributes().withStringFromValueFunction ([] (int v, int) { return signedNum (v, 0); }).withValueFromStringFunction ([] (const juce::String& t) { return juce::roundToInt (ix::typedNumber (t)); })));
    ps.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "fine", 1 }, "Fine", juce::NormalisableRange<float> (-100.0f, 100.0f, 0.01f), 0.0f,
        Attr().withStringFromValueFunction ([] (float v, int) { return signedNum (v, 2) + U (u8" ¢"); }).withValueFromStringFunction (ix::typedNumber)));
    return { ps.begin(), ps.end() };
}

FineTuneProcessor::FineTuneProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "FineTune", createLayout())
{
    refHz    = apvts.getRawParameterValue ("ref");
    division = apvts.getRawParameterValue ("division");
    steps    = apvts.getRawParameterValue ("steps");
    fine     = apvts.getRawParameterValue ("fine");
    setLatencySamples (ft::Engine::frameSize (sampleRate.load()));   // hosts may ask before prepareToPlay
}

bool FineTuneProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo()) return false;
    return layouts.getMainInputChannelSet() == out;
}

ft::Params FineTuneProcessor::currentParams() const
{
    ft::Params p;
    p.refHz = refHz->load();
    p.division = juce::jlimit (ft::minDivision, ft::maxDivision, juce::roundToInt (division->load()));
    p.steps = juce::roundToInt (steps->load());
    p.fineCents = fine->load();
    return p;
}

void FineTuneProcessor::prepareToPlay (double fs, int samplesPerBlock)
{
    sampleRate.store (fs);
    engine.prepare (fs, getTotalNumOutputChannels(), samplesPerBlock);
    setLatencySamples (engine.latency());
}

void FineTuneProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    for (int c = getTotalNumInputChannels(); c < buffer.getNumChannels(); ++c) buffer.clear (c, 0, buffer.getNumSamples());
    engine.setCents (ft::totalCents (currentParams()));
    engine.process (buffer.getArrayOfWritePointers(), buffer.getNumChannels(), buffer.getNumSamples());
}

juce::AudioProcessorEditor* FineTuneProcessor::createEditor() { return new FineTuneEditor (*this); }

// State versions: 1 (no attribute) stored Division as an index into ft::commonDivisions; 2 stores the division itself.
static constexpr int stateVersion = 2;

void FineTuneProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    if (auto xml = apvts.copyState().createXml())
    {
        xml->setAttribute ("stateVersion", stateVersion);
        copyXmlToBinary (*xml, dest);
    }
}

void FineTuneProcessor::setStateInformation (const void* data, int size)
{
    ix::restoreState (apvts, data, size, [] (juce::XmlElement& xml) { upgradeState (xml); });
}

void FineTuneProcessor::upgradeState (juce::XmlElement& xml)
{
    if (xml.getIntAttribute ("stateVersion", 1) < 2)
        for (auto* e : xml.getChildWithTagNameIterator ("PARAM"))
            if (e->getStringAttribute ("id") == "division")
            {
                const int index = juce::jlimit (0, (int) ft::commonDivisions.size() - 1, juce::roundToInt (e->getDoubleAttribute ("value")));
                e->setAttribute ("value", ft::commonDivisions[(size_t) index]);
            }
    xml.setAttribute ("stateVersion", stateVersion);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new FineTuneProcessor(); }
