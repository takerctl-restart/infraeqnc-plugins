// Renders the editor offscreen and writes the VST3 snapshot images.
// Usage: PlainEQShot <outDir> <name> <sound.wav> <seconds> [preset [list]]
//   -> <name>_snapshot.png and <name>_snapshot_2.0x.png, after so many seconds of the sound; without a preset four
//      points show what there is, "list" opens the presets
//        PlainEQShot <outDir> --parts <tools/parts/plaineq.json> <sound.wav> <seconds>
//   -> plaineq-parts-*.png and plaineq-parts.md, the numbered parts (Tests/Parts.h)
#include "../Source/PluginEditor.h"
#include "Parts.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <cstdio>

int main(int argc, char** argv)
{
    if (argc < 5)
    {
        std::puts("usage: PlainEQShot <outDir> <name> <sound.wav> <seconds> [preset [list]]");
        return 1;
    }
    juce::ScopedJuceInitialiser_GUI init;
    const juce::File dir { juce::String(argv[1]) };
    dir.createDirectory();
    const bool partsMode = juce::String(argv[2]) == "--parts";

    EqProcessor proc;
    auto set = [&](int i, std::initializer_list<std::pair<const char*, float>> list) {
        for (auto [id, v] : list)
        {
            auto* p = proc.state.getParameter(id + juce::String(i));
            p->setValueNotifyingHost(p->convertTo0to1(v));
        }
    };
    if (! partsMode && argc > 5 && juce::String(argv[5]).getIntValue() >= 0)
        proc.loadFactoryProgram(juce::String(argv[5]).getIntValue());
    else
    {
        set(1, { { "on", 1 }, { "type", 0 }, { "freq", 70 }, { "slope", 3 } });
        set(2, { { "on", 1 }, { "freq", 280 }, { "gain", -4 }, { "q", 1.2f } });
        set(3, { { "on", 1 }, { "freq", 7600 }, { "gain", -11 }, { "q", 0.9f }, { "place", 1 }, { "dynamic", 1 }, { "threshold", -42 }, { "release", 60 } });
        set(4, { { "on", 1 }, { "type", 3 }, { "freq", 9500 }, { "gain", 5 }, { "q", 0.7f }, { "place", 2 } });
        proc.selected = 2;
    }

    juce::WavAudioFormat wav;
    const juce::String soundFile(argv[partsMode ? 4 : 3]), length(partsMode && argc > 5 ? argv[5] : argv[4]);
    std::unique_ptr<juce::AudioFormatReader> in(wav.createReaderFor(new juce::FileInputStream(juce::File(soundFile)), true));
    if (in == nullptr)
    {
        std::puts("cannot read the sound");
        return 1;
    }
    const double rate = in->sampleRate, seconds = length.getDoubleValue();
    juce::AudioBuffer<float> sound(2, (int) in->lengthInSamples);
    in->read(&sound, 0, sound.getNumSamples(), 0, true, true);

    constexpr int block = 480;
    proc.prepareToPlay(rate, block);
    std::unique_ptr<juce::AudioProcessorEditor> ed(proc.createEditor());
    auto& editor = dynamic_cast<EqEditor&>(*ed);
    juce::AudioBuffer<float> buf(2, block);
    juce::MidiBuffer midi;
    double total = 0.0, slowest = 0.0;
    int frames = 0, blocks = 0;
    // An image that stays keeps the graphics device alive, as a window does; without it every snapshot sets one up anew
    const juce::Image device(juce::Image::ARGB, 8, 8, true);
    for (int pos = 0; pos < (int) (seconds * rate); pos += block, ++blocks)
    {
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < block; ++i) buf.setSample(c, i, sound.getSample(c, (pos + i) % sound.getNumSamples()));
        proc.processBlock(buf, midi);
        if (blocks % 3 != 2) continue;
        editor.view.advance();
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        editor.view.createComponentSnapshot(editor.view.getLocalBounds(), true, 1.0f);
        if (const double ms = juce::Time::getMillisecondCounterHiRes() - t0; blocks > 20) { total += ms; slowest = juce::jmax(slowest, ms); ++frames; }
    }
    std::printf("the picture: %.1f ms to draw (%.1f ms at most)\n", total / juce::jmax(1, frames), slowest);
    editor.follow();

    if (partsMode)
    {
        std::vector<ix::partmap::Shot> shots;
        auto take = [&](int point, const char* words, const char* suffix) {
            editor.view.select(point);
            editor.follow();
            auto s = ix::partmap::shoot(editor, PartMapAccess::collect(editor), juce::String::fromUTF8(words), suffix);
            shots.push_back(std::move(s));
        };
        take(2, u8"Dynamic を入れた点を選んだところ", "dynamic");
        take(0, u8"Low Cut の点を選んだところ", "cut");
        std::printf("%d new part(s)\n", ix::partmap::write(shots, kName, juce::File(juce::String(argv[3])), dir));
        ed.reset();
        return 0;
    }
    if (argc > 6)
        for (auto* c : ed->getChildren())
            if (auto* b = dynamic_cast<PresetButton*>(c)) b->onClick();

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
