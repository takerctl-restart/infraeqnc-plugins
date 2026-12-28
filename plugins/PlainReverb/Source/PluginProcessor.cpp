#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "infraeqnc/ParamText.h"
#include "infraeqnc/State.h"

namespace {

// Note lengths for a synced pre-delay, in quarter notes
struct Note { const char* name; double quarters; };
constexpr Note kNotes[] = { { "1/64", 1.0 / 16 }, { "1/32T", 1.0 / 12 }, { "1/32", 1.0 / 8 }, { "1/16T", 1.0 / 6 },
                            { "1/16", 1.0 / 4 }, { "1/16D", 3.0 / 8 }, { "1/8T", 1.0 / 3 }, { "1/8", 1.0 / 2 } };
constexpr int kDefaultNote = 4;

constexpr int kDefaultPreset = 1;
std::vector<ix::FactoryPreset> factoryPresets()
{
    using namespace ParamId;
    return {
        { "Room", { { type, 0.0f }, { decay, 0.7f }, { preDelay, 0.0f }, { lowDecay, 1.1f }, { highDecay, 0.5f }, { highFreq, 6000.0f }, { rangeLow, 80.0f }, { rangeHigh, 20000.0f } } },
        { "Hall", {} }, // the defaults
        { "Plate", { { type, 2.0f }, { decay, 1.9f }, { preDelay, 0.0f }, { lowDecay, 0.8f }, { highDecay, 0.7f }, { highFreq, 8000.0f }, { rangeLow, 180.0f }, { rangeHigh, 20000.0f } } },
        { "Vast", { { type, 3.0f }, { decay, 9.0f }, { preDelay, 30.0f }, { lowDecay, 1.0f }, { highDecay, 0.45f }, { rangeLow, 150.0f }, { rangeHigh, 12000.0f } } },
        { "Drum Room", { { type, 0.0f }, { decay, 0.45f }, { size, 0.35f }, { preDelay, 0.0f }, { lowDecay, 0.8f }, { highDecay, 0.7f }, { highFreq, 7000.0f }, { rangeLow, 200.0f }, { rangeHigh, 14000.0f } } },
        { "Long Pad", { { type, 3.0f }, { decay, 16.0f }, { size, 0.6f }, { preDelay, 0.0f }, { modulation, 0.45f }, { lowDecay, 0.7f }, { lowFreq, 300.0f }, { highDecay, 0.4f }, { highFreq, 4000.0f }, { rangeLow, 200.0f }, { rangeHigh, 10000.0f }, { width, 1.2f }, { ducking, 0.35f } } },
    };
}

} // namespace

ReverbProcessor::ReverbProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      state(*this, nullptr, "Reverb", createLayout()), // the name of the trial version, so its songs still load
      // Mix depends on where the plugin sits (100 % on a send), and a held sound should not let go
      presets(state, kName, factoryPresets(), { ParamId::mix, ParamId::freeze }),
      currentProgram(kDefaultPreset)
{
    presets.setCurrentName(presets.factoryName(kDefaultPreset));
}

juce::AudioProcessorValueTreeState::ParameterLayout ReverbProcessor::createLayout()
{
    using namespace juce;
    using Attr = AudioParameterFloatAttributes;
    AudioProcessorValueTreeState::ParameterLayout layout;

    auto text = [](const char* label, std::function<String(float)> f) {
        return Attr().withLabel(label).withStringFromValueFunction([f](float v, int) { return f(v); })
            .withValueFromStringFunction(StringRef(label) == StringRef("%") ? ix::typedPercent : ix::typedNumber);
    };
    const auto hz = text("Hz", [](float v) { return v >= 1000.0f ? String(v / 1000.0f, 1) + " kHz" : String(roundToInt(v)) + " Hz"; });
    const auto percent = text("%", [](float v) { return String(roundToInt(v * 100.0f)) + " %"; });
    const auto seconds = text("s", [](float v) { return String(v, v < 1.0f ? 2 : 1) + " s"; });
    const auto ms = text("ms", [](float v) { return String(roundToInt(v)) + " ms"; });
    auto add = [&](const char* id, const char* name, NormalisableRange<float> range, float centre, float def, const Attr& attr) {
        if (centre > 0.0f)
            range.setSkewForCentre(centre);
        layout.add(std::make_unique<AudioParameterFloat>(ParameterID { id, 1 }, name, range, def, attr));
    };

    layout.add(std::make_unique<AudioParameterChoice>(ParameterID { ParamId::type, 1 }, "Type", StringArray { "Room", "Hall", "Plate", "Vast" }, 1));
    add(ParamId::decay, "Decay", { 0.2f, 30.0f, 0.01f }, 2.5f, 2.6f, seconds);
    add(ParamId::size, "Size", { 0.0f, 1.0f, 0.01f }, 0, 0.5f, percent);
    add(ParamId::preDelay, "Pre-Delay", { 0.0f, 500.0f, 1.0f }, 80.0f, 20.0f, ms);
    layout.add(std::make_unique<AudioParameterBool>(ParameterID { ParamId::preSync, 1 }, "Pre-Delay Sync", false));
    StringArray notes;
    for (const auto& n : kNotes)
        notes.add(n.name);
    layout.add(std::make_unique<AudioParameterChoice>(ParameterID { ParamId::preNote, 1 }, "Pre-Delay Note", notes, kDefaultNote));
    add(ParamId::diffusion, "Diffusion", { 0.0f, 1.0f, 0.01f }, 0, 1.0f, percent);
    add(ParamId::modulation, "Modulation", { 0.0f, 1.0f, 0.01f }, 0, 0.25f, percent);
    add(ParamId::lowDecay, "Low Decay", { 0.1f, 4.0f, 0.01f }, 1.0f, 1.2f, percent);
    add(ParamId::lowFreq, "Low Freq", { 50.0f, 1000.0f, 1.0f }, 220.0f, 250.0f, hz);
    add(ParamId::highDecay, "High Decay", { 0.05f, 2.0f, 0.01f }, 0.5f, 0.4f, percent);
    add(ParamId::highFreq, "High Freq", { 1000.0f, 16000.0f, 10.0f }, 4000.0f, 5000.0f, hz);
    add(ParamId::rangeLow, "Low Range", { 20.0f, 10000.0f, 1.0f }, 450.0f, 120.0f, hz);
    add(ParamId::rangeHigh, "High Range", { 40.0f, 20000.0f, 1.0f }, 900.0f, 16000.0f, hz);
    add(ParamId::width, "Width", { 0.0f, 1.5f, 0.01f }, 0, 1.0f, percent);
    add(ParamId::ducking, "Ducking", { 0.0f, 1.0f, 0.01f }, 0, 0.0f,
        text("%", [](float v) { return v < 0.005f ? String("Off") : String(roundToInt(v * 100.0f)) + " %"; }));
    add(ParamId::mix, "Mix", { 0.0f, 1.0f, 0.01f }, 0, 0.3f, percent);
    layout.add(std::make_unique<AudioParameterBool>(ParameterID { ParamId::freeze, 1 }, "Freeze", false));
    return layout;
}

bool ReverbProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto in = layouts.getMainInputChannelSet();
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo()
        && (in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo());
}

void ReverbProcessor::prepareToPlay(double sampleRate, int)
{
    engine.setParams(params(lastBpm));
    engine.prepare(sampleRate);
    rate.store(sampleRate);
}

double ReverbProcessor::getTailLengthSeconds() const
{
    // A held sound has no end (the format has a value of its own for that)
    if (value(ParamId::freeze) > 0.5f)
        return std::numeric_limits<double>::infinity();
    return value(ParamId::decay) * std::max({ 1.0f, value(ParamId::lowDecay), value(ParamId::highDecay) }) + 1.0;
}

reverb::Params ReverbProcessor::params(double bpm) const
{
    reverb::Params p;
    p.type = (reverb::Type) juce::jlimit(0, reverb::kNumTypes - 1, juce::roundToInt(value(ParamId::type)));
    p.decay = value(ParamId::decay);
    p.size = value(ParamId::size);
    p.preDelay = value(ParamId::preDelay) * 0.001;
    if (value(ParamId::preSync) > 0.5f)
        p.preDelay = kNotes[juce::jlimit(0, (int) std::size(kNotes) - 1, juce::roundToInt(value(ParamId::preNote)))].quarters * 60.0 / bpm;
    p.diffusion = value(ParamId::diffusion);
    p.modulation = value(ParamId::modulation);
    p.width = value(ParamId::width);
    p.lowRatio = value(ParamId::lowDecay);
    p.lowHz = value(ParamId::lowFreq);
    p.highRatio = value(ParamId::highDecay);
    p.highHz = value(ParamId::highFreq);
    p.rangeLowHz = value(ParamId::rangeLow);
    p.rangeHighHz = value(ParamId::rangeHigh);
    p.ducking = value(ParamId::ducking);
    p.mix = value(ParamId::mix);
    p.freeze = value(ParamId::freeze) > 0.5f;
    return p;
}

void ReverbProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    if (buffer.getNumChannels() < 2 || n <= 0)
        return; // the output is stereo in every layout this plugin accepts
    if (getTotalNumInputChannels() < 2)
        buffer.copyFrom(1, 0, buffer, 0, 0, n);
    if (auto* head = getPlayHead())
        if (const auto pos = head->getPosition())
            if (const auto bpm = pos->getBpm(); bpm.hasValue() && *bpm > 1.0)
                lastBpm = *bpm;
    engine.setParams(params(lastBpm));

    float* l = buffer.getWritePointer(0);
    float* r = buffer.getWritePointer(1);
    // A broken sample from the plugin before this one would circulate for ever: it counts as silence
    for (int i = 0; i < n; ++i)
    {
        for (float* x : { l + i, r + i })
            if (! (std::abs(*x) < 1.0e4f)) // also true for NaN
                *x = 0.0f;
        input.push(0.5f * (l[i] + r[i]));
    }
    engine.process(l, r, n);
    for (int i = 0; i < n; ++i)
        output.push(l[i], r[i]);
}

juce::AudioProcessorEditor* ReverbProcessor::createEditor() { return new ReverbEditor(*this); }

void ReverbProcessor::loadFactoryProgram(int index)
{
    if (! juce::isPositiveAndBelow(index, presets.numFactory()))
        return;
    currentProgram = index;
    presets.loadFactory(index);
    updateHostDisplay(ChangeDetails().withProgramChanged(true));
}

void ReverbProcessor::setCurrentProgram(int index)
{
    // Hosts may call this with the current program while restoring a session; reloading it then would overwrite
    // the restored settings
    if (index == currentProgram || ! juce::isPositiveAndBelow(index, presets.numFactory()))
        return;
    currentProgram = index;
    presets.loadFactory(index);
}

void ReverbProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    if (auto xml = state.copyState().createXml())
        copyXmlToBinary(*xml, destData);
}

void ReverbProcessor::setStateInformation(const void* data, int sizeInBytes) { ix::restoreState(state, data, sizeInBytes); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new ReverbProcessor(); }
