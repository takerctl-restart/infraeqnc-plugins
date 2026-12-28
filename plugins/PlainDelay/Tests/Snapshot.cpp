// Renders the editor offscreen and writes the VST3 snapshot images.
// Usage: PlainDelayShot <outDir> <name> [sound.wav seconds [preset]]
//   -> <name>_snapshot.png and <name>_snapshot_2.0x.png, after so many seconds of the sound; preset is the number of
//      a factory preset
//        PlainDelayShot <outDir> --parts <tools/parts/plaindelay.json> <sound.wav> <seconds>
//   -> plaindelay-parts.png and plaindelay-parts.md, the numbered parts (Tests/Parts.h)
#include "../Source/PluginEditor.h"
#include "Parts.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <cstdio>

int main(int argc, char** argv)
{
    if (argc < 3)
    {
        std::puts("usage: PlainDelayShot <outDir> <name> [sound.wav seconds [preset]]");
        return 1;
    }
    juce::ScopedJuceInitialiser_GUI init;
    const juce::File dir { juce::String(argv[1]) };
    dir.createDirectory();

    const bool partsMode = juce::String(argv[2]) == "--parts";
    if (partsMode && argc < 6)
    {
        std::puts("usage: PlainDelayShot <outDir> --parts <registry.json> <sound.wav> <seconds>");
        return 1;
    }
    const juce::String soundFile(argc > 4 ? argv[partsMode ? 4 : 3] : ""), length(argc > 4 ? argv[partsMode ? 5 : 4] : "");

    DelayProcessor proc;
    // The part map shows Swing, where every part is there
    if (partsMode || argc > 5)
        proc.loadFactoryProgram(partsMode ? 2 : juce::String(argv[5]).getIntValue());
    double rate = 48000.0, seconds = 2.0;
    juce::AudioBuffer<float> sound(2, 1);
    sound.clear();
    if (argc > 4)
    {
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatReader> in(wav.createReaderFor(new juce::FileInputStream(juce::File(soundFile)), true));
        if (in == nullptr)
        {
            std::puts("cannot read the sound");
            return 1;
        }
        rate = in->sampleRate;
        seconds = length.getDoubleValue();
        sound.setSize(2, (int) in->lengthInSamples);
        in->read(&sound, 0, sound.getNumSamples(), 0, true, true);
        sound.applyGain(3.0f);
    }
    constexpr int block = 480;
    proc.prepareToPlay(rate, block);
    std::unique_ptr<juce::AudioProcessorEditor> ed(proc.createEditor());
    auto& editor = dynamic_cast<DelayEditor&>(*ed);
    juce::AudioBuffer<float> buf(2, block);
    juce::MidiBuffer midi;
    double slowest = 0.0, total = 0.0, taking = 0.0;
    int frames = 0, blocks = 0;
    // An image that stays keeps the graphics device alive, as a window does; without it every snapshot sets one up anew
    const juce::Image device(juce::Image::ARGB, 8, 8, true);
    for (int pos = 0; pos < (int) (seconds * rate); pos += block, ++blocks)
    {
        buf.clear();
        for (int c = 0; c < 2; ++c)
            if (const int n = juce::jmin(block, sound.getNumSamples() - pos); n > 0)
                buf.copyFrom(c, 0, sound, c, pos, n);
        proc.processBlock(buf, midi);
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        editor.view.advance(block / rate);
        const auto t1 = juce::Time::getMillisecondCounterHiRes();
        taking += t1 - t0;
        if (blocks == 0) // loads the fonts; not what a frame costs
            editor.view.createComponentSnapshot(editor.view.getLocalBounds(), true, 1.0f);
        else if (blocks % 20 == 0)
        {
            editor.view.createComponentSnapshot(editor.view.getLocalBounds(), true, 1.0f);
            const double ms = juce::Time::getMillisecondCounterHiRes() - t1;
            slowest = juce::jmax(slowest, ms);
            total += ms;
            ++frames;
        }
    }
    std::printf("the picture: %.2f ms to take in 10 ms of sound, %.1f ms to draw (%.1f ms at most)\n",
                taking / juce::jmax(1, blocks), total / juce::jmax(1, frames), slowest);
    editor.follow();

    if (partsMode)
    {
        auto shot = ix::partmap::shoot(editor, PartMapAccess::collect(editor), juce::String::fromUTF8(u8"プリセットの Swing でドラムを鳴らしたところ"));
        const int added = ix::partmap::write({ shot }, kName, juce::File(juce::String(argv[3])), dir);
        std::printf("%d new part(s)\n", added);
        ed.reset();
        return 0;
    }

    juce::PNGImageFormat png;
    for (const float scale : { 1.0f, 2.0f })
    {
        juce::FileOutputStream os(dir.getChildFile(juce::String(argv[2]) + (scale == 1.0f ? "_snapshot.png" : "_snapshot_2.0x.png")));
        os.setPosition(0);
        os.truncate();
        png.writeImageToStream(ed->createComponentSnapshot(ed->getLocalBounds(), true, scale), os);
    }
    ed.reset();
    return 0;
}
