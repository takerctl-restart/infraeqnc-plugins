#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "infraeqnc/State.h"

namespace {

constexpr int noteIndex(std::string_view name)
{
    for (int i = 0; i < (int) std::size(kNotes); ++i)
        if (name == kNotes[i].name)
            return i;
    return -1;
}

std::vector<ix::FactoryPreset> factoryPresets()
{
    using namespace ParamId;
    constexpr auto note = [](const char* name) { return (float) noteIndex(name); };
    return {
        { "Echo", {} }, // the defaults
        { "Ping-Pong", { { routing, 1.0f }, { noteL, note("1/8") }, { feedback, 0.6f } } },
        { "Swing", { { routing, 1.0f }, { link, 0.0f }, { noteL, note("1/8D") }, { noteR, note("1/8") }, { feedback, 0.65f } } },
        { "Slapback", { { character, 1.0f }, { sync, 0.0f }, { timeL, 110.0f }, { feedback, 0.12f }, { drive, 0.4f }, { wobble, 0.1f }, { rangeLow, 120.0f }, { rangeHigh, 6000.0f } } },
        { "Worn Tape", { { character, 1.0f }, { feedback, 0.7f }, { smear, 0.35f }, { drive, 0.6f }, { wobble, 0.4f }, { rangeLow, 140.0f }, { rangeHigh, 5200.0f }, { ducking, 0.4f } } },
        { "Cloud", { { routing, 1.0f }, { link, 0.0f }, { noteL, note("1/4") }, { noteR, note("1/8D") }, { feedback, 0.8f }, { smear, 1.0f }, { rangeLow, 200.0f }, { rangeHigh, 6000.0f }, { ducking, 0.3f } } },
    };
}

} // namespace

DelayProcessor::DelayProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      state(*this, nullptr, "PlainDelay", createLayout()),
      presets(state, kName, factoryPresets(), { ParamId::mix }) // Mix depends on where the plugin sits (100 % on a send)
{
    presets.setCurrentName(presets.factoryName(0));
}

juce::AudioProcessorValueTreeState::ParameterLayout DelayProcessor::createLayout()
{
    using namespace juce;
    using Attr = AudioParameterFloatAttributes;
    AudioProcessorValueTreeState::ParameterLayout layout;

    auto text = [](const char* label, std::function<String(float)> f) {
        return Attr().withLabel(label).withStringFromValueFunction([f](float v, int) { return f(v); });
    };
    // What a host's own text field sends back: "8.0 kHz" and "50 %" in the units shown, not in those stored
    const auto fromHz = [](const String& s) { return s.getFloatValue() * (s.containsIgnoreCase("k") ? 1000.0f : 1.0f); };
    const auto fromPercent = [](const String& s) { return s.getFloatValue() * 0.01f; };
    const auto hz = text("Hz", [](float v) { return v >= 1000.0f ? String(v / 1000.0f, 1) + " kHz" : String(roundToInt(v)) + " Hz"; }).withValueFromStringFunction(fromHz);
    const auto percent = text("%", [](float v) { return String(roundToInt(v * 100.0f)) + " %"; }).withValueFromStringFunction(fromPercent);
    const auto ms = text("ms", [](float v) { return String(roundToInt(v)) + " ms"; });
    auto add = [&](const char* id, const char* name, NormalisableRange<float> range, float centre, float def, const Attr& attr) {
        if (centre > 0.0f)
            range.setSkewForCentre(centre);
        layout.add(std::make_unique<AudioParameterFloat>(ParameterID { id, 1 }, name, range, def, attr));
    };
    auto choice = [&](const char* id, const char* name, const StringArray& names, int def) {
        layout.add(std::make_unique<AudioParameterChoice>(ParameterID { id, 1 }, name, names, def));
    };
    StringArray notes;
    for (const auto& n : kNotes)
        notes.add(n.name);

    choice(ParamId::routing, "Routing", { "Stereo", "Ping-Pong" }, 0);
    choice(ParamId::character, "Character", { "Clean", "Tape" }, 0);
    add(ParamId::timeL, "Time L", { 1.0f, 3000.0f, 1.0f }, 300.0f, 375.0f, ms);
    add(ParamId::timeR, "Time R", { 1.0f, 3000.0f, 1.0f }, 300.0f, 250.0f, ms);
    choice(ParamId::noteL, "Note L", notes, noteIndex("1/8D"));
    choice(ParamId::noteR, "Note R", notes, noteIndex("1/8"));
    layout.add(std::make_unique<AudioParameterBool>(ParameterID { ParamId::link, 1 }, "Link", true));
    layout.add(std::make_unique<AudioParameterBool>(ParameterID { ParamId::sync, 1 }, "Sync", true));
    add(ParamId::feedback, "Feedback", { 0.0f, 1.2f, 0.01f }, 0, 0.45f, percent);
    add(ParamId::smear, "Smear", { 0.0f, 1.0f, 0.01f }, 0, 0.0f, percent);
    add(ParamId::drive, "Drive", { 0.0f, 1.0f, 0.01f }, 0, 0.35f, percent);
    add(ParamId::wobble, "Wobble", { 0.0f, 1.0f, 0.01f }, 0, 0.3f, percent);
    add(ParamId::rangeLow, "Low Range", { 20.0f, 10000.0f, 1.0f }, 450.0f, 100.0f, hz);
    add(ParamId::rangeHigh, "High Range", { 40.0f, 20000.0f, 1.0f }, 900.0f, 8000.0f, hz);
    add(ParamId::width, "Width", { 0.0f, 1.0f, 0.01f }, 0, 1.0f, percent);
    add(ParamId::ducking, "Ducking", { 0.0f, 1.0f, 0.01f }, 0, 0.0f,
        text("%", [](float v) { return v < 0.005f ? String("Off") : String(roundToInt(v * 100.0f)) + " %"; }).withValueFromStringFunction(fromPercent));
    add(ParamId::mix, "Mix", { 0.0f, 1.0f, 0.01f }, 0, 0.3f, percent);
    return layout;
}

bool DelayProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto in = layouts.getMainInputChannelSet();
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo()
        && (in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo());
}

void DelayProcessor::prepareToPlay(double sampleRate, int)
{
    engine.setParams(params(bpm.load()));
    engine.prepare(sampleRate);
    peakLeft = peakEvery = juce::jmax(1, juce::roundToInt(sampleRate / LevelHistory::perSecond));
    peakL = peakR = 0.0f;
}

double DelayProcessor::getTailLengthSeconds() const
{
    const auto p = params(bpm.load());
    if (p.feedback > 0.995) // it never ends
        return std::numeric_limits<double>::infinity();
    // Down to -60 dB, and the last repeat itself
    const double repeats = p.feedback > 0.001 ? std::log(0.001) / std::log(p.feedback) : 0.0;
    return juce::jmax(p.timeL, p.timeR) * (repeats + 1.0) + 0.2;
}

delay::Params DelayProcessor::params(double tempo) const
{
    delay::Params p;
    p.routing = value(ParamId::routing) > 0.5f ? delay::Routing::pingPong : delay::Routing::stereo;
    p.character = value(ParamId::character) > 0.5f ? delay::Character::tape : delay::Character::clean;
    const bool sync = value(ParamId::sync) > 0.5f;
    auto time = [&](const char* free, const char* note) {
        return sync ? delay::noteSeconds(juce::roundToInt(value(note)), tempo) : value(free) * 0.001;
    };
    p.timeL = time(ParamId::timeL, ParamId::noteL);
    p.timeR = value(ParamId::link) > 0.5f ? p.timeL : time(ParamId::timeR, ParamId::noteR);
    p.feedback = value(ParamId::feedback);
    p.smear = value(ParamId::smear);
    p.drive = value(ParamId::drive);
    p.wobble = value(ParamId::wobble);
    p.rangeLowHz = value(ParamId::rangeLow);
    p.rangeHighHz = value(ParamId::rangeHigh);
    p.width = value(ParamId::width);
    p.ducking = value(ParamId::ducking);
    p.mix = value(ParamId::mix);
    return p;
}

void DelayProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    if (buffer.getNumChannels() < 2 || n <= 0)
        return; // the output is stereo in every layout this plugin accepts
    if (getTotalNumInputChannels() < 2)
        buffer.copyFrom(1, 0, buffer, 0, 0, n);
    if (auto* head = getPlayHead())
        if (const auto pos = head->getPosition())
            if (const auto tempo = pos->getBpm(); tempo.hasValue() && *tempo > 1.0 && *tempo < 10000.0)
                bpm.store(*tempo); // anything else is no tempo
    engine.setParams(params(bpm.load()));

    float* l = buffer.getWritePointer(0);
    float* r = buffer.getWritePointer(1);
    // A broken sample from the plugin before this one would circulate for ever: it counts as silence
    for (int i = 0; i < n; ++i)
    {
        for (float* x : { l + i, r + i })
            if (! (std::abs(*x) < 1.0e4f)) // also true for NaN
                *x = 0.0f;
        peakL = juce::jmax(peakL, std::abs(l[i]));
        peakR = juce::jmax(peakR, std::abs(r[i]));
        if (--peakLeft <= 0)
        {
            levels.push(peakL, peakR);
            peakL = peakR = 0.0f;
            peakLeft = peakEvery;
        }
    }
    engine.process(l, r, n);
}

juce::AudioProcessorEditor* DelayProcessor::createEditor() { return new DelayEditor(*this); }

void DelayProcessor::loadFactoryProgram(int index)
{
    if (! juce::isPositiveAndBelow(index, presets.numFactory()))
        return;
    currentProgram = index;
    presets.loadFactory(index);
    updateHostDisplay(ChangeDetails().withProgramChanged(true));
}

void DelayProcessor::setCurrentProgram(int index)
{
    // Hosts may call this with the current program while restoring a session; reloading it then would overwrite
    // the restored settings
    if (index == currentProgram || ! juce::isPositiveAndBelow(index, presets.numFactory()))
        return;
    currentProgram = index;
    presets.loadFactory(index);
}

void DelayProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    if (auto xml = state.copyState().createXml())
        copyXmlToBinary(*xml, destData);
}

void DelayProcessor::setStateInformation(const void* data, int sizeInBytes) { ix::restoreState(state, data, sizeInBytes); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new DelayProcessor(); }
