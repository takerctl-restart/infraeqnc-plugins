// Plays an instrument through the plugin's processor, offline, into a WAV file: for listening to how an
// instrument comes out and for measuring it. Not built by default.
//   TuneSamplerRender <instrument> <bank> <program> <out.wav> [note ...]
// Each note sounds for 1.5 s and is released for 1 s (velocity 100); without notes, C4 E4 G4 C5 one by one and
// then together.
//   TuneSamplerRender --phrase <instrument> <bank> <program> <out.wav> <notes.txt>
// plays a phrase: each line of the text is a note's start and length in seconds, its number and its velocity.
//   TuneSamplerRender --controls <instrument> [note ...]
// lists the instrument's controls and, for each, how far the first note moves between its lowest and highest value
// (as the difference of the two sounds, in dB under the louder; round robins and random opcodes move it too: see the
// "nothing moved" line). A SoundFont preset is written as SFZ under LOCALAPPDATA first, as in the plugin.
//   TuneSamplerRender --flac <list.txt>
// writes WAV files as 16-bit FLAC, for the demo page's instruments (tools/pack-demo-instruments.py). Each line of the
// list: seconds to keep (0 for all; what is cut fades out), the WAV file and the FLAC file, separated by tabs.
#include "../Source/PluginProcessor.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <cstdio>
#ifdef _WIN32
 #define WIN32_LEAN_AND_MEAN
 #define NOMINMAX
 #include <windows.h>
 #include <shellapi.h>
#endif

// An argument as the person wrote it: argv on Windows is in the system's code page
static juce::File fileArgument(int index, char** argv)
{
    auto path = juce::String::fromUTF8(argv[index]);
#ifdef _WIN32
    int count = 0;
    if (auto** wide = CommandLineToArgvW(GetCommandLineW(), &count))
    {
        if (index < count)
            path = wide[index];
        LocalFree(wide);
    }
#endif
    return juce::File::getCurrentWorkingDirectory().getChildFile(path);
}

static int listControls(int argc, char** argv)
{
    constexpr double rate = 48000.0;
    constexpr int block = 512, blocks = 140;
    std::vector<int> notes;
    for (int i = 3; i < argc; ++i)
        notes.push_back(juce::String(argv[i]).getIntValue());
    SamplerProcessor p;
    p.setNonRealtime(true);
    p.prepareToPlay(rate, block);
    const auto start = juce::Time::getMillisecondCounterHiRes();
    p.openInstrument(fileArgument(2, argv), 0, 0);
    std::printf("asking for it took %.1f ms; ", juce::Time::getMillisecondCounterHiRes() - start);
    {
        // The audio thread's side of it, as while playing live
        p.setNonRealtime(false);
        juce::AudioBuffer<float> buf(2, block);
        juce::MidiBuffer none;
        double slowest = 0.0;
        while (p.isLoading())
        {
            const auto t = juce::Time::getMillisecondCounterHiRes();
            p.processBlock(buf, none);
            slowest = std::max(slowest, juce::Time::getMillisecondCounterHiRes() - t);
            juce::Thread::sleep(1);
        }
        p.setNonRealtime(true);
        std::printf("the slowest block meanwhile %.2f ms\n", slowest);
    }
    if (!p.finishLoading())
    {
        std::puts("could not load the instrument");
        return 1;
    }
    std::printf("%d regions, loaded in %.0f ms, keys:", p.numRegions(), juce::Time::getMillisecondCounterHiRes() - start);
    const auto& keys = p.keyMap();
    int firstKey = -1;
    for (int k = 0; k < 128; ++k)
        if (keys[(size_t) k] != keymap::none && (k == 0 || keys[(size_t) k - 1] != keys[(size_t) k]))
        {
            int e = k;
            while (e < 127 && keys[(size_t) e + 1] == keys[(size_t) k]) ++e;
            std::printf(" %s%d-%d", keys[(size_t) k] == keymap::keyswitch ? "switch " : "", k, e);
            if (firstKey < 0 && keys[(size_t) k] == keymap::plays) firstKey = (k + e) / 2;
        }
    std::puts("");
    if (notes.empty())
        notes.push_back(std::max(0, firstKey));
    auto sound = [&] {
        p.reset();
        juce::AudioBuffer<float> out(2, blocks * block), buf(2, block);
        juce::MidiBuffer midi;
        for (int b = 0; b < blocks; ++b)
        {
            midi.clear();
            if (b == 4)
                for (int n : notes) midi.addEvent(juce::MidiMessage::noteOn(1, n, (juce::uint8) 100), 0);
            if (b == 100)
                for (int n : notes) midi.addEvent(juce::MidiMessage::noteOff(1, n), 0);
            p.processBlock(buf, midi);
            for (int c = 0; c < 2; ++c)
                out.copyFrom(c, b * block, buf, c, 0, block);
        }
        return out;
    };
    auto db = [](float g) { return juce::Decibels::gainToDecibels(g, -120.0f); };
    auto rms = [](const juce::AudioBuffer<float>& b) { return std::max(b.getRMSLevel(0, 0, b.getNumSamples()), b.getRMSLevel(1, 0, b.getNumSamples())); };
    auto apart = [&](juce::AudioBuffer<float> a, const juce::AudioBuffer<float>& b) {
        const float louder = std::max(rms(a), rms(b));
        for (int c = 0; c < 2; ++c)
            a.addFrom(c, 0, b, c, 0, a.getNumSamples(), -1.0f);
        return louder > 0.0f ? db(rms(a) / louder) : -120.0f;
    };
    const auto a = sound(), b = sound();
    std::printf("note %d: %.1f dB, nothing moved: %.1f dB apart\n", notes.front(), db(rms(a)), apart(a, b));
    // What sfizz does not know in this instrument
    {
        const juce::File file = fileArgument(2, argv);
        sfz::Sfizz raw;
        for (const auto& [name, value] : aria::find(file).defines)
            raw.addExternalDefinition(name.substring(1).toStdString(), value.toStdString());
        const auto t = juce::Time::getMillisecondCounterHiRes();
        raw.loadSfzFile(file.getFullPathName().toStdString());
        std::printf("sfizz alone loads it in %.0f ms and does not know:", juce::Time::getMillisecondCounterHiRes() - t);
        for (const auto& o : raw.getUnknownOpcodes())
            std::printf(" %s", o.c_str());
        std::puts("");
    }
    const auto m = p.screen();
    for (int i = 0; m != nullptr && i < (int) m->elements.size(); ++i)
    {
        const auto& e = m->elements[(size_t) i];
        if (!e.interactive())
            continue;
        const double was = m->get(i);
        const bool menu = e.kind == instui::Kind::menu, button = e.kind == instui::Kind::button;
        p.setControl(i, 0, menu ? 1.0 : e.minValue);
        const auto low = sound();
        p.setControl(i, 0, menu ? e.choices.size() : button ? e.choices.size() - 1 : e.maxValue);
        const auto high = sound();
        p.setControl(i, 0, was);
        std::printf("  %-28s %-6s first %.2f  %6.1f -> %6.1f dB, %6.1f apart\n", e.xml.getStringAttribute("label").toRawUTF8(),
                    menu ? "menu" : button ? "button" : "knob", was, db(rms(low)), db(rms(high)), apart(low, high));
    }
    return 0;
}

static int writeFlac(const juce::File& list)
{
    juce::WavAudioFormat wav;
    juce::FlacAudioFormat flac;
    for (const auto& line : juce::StringArray::fromLines(list.loadFileAsString()))
    {
        const auto part = juce::StringArray::fromTokens(line, "\t", "");
        if (part.size() != 3)
            continue;
        std::unique_ptr<juce::AudioFormatReader> in(wav.createReaderFor(new juce::FileInputStream(juce::File(part[1])), true));
        if (in == nullptr)
        {
            std::printf("cannot read %s\n", part[1].toRawUTF8());
            return 1;
        }
        const double keep = part[0].getDoubleValue();
        const int whole = (int) in->lengthInSamples, n = keep > 0.0 ? std::min(whole, (int) (keep * in->sampleRate)) : whole;
        juce::AudioBuffer<float> b((int) in->numChannels, n);
        in->read(&b, 0, n, 0, true, true);
        if (const int fade = std::min(n, (int) in->sampleRate); n < whole)
            b.applyGainRamp(n - fade, fade, 1.0f, 0.0f);
        const juce::File out(part[2]);
        out.getParentDirectory().createDirectory();
        out.deleteFile();
        auto stream = std::make_unique<juce::FileOutputStream>(out);
        std::unique_ptr<juce::AudioFormatWriter> writer(flac.createWriterFor(stream.get(), in->sampleRate, in->numChannels, 16, {}, 8));
        if (writer == nullptr)
        {
            std::printf("cannot write %s\n", part[2].toRawUTF8());
            return 1;
        }
        stream.release();
        writer->writeFromAudioSampleBuffer(b, 0, n);
    }
    return 0;
}

static bool writeWav(const juce::File& file, const juce::AudioBuffer<float>& out, double rate)
{
    std::printf("peak %.3f, rms %.4f\n", out.getMagnitude(0, out.getNumSamples()), out.getRMSLevel(0, 0, out.getNumSamples()));
    file.deleteFile();
    juce::WavAudioFormat wav;
    auto stream = std::make_unique<juce::FileOutputStream>(file);
    std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(stream.get(), rate, 2, 24, {}, 0));
    if (writer == nullptr)
        return false;
    stream.release();
    return writer->writeFromAudioSampleBuffer(out, 0, out.getNumSamples());
}

static int playPhrase(char** argv)
{
    constexpr double rate = 48000.0;
    constexpr int block = 512;
    juce::MidiBuffer all;
    double end = 0.0;
    for (const auto& line : juce::StringArray::fromLines(fileArgument(6, argv).loadFileAsString()))
    {
        const auto v = juce::StringArray::fromTokens(line, " ", "");
        if (v.size() != 4)
            continue;
        const double from = v[0].getDoubleValue(), to = from + v[1].getDoubleValue();
        all.addEvent(juce::MidiMessage::noteOff(1, v[2].getIntValue()), (int) (to * rate));
        all.addEvent(juce::MidiMessage::noteOn(1, v[2].getIntValue(), (juce::uint8) v[3].getIntValue()), (int) (from * rate));
        end = std::max(end, to);
    }
    SamplerProcessor p;
    p.setNonRealtime(true);
    p.prepareToPlay(rate, block);
    if (!p.loadInstrument(fileArgument(2, argv), juce::String(argv[3]).getIntValue(), juce::String(argv[4]).getIntValue()))
    {
        std::puts("could not load the instrument");
        return 1;
    }
    const int blocks = (int) ((end + 1.0) * rate) / block;
    juce::AudioBuffer<float> out(2, blocks * block), buf(2, block);
    juce::MidiBuffer midi;
    for (int b = 0; b < blocks; ++b)
    {
        midi.clear();
        midi.addEvents(all, b * block, block, -b * block);
        p.processBlock(buf, midi);
        for (int c = 0; c < 2; ++c)
            out.copyFrom(c, b * block, buf, c, 0, block);
    }
    return writeWav(fileArgument(5, argv), out, rate) ? 0 : 1;
}

int main(int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    if (argc == 3 && juce::String(argv[1]) == "--flac")
        return writeFlac(fileArgument(2, argv));
    if (argc == 7 && juce::String(argv[1]) == "--phrase")
        return playPhrase(argv);
    if (argc >= 3 && juce::String(argv[1]) == "--controls")
        return listControls(argc, argv);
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
    if (!p.loadInstrument(fileArgument(1, argv), juce::String(argv[2]).getIntValue(), juce::String(argv[3]).getIntValue()))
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

    return writeWav(fileArgument(4, argv), out, rate) ? 0 : 1;
}
