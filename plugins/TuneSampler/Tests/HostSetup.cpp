// Gives the host tests (shared/Tests/HostTests.cpp) something to play: 0.1 s of a 440 Hz sine (44 whole cycles),
// looped, as an SFZ instrument written to a folder under TEMP named after the test program,
// so two programs running at once (ctest --parallel) do not replace each other's files.
// The sample is shorter than what sfizz reads at load time (8192 frames), so it never streams from disk: under a
// busy machine a stream that comes late ends the note, and the tests would fail by chance.
#include "../Source/PluginProcessor.h"
#include <juce_audio_formats/juce_audio_formats.h>

void hostTestSetup(juce::AudioProcessor& p)
{
    auto& proc = dynamic_cast<SamplerProcessor&>(p);
    const juce::File dir = juce::File(juce::SystemStats::getEnvironmentVariable("TEMP", juce::File::getSpecialLocation(
                                                                                    juce::File::tempDirectory).getFullPathName()))
                               .getChildFile(juce::File::getSpecialLocation(juce::File::currentExecutableFile).getFileNameWithoutExtension());
    dir.createDirectory();
    const auto wav = dir.getChildFile("sine100ms.wav");
    if (!wav.existsAsFile())
    {
        juce::AudioBuffer<float> b(1, 4800);
        for (int i = 0; i < b.getNumSamples(); ++i)
            b.setSample(0, i, 0.5f * (float) std::sin(2.0 * juce::MathConstants<double>::pi * 440.0 * i / 48000.0));
        juce::WavAudioFormat format;
        auto stream = std::make_unique<juce::FileOutputStream>(wav);
        std::unique_ptr<juce::AudioFormatWriter> writer(format.createWriterFor(stream.get(), 48000.0, 1, 16, {}, 0));
        if (writer != nullptr)
        {
            stream.release();
            writer->writeFromAudioSampleBuffer(b, 0, b.getNumSamples());
        }
    }
    const auto sfz = dir.getChildFile("sine.sfz");
    sfz.replaceWithText("<region> sample=sine100ms.wav pitch_keycenter=69 loop_mode=loop_continuous loop_start=0 loop_end=4799\n");
    proc.loadInstrument(sfz);
}
