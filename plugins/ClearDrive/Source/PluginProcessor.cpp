#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "infraeqnc/ParamText.h"
#include "infraeqnc/State.h"

ClearDriveProcessor::ClearDriveProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      state(*this, nullptr, "ClearDrive", createLayout())
{
    // Hosts may ask for the latency before prepareToPlay; report the value at 48 kHz until then
    engine.prepare(48000.0);
    setLatencySamples(engine.latencySamples());
}

juce::AudioProcessorValueTreeState::ParameterLayout ClearDriveProcessor::createLayout()
{
    using namespace juce;
    using P = AudioParameterFloat;
    AudioProcessorValueTreeState::ParameterLayout layout;
    const drive::Params d;

    auto unit = [](const char* suffix, int decimals) {
        return AudioParameterFloatAttributes().withLabel(suffix).withStringFromValueFunction(
            [suffix, decimals](float v, int) { return String(v, decimals) + " " + suffix; });
    };
    auto hz = [] {
        return AudioParameterFloatAttributes().withLabel("Hz").withStringFromValueFunction([](float v, int) {
            return v >= 1000.0f ? String(v / 1000.0f, 1) + " kHz" : String(roundToInt(v)) + " Hz";
        }).withValueFromStringFunction(ix::typedNumber);
    };
    auto percent = [] {
        return AudioParameterFloatAttributes().withLabel("%").withStringFromValueFunction(
            [](float v, int) { return String(roundToInt(v * 100.0f)) + " %"; }).withValueFromStringFunction(ix::typedPercent);
    };
    auto add = [&](const char* id, const char* name, NormalisableRange<float> range, double def,
                   AudioParameterFloatAttributes attr) {
        layout.add(std::make_unique<P>(ParameterID { id, 1 }, name, range, (float) def, attr));
    };

    NormalisableRange<float> tight(40.0f, 250.0f, 1.0f);
    tight.setSkewForCentre(100.0f);
    NormalisableRange<float> hiCut(6000.0f, 16000.0f, 10.0f);
    hiCut.setSkewForCentre(10000.0f);

    add(ParamId::gain, "Gain", { 0.0f, 66.0f, 0.1f }, d.gainDb, unit("dB", 1));
    add(ParamId::tight, "Tight", tight, d.tightHz, hz());
    add(ParamId::low, "Low Drive", { -24.0f, 12.0f, 0.1f }, d.lowDb, unit("dB", 1));
    add(ParamId::mid, "Mid Drive", { -24.0f, 12.0f, 0.1f }, d.midDb, unit("dB", 1));
    add(ParamId::high, "High Drive", { -24.0f, 12.0f, 0.1f }, d.highDb, unit("dB", 1));
    add(ParamId::harmonics, "Harmonics", { 0.0f, 1.0f, 0.01f }, d.harmonics, percent());
    add(ParamId::mud, "Mud 300", { -8.0f, 0.0f, 0.1f }, d.mudDb, unit("dB", 1));
    add(ParamId::presence, "Presence 4k", { -6.0f, 6.0f, 0.1f }, d.presenceDb, unit("dB", 1));
    add(ParamId::lead, "Lead Boost", { 0.0f, 12.0f, 0.1f }, d.leadDb, unit("dB", 1));
    NormalisableRange<float> leadFreq(1000.0f, 4000.0f, 10.0f);
    leadFreq.setSkewForCentre(2000.0f);
    add(ParamId::leadFreq, "Lead Freq", leadFreq, d.leadHz, hz());
    add(ParamId::hiCut, "Hi-Cut", hiCut, d.hiCutHz, hz());
    add(ParamId::air, "Air 12k", { 0.0f, 6.0f, 0.1f }, d.airDb, unit("dB", 1));
    layout.add(std::make_unique<AudioParameterBool>(ParameterID { ParamId::cab, 1 }, "Cab", d.cab));
    add(ParamId::width, "Width", { 0.0f, 1.0f, 0.01f }, d.width, percent());
    add(ParamId::gate, "Gate", { -80.0f, -30.0f, 0.1f }, d.gateDb,
        AudioParameterFloatAttributes().withLabel("dB").withStringFromValueFunction([](float v, int) {
            return v <= (float) drive::kGateOffDb ? String("Off") : String(v, 1) + " dB";
        }).withValueFromStringFunction(ix::typedNumberOr("off", (float) drive::kGateOffDb)));
    add(ParamId::output, "Output", { -24.0f, 12.0f, 0.1f }, d.outputDb, unit("dB", 1));
    return layout;
}

bool ClearDriveProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto in = layouts.getMainInputChannelSet();
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo()
        && (in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo());
}

void ClearDriveProcessor::prepareToPlay(double sampleRate, int)
{
    engine.prepare(sampleRate);
    setLatencySamples(engine.latencySamples());
    outputRate.store(sampleRate);
}

void ClearDriveProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    if (buffer.getNumChannels() < 2 || buffer.getNumSamples() <= 0)
        return; // the output is stereo in every layout this plugin accepts

    drive::Params p;
    p.gainDb = value(ParamId::gain);
    p.tightHz = value(ParamId::tight);
    p.lowDb = value(ParamId::low);
    p.midDb = value(ParamId::mid);
    p.highDb = value(ParamId::high);
    p.harmonics = value(ParamId::harmonics);
    p.mudDb = value(ParamId::mud);
    p.presenceDb = value(ParamId::presence);
    p.leadDb = value(ParamId::lead);
    p.leadHz = value(ParamId::leadFreq);
    p.hiCutHz = value(ParamId::hiCut);
    p.airDb = value(ParamId::air);
    p.cab = value(ParamId::cab) > 0.5f;
    p.width = value(ParamId::width);
    p.gateDb = value(ParamId::gate);
    p.outputDb = value(ParamId::output);
    engine.setParams(p);

    const bool monoIn = getTotalNumInputChannels() < 2;
    const float* inL = buffer.getReadPointer(0);
    const float* inR = monoIn ? nullptr : buffer.getReadPointer(1);
    engine.process(inL, inR, buffer.getWritePointer(0), buffer.getWritePointer(1), buffer.getNumSamples());
    const float* l = buffer.getReadPointer(0);
    const float* r = buffer.getReadPointer(1);
    for (int i = 0; i < buffer.getNumSamples(); ++i)
        output.push(l[i], r[i]);
}

juce::AudioProcessorEditor* ClearDriveProcessor::createEditor() { return new ClearDriveEditor(*this); }

void ClearDriveProcessor::loadFactoryProgram(int index)
{
    if (!juce::isPositiveAndBelow(index, presets.numFactory()))
        return;
    currentProgram = index;
    presets.loadFactory(index);
    updateHostDisplay(ChangeDetails().withProgramChanged(true));
}

void ClearDriveProcessor::setCurrentProgram(int index)
{
    // Hosts may call this with the current program while restoring a session;
    // reloading it then would overwrite the restored settings.
    if (index == currentProgram || !juce::isPositiveAndBelow(index, presets.numFactory()))
        return;
    currentProgram = index;
    presets.loadFactory(index);
}

void ClearDriveProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    if (auto xml = state.copyState().createXml())
        copyXmlToBinary(*xml, destData);
}

void ClearDriveProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    ix::restoreState (state, data, sizeInBytes);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new ClearDriveProcessor(); }
