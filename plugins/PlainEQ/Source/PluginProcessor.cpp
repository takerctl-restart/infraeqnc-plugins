#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "infraeqnc/ParamText.h"
#include "infraeqnc/State.h"

namespace {

// Parameter values, in the order of eq::Type and eq::Place
constexpr float kLowCut = 0, kLowShelf = 1, kHighShelf = 3, kCentre = 1, kSides = 2;

std::vector<ix::FactoryPreset> factoryPresets()
{
    return {
        { "Default", {} }, // every point off
        { "Less Mud", { { "on1", 1.0f }, { "type1", kLowCut }, { "freq1", 70.0f }, { "on2", 1.0f }, { "freq2", 280.0f }, { "gain2", -4.0f }, { "q2", 1.1f } } },
        { "Soft S", { { "on1", 1.0f }, { "freq1", 7600.0f }, { "gain1", -11.0f }, { "q1", 0.9f }, { "place1", kCentre }, { "dynamic1", 1.0f }, { "threshold1", -36.0f }, { "release1", 60.0f } } },
        { "Air", { { "on1", 1.0f }, { "type1", kHighShelf }, { "freq1", 9000.0f }, { "gain1", 4.0f }, { "q1", 0.6f } } },
        { "Wide Air", { { "on1", 1.0f }, { "type1", kHighShelf }, { "freq1", 5000.0f }, { "gain1", 6.0f }, { "q1", 0.7f }, { "place1", kSides } } },
        { "Tight Low", { { "on1", 1.0f }, { "type1", kLowCut }, { "freq1", 140.0f }, { "slope1", 3.0f }, { "place1", kSides }, { "on2", 1.0f }, { "type2", kLowShelf }, { "freq2", 90.0f }, { "gain2", 2.0f }, { "q2", 0.7f } } },
    };
}

juce::String decibels(float v)
{
    const auto s = juce::String(std::abs(v), 1);
    return (s == "0.0" ? "" : v < 0.0f ? "-" : "+") + s + " dB";
}

} // namespace

eq::Point PointParams::get() const
{
    eq::Point p;
    p.on = isOn(on);
    p.type = (eq::Type) juce::jlimit(0, 4, juce::roundToInt(plain(type)));
    p.hz = plain(hz);
    p.gainDb = plain(gain);
    p.q = plain(q);
    p.order = eq::kOrders[(size_t) juce::jlimit(0, (int) eq::kOrders.size() - 1, juce::roundToInt(plain(slope)))];
    p.place = (eq::Place) juce::jlimit(0, 2, juce::roundToInt(plain(place)));
    p.dynamic = isOn(dynamic);
    p.thresholdDb = plain(threshold);
    p.releaseMs = plain(release);
    return p;
}

EqProcessor::EqProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      state(*this, nullptr, "PlainEQ", createLayout()),
      presets(state, kName, factoryPresets())
{
    for (int i = 0; i < eq::kPoints; ++i)
    {
        auto get = [&](const char* id) { return state.getParameter(id + juce::String(i + 1)); };
        points[(size_t) i] = { get("on"), get("type"), get("freq"), get("gain"), get("q"), get("slope"), get("place"), get("dynamic"), get("threshold"), get("release") };
    }
    presets.setCurrentName(presets.factoryName(0));
}

juce::AudioProcessorValueTreeState::ParameterLayout EqProcessor::createLayout()
{
    using namespace juce;
    using Attr = AudioParameterFloatAttributes;
    AudioProcessorValueTreeState::ParameterLayout layout;
    auto text = [](const char* label, String (*f)(float)) {
        return Attr().withLabel(label).withStringFromValueFunction([f](float v, int) { return f(v); }).withValueFromStringFunction(ix::typedNumber);
    };
    const auto hz = text("Hz", [](float v) { return v >= 1000.0f ? String(v / 1000.0f, v >= 9995.0f ? 1 : 2) + " kHz" : String(roundToInt(v)) + " Hz"; });
    const auto dB = text("dB", decibels);
    const auto ms = text("ms", [](float v) { return String(roundToInt(v)) + " ms"; });
    const auto plain = text("", [](float v) { return String(v, v < 9.995f ? 2 : 1); });
    auto even = [](float low, float high) { // even steps in octaves
        return NormalisableRange<float>(low, high, [](float a, float b, float n) { return a * std::pow(b / a, n); },
                                        [](float a, float b, float v) { return std::log(v / a) / std::log(b / a); },
                                        [](float a, float b, float v) { return jlimit(a, b, v); });
    };

    for (int i = 1; i <= eq::kPoints; ++i)
    {
        const String n(i);
        auto id = [&](const char* name) { return ParameterID { name + n, 1 }; };
        auto number = [&](const char* name, const char* title, NormalisableRange<float> range, float def, const Attr& a) {
            layout.add(std::make_unique<AudioParameterFloat>(id(name), n + " " + title, range, def, a));
        };
        auto choice = [&](const char* name, const char* title, const StringArray& names, int def) {
            layout.add(std::make_unique<AudioParameterChoice>(id(name), n + " " + title, names, def));
        };
        layout.add(std::make_unique<AudioParameterBool>(id("on"), n + " On", false));
        choice("type", "Type", { "Low Cut", "Low Shelf", "Bell", "High Shelf", "High Cut" }, 2);
        number("freq", "Freq", even((float) eq::kMinHz, (float) eq::kMaxHz), jmin(12000.0f, 100.0f * (float) (1 << (i - 1))), hz);
        number("gain", "Gain", { -(float) eq::kMaxGain, (float) eq::kMaxGain, 0.1f }, 0.0f, dB);
        number("q", "Q", even((float) eq::kMinQ, (float) eq::kMaxQ), 1.0f, plain);
        choice("slope", "Slope", { "6 dB/oct", "12 dB/oct", "18 dB/oct", "24 dB/oct", "36 dB/oct", "48 dB/oct" }, 1);
        choice("place", "Place", { "All", "Center", "Sides" }, 0);
        layout.add(std::make_unique<AudioParameterBool>(id("dynamic"), n + " Dynamic", false));
        number("threshold", "Threshold", { -60.0f, 0.0f, 0.1f }, -30.0f, dB);
        number("release", "Release", even(20.0f, 1000.0f), 120.0f, ms);
    }
    layout.add(std::make_unique<AudioParameterFloat>(ParameterID { ParamId::output, 1 }, "Output",
                                                     NormalisableRange<float>(-(float) eq::kMaxGain, (float) eq::kMaxGain, 0.1f), 0.0f, dB));
    return layout;
}

bool EqProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto in = layouts.getMainInputChannelSet();
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo()
        && (in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo());
}

eq::Params EqProcessor::params() const
{
    eq::Params p;
    for (size_t i = 0; i < p.points.size(); ++i)
        p.points[i] = points[i].get();
    p.outputDb = state.getRawParameterValue(ParamId::output)->load();
    p.listen = listen.load();
    return p;
}

void EqProcessor::prepareToPlay(double sampleRate, int)
{
    engine.setParams(params());
    engine.prepare(sampleRate);
}

void EqProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    if (buffer.getNumChannels() < 2 || n <= 0)
        return; // the output is stereo in every layout this plugin accepts
    if (getTotalNumInputChannels() < 2)
        buffer.copyFrom(1, 0, buffer, 0, 0, n);
    engine.setParams(params());
    float* l = buffer.getWritePointer(0);
    float* r = buffer.getWritePointer(1);
    // A broken sample from the plugin before this one would stay in the filters for good: it counts as silence
    for (int i = 0; i < n; ++i)
        for (float* x : { l + i, r + i })
            if (! (std::abs(*x) < 1.0e4f)) // also true for NaN
                *x = 0.0f;
    for (int i = 0; i < n; ++i)
        before.push(l[i], r[i]);
    engine.process(l, r, n);
    for (int i = 0; i < n; ++i)
        after.push(l[i], r[i]);
    for (int i = 0; i < eq::kPoints; ++i)
    {
        gainNow[(size_t) i].store((float) engine.activeGain(i), std::memory_order_relaxed);
        levelNow[(size_t) i].store((float) engine.levelDb(i), std::memory_order_relaxed);
    }
}

juce::AudioProcessorEditor* EqProcessor::createEditor() { return new EqEditor(*this); }

void EqProcessor::loadFactoryProgram(int index)
{
    if (! juce::isPositiveAndBelow(index, presets.numFactory()))
        return;
    currentProgram = index;
    presets.loadFactory(index);
    updateHostDisplay(ChangeDetails().withProgramChanged(true));
}

void EqProcessor::setCurrentProgram(int index)
{
    // Hosts may call this with the current program while restoring a session; reloading it then would overwrite
    // the restored settings
    if (index == currentProgram || ! juce::isPositiveAndBelow(index, presets.numFactory()))
        return;
    currentProgram = index;
    presets.loadFactory(index);
}

void EqProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    if (auto xml = state.copyState().createXml())
        copyXmlToBinary(*xml, destData);
}

void EqProcessor::setStateInformation(const void* data, int sizeInBytes) { ix::restoreState(state, data, sizeInBytes); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new EqProcessor(); }
