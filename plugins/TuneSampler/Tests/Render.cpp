// Plays an instrument through the plugin's processor, offline, into a WAV file: for listening to how an
// instrument comes out and for measuring it. Not built by default.
//   TuneSamplerRender <instrument> <bank> <program> <out.wav> [note ...]
// Each note sounds for 1.5 s and is released for 1 s (velocity 100); without notes, C4 E4 G4 C5 one by one and
// then together. A SoundFont preset is written as SFZ under LOCALAPPDATA first, as in the plugin.
#include "../Source/PluginProcessor.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <cstdio>

int main(int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    if (argc < 5)
    {
        std::puts("usage: TuneSamplerRender <instrument> <bank> <program> <out.wav> [note ...]");
        return 1;
    }
    std::vector<std::vector<int>> steps;
    for (int i = 5; i < argc; ++i)
        steps.push_back({ juce::String(argv[i]).getIntValue() });
    if (steps.empty())
        steps = { { 60 }, { 64 }, { 67 }, { 72 }, { 60, 64, 67, 72 } };

    constexpr double rate = 48000.0;
    constexpr int block = 512, on = (int) (1.5 * rate), off = (int) rate;
    SamplerProcessor p;
    p.setNonRealtime(true);
    p.prepareToPlay(rate, block);
    if (!p.loadInstrument(juce::File(juce::String(argv[1])), juce::String(argv[2]).getIntValue(), juce::String(argv[3]).getIntValue()))
    {
        std::puts("could not load the instrument");
        return 1;
    }
    std::printf("%d regions, preset %d\n", p.numRegions(), p.getCurrentProgram());

    juce::AudioBuffer<float> out(2, (int) steps.size() * (on + off)), buf(2, block);
    juce::MidiBuffer midi;
    int pos = 0;
    for (const auto& notes : steps)
        for (int t = 0; t < on + off; t += block, pos += block)
        {
            midi.clear();
            if (t == 0)
                for (int n : notes)
                    midi.addEvent(juce::MidiMessage::noteOn(1, n, (juce::uint8) 100), 0);
            if (t <= on && on < t + block)
                for (int n : notes)
                    midi.addEvent(juce::MidiMessage::noteOff(1, n), on - t);
            p.processBlock(buf, midi);
            const int len = std::min(block, out.getNumSamples() - pos);
            for (int c = 0; c < 2 && len > 0; ++c)
                out.copyFrom(c, pos, buf, c, 0, len);
        }

    std::printf("peak %.3f, rms %.4f\n", out.getMagnitude(0, out.getNumSamples()), out.getRMSLevel(0, 0, out.getNumSamples()));
    const juce::File file { juce::String(argv[4]) };
    file.deleteFile();
    juce::WavAudioFormat wav;
    auto stream = std::make_unique<juce::FileOutputStream>(file);
    std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(stream.get(), rate, 2, 24, {}, 0));
    if (writer == nullptr)
        return 1;
    stream.release();
    writer->writeFromAudioSampleBuffer(out, 0, out.getNumSamples());
    return 0;
}
