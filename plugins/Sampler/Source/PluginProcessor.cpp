#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "infraeqnc/State.h"

const juce::Identifier SamplerProcessor::kFileProperty { "instrument" };

juce::AudioProcessorValueTreeState::ParameterLayout SamplerProcessor::createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;
    layout.add(std::make_unique<AudioParameterFloat>(
        ParameterID { ParamId::output, 1 }, "Output", NormalisableRange<float>(-48.0f, 12.0f, 0.1f), 0.0f,
        AudioParameterFloatAttributes().withLabel("dB").withStringFromValueFunction(
            [](float v, int) { return String(v, 1) + " dB"; })));
    return layout;
}

SamplerProcessor::SamplerProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      state(*this, nullptr, "Sampler", createLayout())
{
}

bool SamplerProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void SamplerProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    std::lock_guard<std::mutex> lock(synthLock);
    rate = sampleRate;
    maxBlock = std::max(1, samplesPerBlock);
    synth.setSampleRate((float) sampleRate);
    synth.setSamplesPerBlock(maxBlock);
    keyboardState.reset();
}

void SamplerProcessor::reset()
{
    std::lock_guard<std::mutex> lock(synthLock);
    synth.allSoundOff();
}

bool SamplerProcessor::loadInstrument(const juce::File& file)
{
    bool ok = false;
    {
        std::lock_guard<std::mutex> lock(synthLock);
        ok = file.existsAsFile() && synth.loadSfzFile(file.getFullPathName().toStdString());
        regions.store(ok ? synth.getNumRegions() : 0);
    }
    // A file that is missing now keeps its path, so the project finds it again once the file is back
    state.state.setProperty(kFileProperty, file.getFullPathName(), nullptr);
    return ok;
}

void SamplerProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    buffer.clear();
    if (buffer.getNumChannels() < 2 || n <= 0)
        return;
    keyboardState.processNextMidiBuffer(midi, 0, n, true);

    // While an instrument loads, the block stays silent rather than waiting for it
    std::unique_lock<std::mutex> lock(synthLock, std::try_to_lock);
    if (!lock.owns_lock())
        return;

    for (const auto m : midi)
    {
        const auto& msg = m.getMessage();
        const int at = juce::jlimit(0, n - 1, m.samplePosition);
        if (msg.isNoteOn())
            synth.hdNoteOn(at, msg.getNoteNumber(), msg.getFloatVelocity());
        else if (msg.isNoteOff())
            synth.hdNoteOff(at, msg.getNoteNumber(), msg.getFloatVelocity());
        else if (msg.isController())
            synth.cc(at, msg.getControllerNumber(), msg.getControllerValue());
        else if (msg.isPitchWheel())
            synth.pitchWheel(at, msg.getPitchWheelValue() - 8192);
        else if (msg.isChannelPressure())
            synth.channelAftertouch(at, msg.getChannelPressureValue());
        else if (msg.isAllNotesOff() || msg.isAllSoundOff())
            synth.allSoundOff();
    }

    // sfizz renders up to its block size at a time
    float* out[2] = { buffer.getWritePointer(0), buffer.getWritePointer(1) };
    for (int pos = 0; pos < n; pos += maxBlock)
    {
        const int len = std::min(maxBlock, n - pos);
        float* part[2] = { out[0] + pos, out[1] + pos };
        synth.renderBlock(part, (size_t) len, 1);
    }
    const float gain = juce::Decibels::decibelsToGain(state.getRawParameterValue(ParamId::output)->load(), -48.0f);
    buffer.applyGain(gain);
}

void SamplerProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    if (auto xml = state.copyState().createXml())
        copyXmlToBinary(*xml, destData);
}

void SamplerProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    ix::restoreState(state, data, sizeInBytes);
    const auto file = instrumentFile();
    if (file != juce::File())
        loadInstrument(file);
}

juce::AudioProcessorEditor* SamplerProcessor::createEditor() { return new SamplerEditor(*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new SamplerProcessor(); }
