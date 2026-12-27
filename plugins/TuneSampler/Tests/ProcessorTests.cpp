// The sampler's own controls around sfizz: Transpose, Velocity, Pan and Width, with the looped 440 Hz sine of
// Tests/HostSetup.cpp as the instrument.
#include "../Source/PluginProcessor.h"
#include "../Source/Library.h"
#include "../Source/SoundFont.h"
#include "../Source/KeyMap.h"
#include "../Source/Formats.h"
#include "../Source/Guard.h"
#include <cstdlib>
#include <functional>
#include <cstdio>

void hostTestSetup(juce::AudioProcessor&);

namespace {
int failures = 0;
void check(bool ok, const juce::String& what)
{
    std::printf("[%s] %s\n", ok ? "PASS" : "FAIL", what.toRawUTF8());
    if (!ok)
        ++failures;
}

void set(SamplerProcessor& p, const char* id, float v)
{
    auto* prm = p.state.getParameter(id);
    prm->setValueNotifyingHost(prm->convertTo0to1(v));
}

// Plays the given MIDI at the start and returns one second of output
juce::AudioBuffer<float> play(SamplerProcessor& p, std::vector<juce::MidiMessage> start, int seconds = 1)
{
    juce::AudioBuffer<float> out(2, 48000 * seconds), buf(2, 512);
    juce::MidiBuffer midi;
    for (int pos = 0; pos < out.getNumSamples(); pos += 512)
    {
        midi.clear();
        if (pos == 0)
            for (auto& m : start)
                midi.addEvent(m, 0);
        p.processBlock(buf, midi);
        for (int c = 0; c < 2; ++c)
            out.copyFrom(c, pos, buf, c, 0, std::min(512, out.getNumSamples() - pos));
    }
    return out;
}

// Frequency from upward zero crossings over the second half
double frequency(const juce::AudioBuffer<float>& b, int ch)
{
    const float* x = b.getReadPointer(ch);
    int first = -1, last = -1, count = 0;
    for (int i = b.getNumSamples() / 2; i < b.getNumSamples(); ++i)
        if (x[i - 1] < 0.0f && x[i] >= 0.0f)
        {
            if (first < 0) first = i;
            last = i;
            ++count;
        }
    return count > 1 ? 48000.0 * (count - 1) / (last - first) : 0.0;
}

// A SoundFont written by hand: one sample (0.1 s of a 440 Hz sine, root key 69, looped), one instrument that
// plays it on keys 60 to 72, and three presets: 0:0 "Sine", 0:5 "Sine Up" (an octave up at the preset level)
// and 128:0 "Drums". With ogg set it is an SF3, the sample being the given bytes as if compressed.
void writeSoundFont(const juce::File& f, const juce::MemoryBlock* ogg = nullptr)
{
    juce::MemoryOutputStream smpl, pdta;
    if (ogg != nullptr)
        smpl.write(ogg->getData(), ogg->getSize());
    else
    {
        for (int i = 0; i < 4800; ++i)
            smpl.writeShort((short) std::lround(16000.0 * std::sin(2.0 * juce::MathConstants<double>::pi * 440.0 * i / 48000.0)));
        for (int i = 0; i < 46; ++i)
            smpl.writeShort(0);
    }
    auto chunk = [](juce::MemoryOutputStream& to, const char* id, const juce::MemoryOutputStream& data) {
        to.write(id, 4);
        to.writeInt((int) data.getDataSize());
        to.write(data.getData(), data.getDataSize());
        if (data.getDataSize() & 1)
            to.writeByte(0);
    };
    auto name = [](juce::MemoryOutputStream& to, const char* n) {
        char buf[20] = {};
        std::strncpy(buf, n, 19);
        to.write(buf, 20);
    };
    juce::MemoryOutputStream phdr, pbag, pmod, pgen, inst, ibag, imod, igen, shdr;
    struct P { const char* n; int program, bank, bag; };
    for (auto p : { P { "Sine", 0, 0, 0 }, P { "Sine Up", 5, 0, 1 }, P { "Drums", 0, 128, 2 }, P { "EOP", 0, 0, 3 } })
    {
        name(phdr, p.n);
        phdr.writeShort((short) p.program); phdr.writeShort((short) p.bank); phdr.writeShort((short) p.bag);
        phdr.writeInt(0); phdr.writeInt(0); phdr.writeInt(0);
    }
    for (int g : { 0, 1, 3, 4 }) { pbag.writeShort((short) g); pbag.writeShort(0); }
    for (int i = 0; i < 10; ++i) { pmod.writeByte(0); imod.writeByte(0); }
    auto gen = [](juce::MemoryOutputStream& to, int oper, int amount) { to.writeShort((short) oper); to.writeShort((short) amount); };
    gen(pgen, 41, 0); gen(pgen, 51, 12); gen(pgen, 41, 0); gen(pgen, 41, 0); gen(pgen, 0, 0);
    name(inst, "Sine"); inst.writeShort(0);
    name(inst, "EOI"); inst.writeShort(1);
    for (int g : { 0, 3 }) { ibag.writeShort((short) g); ibag.writeShort(0); }
    gen(igen, 43, 60 | (72 << 8)); gen(igen, 54, 1); gen(igen, 53, 0); gen(igen, 0, 0);
    const int end = ogg != nullptr ? (int) ogg->getSize() : 4800;
    name(shdr, "sine");
    for (int v : { 0, end, 0, 4800, 48000 }) shdr.writeInt(v);
    shdr.writeByte(69); shdr.writeByte(0); shdr.writeShort(0); shdr.writeShort((short) (ogg != nullptr ? 0x11 : 1));
    name(shdr, "EOS");
    for (int i = 0; i < 26; ++i) shdr.writeByte(0);

    chunk(pdta, "phdr", phdr); chunk(pdta, "pbag", pbag); chunk(pdta, "pmod", pmod); chunk(pdta, "pgen", pgen);
    chunk(pdta, "inst", inst); chunk(pdta, "ibag", ibag); chunk(pdta, "imod", imod); chunk(pdta, "igen", igen);
    chunk(pdta, "shdr", shdr);
    juce::MemoryOutputStream info, sdta, body, list;
    juce::MemoryOutputStream ifil;
    ifil.writeShort(2); ifil.writeShort(1);
    chunk(info, "ifil", ifil);
    chunk(sdta, "smpl", smpl);
    body.write("sfbk", 4);
    for (auto [type, data] : { std::pair { "INFO", &info }, std::pair { "sdta", &sdta }, std::pair { "pdta", &pdta } })
    {
        juce::MemoryOutputStream l;
        l.write(type, 4);
        l.write(data->getData(), data->getDataSize());
        chunk(body, "LIST", l);
    }
    juce::MemoryOutputStream riff;
    riff.write("RIFF", 4);
    riff.writeInt((int) body.getDataSize());
    riff.write(body.getData(), body.getDataSize());
    f.replaceWithData(riff.getData(), riff.getDataSize());
}

std::unique_ptr<SamplerProcessor> make()
{
    auto p = std::make_unique<SamplerProcessor>();
    hostTestSetup(*p);
    p->prepareToPlay(48000.0, 512);
    return p;
}
} // namespace

int main()
{
    juce::ScopedJuceInitialiser_GUI init;
    {
        auto p = make();
        const double plain = frequency(play(*p, { juce::MidiMessage::noteOn(1, 69, (juce::uint8) 100) }), 0);
        p->reset();
        set(*p, ParamId::transpose, 12.0f);
        auto b = play(*p, { juce::MidiMessage::noteOn(1, 69, (juce::uint8) 100) });
        const double up = frequency(b, 0);
        // Transpose moves while the key is held: the note-off still stops the note it started
        set(*p, ParamId::transpose, 0.0f);
        auto after = play(*p, { juce::MidiMessage::noteOff(1, 69) }, 2);
        const float tail = after.getMagnitude(0, 48000 + 24000, 24000);
        check(std::abs(plain - 440.0) < 1.0 && std::abs(up - 880.0) < 2.0 && tail < 1e-4f,
              juce::String::formatted("Transpose: %.1f Hz plain, %.1f Hz at +12; after the note-off with Transpose moved: %.1e",
                                      plain, up, tail));
    }
    {
        auto p = make();
        set(*p, ParamId::velocity, 1.0f);
        const float soft = play(*p, { juce::MidiMessage::noteOn(1, 69, (juce::uint8) 32) }).getRMSLevel(0, 0, 48000);
        p->reset();
        const float loud = play(*p, { juce::MidiMessage::noteOn(1, 69, (juce::uint8) 127) }).getRMSLevel(0, 0, 48000);
        p->reset();
        set(*p, ParamId::velocity, 0.0f);
        const float flat = play(*p, { juce::MidiMessage::noteOn(1, 69, (juce::uint8) 32) }).getRMSLevel(0, 0, 48000);
        check(soft < 0.5f * loud && std::abs(flat - loud) < 0.01f * loud,
              juce::String::formatted("Velocity: soft %.3f, hard %.3f at 100 %%; soft at 0 %% %.3f (as hard)", soft, loud, flat));
    }
    {
        auto p = make();
        set(*p, ParamId::pan, 1.0f);
        auto right = play(*p, { juce::MidiMessage::noteOn(1, 69, (juce::uint8) 100) });
        p->reset();
        set(*p, ParamId::pan, 0.0f);
        set(*p, ParamId::width, 0.0f);
        auto narrow = play(*p, { juce::MidiMessage::noteOn(1, 69, (juce::uint8) 100) });
        float diff = 0.0f;
        for (int i = 24000; i < 48000; ++i)
            diff = std::max(diff, std::abs(narrow.getSample(0, i) - narrow.getSample(1, i)));
        check(right.getMagnitude(0, 24000, 24000) < 1e-6f && right.getMagnitude(1, 24000, 24000) > 0.01f && diff < 1e-6f,
              juce::String::formatted("Pan R100: left %.1e, right %.3f; Width 0 %%: sides differ by %.1e",
                                      right.getMagnitude(0, 24000, 24000), right.getMagnitude(1, 24000, 24000), diff));
    }
    {
        // The library: kept under APPDATA as the environment gives it; favorites, Recent (newest first, once
        // each, at most maxRecent), folders, and the step to the next instrument in a folder
        const auto appData = juce::SystemStats::getEnvironmentVariable("APPDATA", {});
        check(appData.isEmpty() || Library::defaultDir() == juce::File(appData).getChildFile("infraeqnc/TuneSampler"),
              "Library: kept in " + Library::defaultDir().getFullPathName());

        const auto root = juce::File(juce::SystemStats::getEnvironmentVariable("TEMP", juce::File::getSpecialLocation(
                                         juce::File::tempDirectory).getFullPathName())).getChildFile("SamplerLibraryTest");
        root.deleteRecursively();
        const auto kit = root.getChildFile("kit");
        kit.getChildFile("deep").createDirectory();
        for (auto name : { "b.sfz", "a.sfz", "c.sfz", "deep/d.sfz" })
            kit.getChildFile(name).replaceWithText("<region> sample=x.wav");
        kit.getChildFile("x.wav").replaceWithText("");
        {
            Library lib(root.getChildFile("store"));
            lib.setFavorite(kit.getChildFile("a.sfz"), true);
            lib.setFavorite(kit.getChildFile("b.sfz"), true);
            lib.setFavorite(kit.getChildFile("a.sfz"), false);
            for (int i = 0; i < Library::maxRecent + 5; ++i)
                lib.addRecent(root.getChildFile("r" + juce::String(i) + ".sfz"));
            lib.addRecent(root.getChildFile("r10.sfz"));
            lib.addFolder(kit);
            lib.addFolder(kit);
        }
        Library again(root.getChildFile("store"));
        const auto& rec = again.recent();
        check(again.favorites().size() == 1 && again.isFavorite(kit.getChildFile("b.sfz"))
                  && rec.size() == Library::maxRecent && rec[0].getFileName() == "r10.sfz" && rec[1].getFileName() == "r34.sfz"
                  && std::count(rec.begin(), rec.end(), root.getChildFile("r10.sfz")) == 1 && again.folders().size() == 1,
              "Library: " + juce::String(again.favorites().size()) + " favorite, " + juce::String(rec.size()) + " recent starting "
                  + rec[0].getFileName() + ", " + rec[1].getFileName() + "; " + juce::String(again.folders().size())
                  + " folder, after reopening");

        const auto found = Library(root.getChildFile("library")).instrumentsIn(kit);
        const auto next = Library::neighbour(kit.getChildFile("c.sfz"), 1), prev = Library::neighbour(kit.getChildFile("a.sfz"), -1);
        check(found.size() == 4 && found[0].getFileName() == "a.sfz" && next.getFileName() == "a.sfz" && prev.getFileName() == "c.sfz",
              "Library folder: " + juce::String(found.size()) + " instruments found (with the one inside), after c comes "
                  + next.getFileName() + ", before a comes " + prev.getFileName());
        root.deleteRecursively();
    }
    {
        // SoundFonts: the presets, a preset at the preset level (an octave up), the key range, program change
        // from MIDI, the preset kept in the saved state; SF3 samples written as they are
        const auto root = juce::File(juce::SystemStats::getEnvironmentVariable("TEMP", juce::File::getSpecialLocation(
                                         juce::File::tempDirectory).getFullPathName())).getChildFile("SamplerSoundFontTest");
        root.deleteRecursively();
        root.createDirectory();
        // The cache goes under this folder, not the person's own
#ifdef _WIN32
        _putenv_s("LOCALAPPDATA", root.getChildFile("local").getFullPathName().toRawUTF8());
#else
        setenv("LOCALAPPDATA", root.getChildFile("local").getFullPathName().toRawUTF8(), 1);
#endif
        const auto file = root.getChildFile("test.sf2");
        writeSoundFont(file);
        const auto list = sf2::presets(file);
        check(list.size() == 3 && list[0].name == "Sine" && list[1].program == 5 && list[2].bank == 128,
              "SoundFont: " + juce::String((int) list.size()) + " presets, sorted by bank and program");

        auto p = make();
        const bool loaded = p->loadInstrument(file, 0, 5);
        const double up = frequency(play(*p, { juce::MidiMessage::noteOn(1, 69, (juce::uint8) 100) }), 0);
        p->reset();
        const float outside = play(*p, { juce::MidiMessage::noteOn(1, 50, (juce::uint8) 100) }).getMagnitude(0, 0, 48000);
        const auto& keys = p->keyMap();
        check(loaded && std::abs(up - 880.0) < 2.0 && outside < 1e-6f && p->getNumPrograms() == 3 && p->getProgramName(1) == "Sine Up"
                  && p->getCurrentProgram() == 1 && keys[59] == keymap::none && keys[60] == keymap::plays
                  && keys[72] == keymap::plays && keys[73] == keymap::none
                  && Library::cacheDir().isAChildOf(root),
              juce::String::formatted("SoundFont 0:5: %.1f Hz on key 69 (an octave up), key 50 outside the range %.1e, "
                                      "keys 60-72 marked as playing", up, outside));

        // Program change 0 from MIDI after bank select 0: loaded on the message thread
        p->reset();
        play(*p, { juce::MidiMessage::controllerEvent(1, 0, 0), juce::MidiMessage::programChange(1, 0) });
        p->applyPendingProgram();
        p->finishLoading();
        const double plain = frequency(play(*p, { juce::MidiMessage::noteOn(1, 69, (juce::uint8) 100) }), 0);
        check(p->getCurrentProgram() == 0 && std::abs(plain - 440.0) < 1.0,
              juce::String::formatted("Program change 0: preset %d, %.1f Hz", p->getCurrentProgram(), plain));

        p->setCurrentProgram(1);
        juce::MemoryBlock saved;
        p->getStateInformation(saved);
        auto q = std::make_unique<SamplerProcessor>();
        q->setStateInformation(saved.getData(), (int) saved.getSize());
        q->finishLoading();
        check(q->getCurrentProgram() == 1 && q->numRegions() == 1,
              "SoundFont state: opens again on preset " + juce::String(q->getCurrentProgram()));

        juce::MemoryBlock blob;
        for (int i = 0; i < 301; ++i)
            blob.append("OggS", 4);
        const auto sf3 = root.getChildFile("test.sf3");
        writeSoundFont(sf3, &blob);
        const auto sfz = sf2::toSfz(sf3, 0, 0, root.getChildFile("cache"));
        const auto text = sfz.loadFileAsString();
        juce::MemoryBlock written;
        sfz.getSiblingFile("samples").getChildFile("0.ogg").loadFileAsData(written);
        check(text.contains("sample=samples/0.ogg") && text.contains("loop_start=0 loop_end=4799") && written == blob,
              "SF3: the sample written as Ogg as it is, loop points from the start of the sample");
        root.deleteRecursively();
    }
    {
        // The key band from an SFZ: #define, header levels, note names, keyswitches
        const auto root = juce::File(juce::SystemStats::getEnvironmentVariable("TEMP", juce::File::getSpecialLocation(
                                         juce::File::tempDirectory).getFullPathName())).getChildFile("SamplerKeyMapTest");
        root.createDirectory();
        const auto sfz = root.getChildFile("k.sfz");
        sfz.replaceWithText("#define $TOP 72\n<global> sw_lokey=c1 sw_hikey=e1 // switches\n<group> lokey=c4\n"
                            "<region> sample=a b.wav hikey=$TOP\n/* <region> key=100 */\n<group>\n<region> key=a5 sample=x.wav\n");
        const auto k = keymap::scan(sfz);
        int playing = 0;
        for (auto v : k) playing += v == keymap::plays;
        check(k[24] == keymap::keyswitch && k[28] == keymap::keyswitch && k[60] == keymap::plays && k[72] == keymap::plays
                  && k[81] == keymap::plays && k[100] == keymap::none && playing == 14
                  && keymap::parseKey("c#4") == 61 && keymap::parseKey("db4") == 61 && keymap::parseKey("a-1") == 9,
              "Key band: keyswitches c1-e1, keys 60-72 and a5 play (" + juce::String(playing) + " keys)");
        root.deleteRecursively();
    }
    {
        // Tuning: Scale (A moved), EDO and Scala from the root key, A4, the saved state, and Chord (a new note
        // just against the lowest held one; a sounding note keeps its pitch when the reference moves)
        auto tuned = [](tuning::Settings t, int key) {
            auto p = make();
            p->setTuning(t);
            return frequency(play(*p, { juce::MidiMessage::noteOn(1, key, (juce::uint8) 100) }), 0);
        };
        tuning::Settings sA;
        sA.cents[9] = 20.0;
        tuning::Settings s19;
        s19.mode = tuning::edo;
        s19.steps = 19;
        tuning::Settings fifth;
        fifth.mode = tuning::scala;
        fifth.scl = "! fifths\nTwo steps\n 2\n!\n 3/2\n 2/1\n";
        tuning::Settings a442;
        a442.a4 = 442.0;
        const double fA = tuned(sA, 69), f19 = tuned(s19, 69), f5 = tuned(fifth, 61), f442 = tuned(a442, 69);
        const double want19 = 440.0 * std::pow(2.0, (-900.0 + 9 * 1200.0 / 19) / 1200.0);
        const double want5 = 440.0 * std::pow(2.0, (-900.0 + 701.955) / 1200.0);
        check(std::abs(fA - 445.1) < 1.0 && std::abs(f19 - want19) < 1.0 && std::abs(f5 - want5) < 1.0 && std::abs(f442 - 442.0) < 1.0,
              juce::String::formatted("Tuning: A +20 cents %.1f Hz, 19-EDO key 69 %.1f Hz (%.1f), "
                                      "Scala 3/2 on the key over C4 %.1f Hz (%.1f), A4 442: %.1f Hz", fA, f19, want19, f5, want5, f442));

        auto p = make();
        p->setTuning(s19);
        juce::MemoryBlock saved;
        p->getStateInformation(saved);
        SamplerProcessor q;
        q.setStateInformation(saved.getData(), (int) saved.getSize());
        const auto parsed = tuning::parseScl(tuning::writeScl("x", { 100.0, 702.0, 1200.0 }));
        check(q.getTuning().mode == tuning::edo && q.getTuning().steps == 19 && parsed.ok() && parsed.degrees.size() == 3
                  && std::abs(parsed.stepCents(-1) - (-498.0)) < 1e-6 && std::abs(parsed.stepCents(-2) - (-1100.0)) < 1e-6,
              "Tuning state and .scl: 19-EDO opens again; a written .scl reads back");

        {
            // Just from any root: the root at its usual pitch, the others in simple ratios above it
            const auto just = tuning::factory()[1];
            auto from = [&](int root, int key) { auto t = just; t.root = root; return tuned(t, key); };
            const double d4 = 440.0 * std::pow(2.0, -7.0 / 12.0), a4 = 440.0;
            const double root = from(2, 62), third = from(2, 66), fifth = from(2, 69), fromA = from(9, 73), fromC = from(0, 64);
            check(std::abs(root - d4) < 0.5 && std::abs(third - d4 * 1.25) < 0.5 && std::abs(fifth - d4 * 1.5) < 0.5
                      && std::abs(fromA - a4 * 1.25) < 0.5 && std::abs(fromC - 440.0 * std::pow(2.0, -9.0 / 12.0) * 1.25) < 0.5,
                  juce::String::formatted("Just from D: D %.2f, F# %.2f (5/4 = %.2f), A %.2f (3/2 = %.2f); from A: C# %.2f (%.2f)",
                                          root, third, d4 * 1.25, fifth, d4 * 1.5, fromA, a4 * 1.25));
            bool same = true;
            for (int r = 0; r < 12; ++r)
                for (int k = 0; k < 128; ++k)
                {
                    auto t = just;
                    t.root = r;
                    const int step = (k + 12 - r) % 12;
                    same = same && std::abs(t.keyCents(k) - 100.0 * k - just.cents[(size_t) step]) < 1e-9;
                }
            check(same, "every root gives the same steps, all over the keyboard");

            // The host moves the root while a note is held: that note stays, the next one follows
            auto moved = make();
            moved->setTuning(just);
            juce::AudioBuffer<float> b(2, 512);
            auto one = [&](std::vector<juce::MidiMessage> events) {
                juce::MidiBuffer midi;
                for (auto& m : events)
                    midi.addEvent(m, 0);
                moved->processBlock(b, midi);
            };
            auto* host = moved->state.getParameter(ParamId::root);
            one({ juce::MidiMessage::noteOn(1, 64, (juce::uint8) 100) });
            host->setValueNotifyingHost(host->convertTo0to1(2.0f));
            const double held = frequency(play(*moved, {}), 0);
            one({ juce::MidiMessage::noteOff(1, 64) });
            play(*moved, {}, 4);
            const double next = frequency(play(*moved, { juce::MidiMessage::noteOn(1, 66, (juce::uint8) 100) }), 0);
            check(std::abs(held - 440.0 * std::pow(2.0, -9.0 / 12.0) * 1.25) < 0.5 && std::abs(next - d4 * 1.25) < 0.5 && moved->getTuning().root == 2,
                  juce::String::formatted("Root moved from C to D by the host: the held E stays at %.2f Hz, the next F# at %.2f", held, next));

            // Chord takes no notice of the root, also while it moves
            auto t = tuning::factory()[10];
            t.root = 5;
            const double plain = tuned(t, 69);
            check(t.mode == tuning::chord && std::abs(plain - 440.0) < 0.3, juce::String::formatted("Chord with the root on F: a single A4 at %.2f Hz", plain));

            // Songs of 0.1.0, where the root was no parameter: Just stays from C, EDO keeps its root
            auto old = [&](tuning::Settings t, int root) {
                auto p = make();
                p->setTuning(t);
                juce::MemoryBlock data;
                p->getStateInformation(data);
                auto xml = juce::AudioProcessor::getXmlFromBinary(data.getData(), (int) data.getSize());
                for (auto* e : xml->getChildIterator())
                    if (e->getStringAttribute("id") == ParamId::root)
                    {
                        xml->removeChildElement(e, true);
                        break;
                    }
                auto* tree = xml->getChildByName("Tuning");
                tree->setAttribute("root", root);
                if (t.mode == tuning::scale)
                    tree->setAttribute("name", "Just (C)");
                juce::AudioProcessor::copyXmlToBinary(*xml, data);
                SamplerProcessor q;
                q.setStateInformation(data.getData(), (int) data.getSize());
                return q.getTuning();
            };
            const auto oldJust = old(just, 7), oldEdo = old(s19, 7);
            check(oldJust.root == 0 && oldJust.name == "Just" && oldJust.cents == just.cents && oldEdo.root == 7,
                  "songs of 0.1.0 sound as before: Just from C, 19-EDO from the root it had");
        }

        // Chord: C4 alone (equal), E4 over it (5/4), C5 over it (2/1, the reference moves); C4 and C5 let go:
        // E4 keeps sounding at 5/4 of C4
        tuning::Settings chord;
        chord.mode = tuning::chord;
        auto c = make();
        c->setTuning(chord);
        juce::AudioBuffer<float> buf(2, 512);
        auto block = [&](std::vector<juce::MidiMessage> events) {
            juce::MidiBuffer midi;
            for (auto& m : events)
                midi.addEvent(m, 0);
            c->processBlock(buf, midi);
        };
        block({ juce::MidiMessage::noteOn(1, 60, (juce::uint8) 100) });
        block({ juce::MidiMessage::noteOn(1, 64, (juce::uint8) 100) });
        block({ juce::MidiMessage::noteOn(1, 72, (juce::uint8) 100) });
        block({ juce::MidiMessage::noteOff(1, 60), juce::MidiMessage::noteOff(1, 72) });
        const double third = frequency(play(*c, {}), 0);
        const double want3 = 440.0 * std::pow(2.0, -9.0 / 12.0) * 1.25;
        check(std::abs(third - want3) < 0.5,
              juce::String::formatted("Chord: E4 over C4 at %.2f Hz (5/4 = %.2f, equal 329.63), unmoved by the C5 after it", third, want3));

        // The three notes of a chord in one block, as a sequencer sends them: each at its own pitch
        auto level = [](const juce::AudioBuffer<float>& b, double hz) {
            double re = 0.0, im = 0.0;
            const int n = b.getNumSamples() / 2;
            for (int i = 0; i < n; ++i)
            {
                const double w = 0.5 - 0.5 * std::cos(juce::MathConstants<double>::twoPi * i / n), a = juce::MathConstants<double>::twoPi * hz * i / 48000.0;
                re += w * b.getSample(0, n + i) * std::cos(a);
                im += w * b.getSample(0, n + i) * std::sin(a);
            }
            return std::hypot(re, im) / n;
        };
        auto together = make();
        together->setTuning(chord);
        const auto sound = play(*together, { juce::MidiMessage::noteOn(1, 60, (juce::uint8) 100), juce::MidiMessage::noteOn(1, 64, (juce::uint8) 100),
                                             juce::MidiMessage::noteOn(1, 69, (juce::uint8) 100) }, 4);
        const double c4 = 440.0 * std::pow(2.0, -9.0 / 12.0);
        const double e = level(sound, c4 * 1.25), eEqual = level(sound, c4 * std::pow(2.0, 4.0 / 12.0));
        const double a = level(sound, c4 * 5.0 / 3.0), aEqual = level(sound, 440.0);
        check(e > 0.01 && a > 0.01 && e > 20.0 * eEqual && a > 20.0 * aEqual,
              juce::String::formatted("Chord in one block: E at 5/4 %.3f (equal %.4f), A at 5/3 %.3f (equal %.4f)", e, eEqual, a, aEqual));
    }
    {
        // Plain audio files mapped by the key in their names, and DecentSampler presets
        const auto temp = juce::File(juce::SystemStats::getEnvironmentVariable("TEMP", juce::File::getSpecialLocation(
                                         juce::File::tempDirectory).getFullPathName()));
        auto p = make(); // writes the sine sample
        const auto sine = temp.getChildFile("TuneSamplerTests").getChildFile("sine100ms.wav");
        const auto root = temp.getChildFile("SamplerFormatsTest");
        root.deleteRecursively();
        const auto kit = root.getChildFile("Piano");
        kit.createDirectory();
        for (auto name : { "Pno_C4.wav", "Pno_E4.wav", "Pno_G4.wav", "Pno_G4 (2).wav", "Other_C4.wav" })
            sine.copyFileTo(kit.getChildFile(name));
        juce::String rest;
        const bool names = formats::keyInName("Piano_C4_ff", &rest) == 60 && rest == "piano ff"
                           && formats::keyInName("Strings-F#3") == 54 && formats::keyInName("Bass Db2") == 37
                           && formats::keyInName("Lead Cs5") == 73 && formats::keyInName("Kick") == -1
                           && formats::keyInName("Pad 060") == 60;
        const auto sfz = formats::audioFiles(kit.getChildFile("Pno_E4.wav"), root.getChildFile("cache"));
        const auto text = sfz.loadFileAsString();
        const bool mapped = text.contains("sample=Pno_C4.wav lokey=0 hikey=62 pitch_keycenter=60")
                            && text.contains("sample=Pno_E4.wav lokey=63 hikey=65 pitch_keycenter=64")
                            && text.contains("lokey=66 hikey=127 pitch_keycenter=67 seq_length=2") && !text.contains("Other");
        // The files do not loop: measured within their first 0.08 s
        auto early = [](const juce::AudioBuffer<float>& b) {
            juce::AudioBuffer<float> part(1, 4096);
            part.copyFrom(0, 0, b, 0, 0, 4096);
            return frequency(part, 0);
        };
        p->loadInstrument(kit.getChildFile("Pno_E4.wav"));
        const double onE = early(play(*p, { juce::MidiMessage::noteOn(1, 64, (juce::uint8) 100) }));
        p->reset();
        const double belowG = early(play(*p, { juce::MidiMessage::noteOn(1, 66, (juce::uint8) 100) }));
        check(names && mapped && std::abs(onE - 440.0) < 1.0 && std::abs(belowG - 415.3) < 1.0,
              juce::String::formatted("Audio files: keys from names, ranges halfway between; E4's file on its key %.1f Hz, "
                                      "key 66 from G4's %.1f Hz (415.3)", onE, belowG));

        // DecentSampler: tuning +12 on a sample of keys 60-72, the groups' volume, a disabled group left out
        root.getChildFile("ds").getChildFile("Samples").createDirectory();
        sine.copyFileTo(root.getChildFile("ds").getChildFile("Samples").getChildFile("a.wav"));
        const auto preset = root.getChildFile("ds").getChildFile("Test.dspreset");
        preset.replaceWithText(R"(<?xml version="1.0"?>
<DecentSampler minVersion="1.0.0">
  <groups volume="-6dB" attack="0.01" release="0.2">
    <group>
      <sample path="Samples\a.wav" rootNote="69" loNote="60" hiNote="72" tuning="12" loopEnabled="true" loopStart="0" loopEnd="4799"/>
    </group>
    <group enabled="false">
      <sample path="Samples/a.wav" rootNote="50" loNote="0" hiNote="59"/>
    </group>
    <group seqMode="round_robin" tags="rr">
      <sample path="Samples/a.wav" rootNote="90" loNote="90" hiNote="90" seqPosition="1"/>
      <sample path="Samples/a.wav" rootNote="90" loNote="90" hiNote="90" seqPosition="2" silencedByTags="rr"/>
    </group>
  </groups>
</DecentSampler>)");
        auto d = make();
        const bool dsLoaded = d->loadInstrument(preset);
        const double up = frequency(play(*d, { juce::MidiMessage::noteOn(1, 69, (juce::uint8) 100) }), 0);
        d->reset();
        const float off = play(*d, { juce::MidiMessage::noteOn(1, 50, (juce::uint8) 100) }).getMagnitude(0, 0, 48000);
        const auto dsText = formats::decentSampler(preset, root.getChildFile("cache")).loadFileAsString();
        check(dsLoaded && std::abs(up - 880.0) < 2.0 && off < 1e-6f && d->numRegions() == 3 && dsText.contains("volume=-6 ")
                  && dsText.contains("ampeg_attack=0.01") && dsText.contains("seq_length=2 seq_position=2")
                  && dsText.contains("group=1000") && dsText.contains("off_by=1000"),
              juce::String::formatted("DecentSampler: %.1f Hz on key 69 with tuning +12, key 50 (disabled group) %.1e, %d regions",
                                      up, off, d->numRegions()));

        // The instrument's own screen: knobs moving volume, pan and an effect, a button turning a group on,
        // a MIDI controller moving a knob, the host parameters and the saved state
        const auto uiPreset = root.getChildFile("ds").getChildFile("Screen.dspreset");
        uiPreset.replaceWithText(R"(<?xml version="1.0"?>
<DecentSampler>
  <ui width="600" height="300" bgColor="FF202020">
    <tab>
      <label x="10" y="10" width="100" height="20" text="Test"/>
      <labeled-knob x="10" y="40" width="80" height="90" label="Volume" minValue="0" maxValue="1" value="1">
        <binding type="amp" level="instrument" position="0" parameter="AMP_VOLUME"/>
      </labeled-knob>
      <labeled-knob x="100" y="40" width="80" height="90" label="Pan" minValue="-100" maxValue="100" value="0">
        <binding type="amp" level="instrument" position="0" parameter="PAN"/>
      </labeled-knob>
      <labeled-knob x="190" y="40" width="80" height="90" label="Tone" minValue="0" maxValue="1" value="1">
        <binding type="effect" level="instrument" position="0" parameter="FX_FILTER_FREQUENCY"
                 translationOutputMin="100" translationOutputMax="22000"/>
      </labeled-knob>
      <button x="280" y="40" width="80" height="30" value="0">
        <state name="Low off"><binding type="amp" level="group" position="1" parameter="ENABLED" translation="fixed_value" translationValue="false"/></state>
        <state name="Low on"><binding type="amp" level="group" position="1" parameter="ENABLED" translation="fixed_value" translationValue="true"/></state>
      </button>
    </tab>
    <keyboard><color loNote="60" hiNote="72" color="FF00FF00"/></keyboard>
  </ui>
  <groups>
    <group>
      <sample path="Samples/a.wav" rootNote="69" loNote="60" hiNote="72" loopEnabled="true" loopStart="0" loopEnd="4799"/>
    </group>
    <group enabled="false">
      <sample path="Samples/a.wav" rootNote="45" loNote="40" hiNote="50" loopEnabled="true" loopStart="0" loopEnd="4799"/>
    </group>
  </groups>
  <effects><effect type="lowpass" frequency="22000"/></effects>
  <midi><cc number="1"><binding type="control" level="ui" position="1" parameter="VALUE" translationOutputMin="0" translationOutputMax="1"/></cc></midi>
</DecentSampler>)");
        auto u = make();
        auto level = [&](int key, int ch = 0) {
            u->reset();
            const auto b = play(*u, { juce::MidiMessage::noteOn(1, key, (juce::uint8) 127) });
            return b.getMagnitude(ch, 24000, 24000);
        };
        const bool uiLoaded = u->loadInstrument(uiPreset);
        const auto screen = u->screen();
        const bool shape = screen != nullptr && screen->elements.size() == 5 && screen->width == 600
                           && screen->elements[1].slot == 0 && screen->elements[4].slot == 3 && screen->keyColours.size() == 1;
        const float full = level(69);
        u->setControl(1, 0, 0.5);
        const float half = level(69);
        u->setControl(1, 0, 1.0);
        u->setControl(2, 0, -100.0);
        const float left = level(69, 0), right = level(69, 1);
        u->setControl(2, 0, 0.0);
        u->setControl(3, 0, 0.0);   // the lowpass down to 100 Hz
        const float dull = level(69);
        u->setControl(3, 0, 1.0);
        const float lowOff = level(45);
        u->setControl(4, 0, 1.0);
        const float lowOn = level(45);
        check(uiLoaded && shape && full > 0.1f && std::abs(half / full - 0.5f) < 0.03f && right < full * 0.01f && left > full * 0.5f
                  && dull < full * 0.05f && lowOff < 1e-6f && lowOn > 0.1f,
              juce::String::formatted("Screen: volume knob at 0.5 gives %.3f of full, pan hard left %.3f / %.4f, "
                                      "lowpass at 100 Hz %.4f, the low group %.1e off and %.3f on",
                                      half / full, left / full, right / full, dull / full, lowOff, lowOn));

        // A MIDI controller moves the volume knob; the host's parameter for it follows the knob and moves it
        juce::MidiBuffer cc;
        juce::AudioBuffer<float> buf(2, 512);
        cc.addEvent(juce::MidiMessage::controllerEvent(1, 1, 0), 0);
        u->processBlock(buf, cc);
        const double byMidi = screen->get(1);
        set(*u, ParamId::slot(0).toRawUTF8(), 0.25f);
        const double byHost = screen->get(1);
        u->setControl(1, 0, 0.75);
        const float slot = u->state.getRawParameterValue(ParamId::slot(0))->load();
        // Saved and opened again: the values come back
        juce::MemoryBlock saved;
        u->getStateInformation(saved);
        auto v = make();
        v->setStateInformation(saved.getData(), (int) saved.getSize());
        v->finishLoading();
        const bool restored = v->screen() != nullptr && std::abs(v->screen()->get(1) - 0.75) < 1e-6
                              && std::abs(v->screen()->get(4) - 1.0) < 1e-6;
        check(byMidi == 0.0 && std::abs(byHost - 0.25) < 1e-6 && std::abs(slot - 0.75f) < 1e-6f && restored,
              juce::String::formatted("Screen controls: MIDI CC1 sets the knob to %.2f, the host parameter to %.2f, "
                                      "the knob moves the parameter to %.2f; restored ", byMidi, byHost, slot)
                  + (restored ? "yes" : "no"));

        // An SFZ's own controller: its name, first value and what it moves
        const auto own = root.getChildFile("ds").getChildFile("Own.sfz");
        own.replaceWithText("<control> label_cc20=Body Level set_cc20=64\n"
                            "<region> sample=Samples/a.wav pitch_keycenter=69 loop_mode=loop_continuous volume=-40 volume_oncc20=40\n");
        auto o = make();
        o->loadInstrument(own);
        const auto sfzScreen = o->screen();
        auto ownLevel = [&] {
            o->reset();
            return play(*o, { juce::MidiMessage::noteOn(1, 69, (juce::uint8) 127) }).getMagnitude(0, 24000, 24000);
        };
        const float at64 = ownLevel();
        o->setControl(0, 0, 1.0);
        const float atFull = ownLevel();
        check(sfzScreen != nullptr && sfzScreen->generic && sfzScreen->elements.size() == 1
                  && sfzScreen->elements[0].xml.getStringAttribute("label") == "Body Level"
                  && std::abs(at64 / atFull - std::pow(10.0f, (40.0f * 64.0f / 127.0f - 40.0f) / 20.0f)) < 0.01f,
              "SFZ controller: \"" + (sfzScreen != nullptr ? sfzScreen->elements[0].xml.getStringAttribute("label") : juce::String())
                  + juce::String::formatted("\", set_cc20=64 plays at %.3f of full (0.102)", at64 / atFull));

        // An SFZ of an ARIA bank: the bank's $sample_dir, includes inside includes, and the controls of its screen
        // (one named by the SFZ, one by the text over it, a menu, a button; a parameter that is no controller left out)
        {
        const auto bank = root.getChildFile("bank");
        auto write = [&](const char* path, const juce::String& text) {
            const auto f = bank.getChildFile(path);
            f.getParentDirectory().createDirectory();
            f.replaceWithText(text);
            return f;
        };
        bank.getChildFile("Samples").createDirectory();
        root.getChildFile("ds/Samples/a.wav").copyFileTo(bank.getChildFile("Samples/a.wav"));
        write("Test.bank.xml", "<?xml version=\"1.0\" ?>\n<Key>00FF</Key>\n<AriaBank name=\"Test\">\n"
                               "<Define name=\"$sample_dir\" value=\"../Samples\"/>\n"
                               "<AriaProgram name=\"Other\" gui=\"GUI/none.xml\"><AriaElement path=\"Programs/other.sfz\"/></AriaProgram>\n"
                               "<AriaProgram name=\"One\" gui=\"GUI/one.xml\"><AriaElement path=\"Programs/one.sfz\"/></AriaProgram>\n"
                               "</AriaBank>\n");
        write("GUI/one.xml", "<GUI w=\"775\" h=\"335\"><StaticText x=\"9\" y=\"10\" w=\"100\" h=\"18\" text=\"SECTION\"/>\n"
                             "<StaticText x=\"9\" y=\"27\" w=\"100\" h=\"18\" text=\"Body\"/><Knob param=\"200\" x=\"42\" y=\"50\"/>\n"
                             "<StaticText x=\"109\" y=\"27\" w=\"100\" h=\"18\" text=\"Volume\"/><Knob param=\"20\" x=\"142\" y=\"50\"/>\n"
                             "<OptionMenu param=\"21\" x=\"300\" y=\"50\" w=\"90\"><OptionItem name=\"Soft\" value=\"0\"/><OptionItem name=\"Loud\" value=\"1.0\"/></OptionMenu>\n"
                             "<OnOffButton param=\"22\" x=\"400\" y=\"50\"/><Knob param=\"*transpose\" x=\"500\" y=\"50\"/></GUI>\n");
        const auto one = write("Programs/one.sfz", "<control> default_path=$sample_dir/ label_cc20=Kick Volume label_cc30=Hidden\n"
                                                   "set_cc20=127 set_hdcc21=0.25 set_cc22=127 set_cc200=127\n"
                                                   "#define $KEY 69\n#include \"maps/a.sfz\"\n");
        write("Programs/maps/a.sfz", "#include \"maps/b.sfz\"\n");
        write("Programs/maps/b.sfz", "<region> sample=a.wav key=$KEY pitch_keycenter=69 loop_mode=loop_continuous volume=-40 volume_oncc21=40 locc22=64\n");
        auto q = make();
        q->loadInstrument(one);
        const auto aria = q->screen();
        juce::StringArray names;
        if (aria != nullptr)
            for (const auto& e : aria->elements)
                names.add(e.xml.getStringAttribute("label"));
        check(names.joinIntoString(",") == "Body,Kick Volume,CC 21,CC 22,Hidden" && aria->elements[2].kind == instui::Kind::menu
                  && aria->elements[2].choices.joinIntoString(",") == "Soft,Loud" && aria->elements[3].kind == instui::Kind::button
                  && aria->get(3) == 1.0 && aria->get(0) == 1.0,
              "ARIA screen: controls " + names.joinIntoString(","));
        auto level = [&] {
            q->reset();
            return play(*q, { juce::MidiMessage::noteOn(1, 69, (juce::uint8) 127) }).getMagnitude(0, 24000, 24000);
        };
        const float first = level();            // cc21 at 0.25, between the menu's two values
        q->setControl(2, 0, 2.0);
        const float loud = level();
        q->setControl(3, 0, 0.0);
        const float off = level();
        check(loud > 0.1f && std::abs(first / loud - std::pow(10.0f, -30.0f / 20.0f)) < 0.005f && off < 1.0e-5f,
              juce::String::formatted("ARIA bank: $sample_dir found (%.2f), first value kept (%.4f, 0.0316), button off %.5f",
                                      loud, first / loud, off));
        // Its screen as it is drawn: every part in place, two of them on one controller's control
        const auto& drawn = aria->ariaScreen;
        const auto knobs = std::count_if(drawn.parts.begin(), drawn.parts.end(), [](const aria::Part& a) { return a.kind == aria::Part::knob; });
        check(drawn.width == 775 && drawn.parts.size() == 7 && knobs == 2 && aria->elementForCc(21) == 2
                  && aria->elementValue(2, 0.9f) == 2.0 && aria->elementValue(3, 1.0f) == 1.0 && aria->elementForCc(99) < 0,
              "ARIA screen: " + juce::String((int) drawn.parts.size()) + " parts to draw, each on its control");

        // The same screen with its pictures there: its controls move the instrument, and follow it; the rows show the same
        auto picture = [&](const juce::String& name, int w, int h) {
            juce::FileOutputStream os(bank.getChildFile("GUI").getChildFile(name));
            juce::PNGImageFormat().writeImageToStream(juce::Image(juce::Image::RGB, w, h, true, juce::SoftwareImageType()), os);
        };
        picture("knob.png", 30, 300);
        picture("handle.png", 12, 6);
        picture("slot.png", 12, 128);
        picture("button.png", 30, 60);
        write("GUI/drawn.xml", "<GUI w=\"775\" h=\"335\"><Knob param=\"200\" x=\"42\" y=\"50\" image=\"knob.png\" frames=\"10\"/>\n"
                               "<Slider param=\"20\" x=\"100\" y=\"50\" w=\"12\" h=\"128\" orientation=\"vertical\" image_handle=\"handle.png\" image_bg=\"slot.png\"/>\n"
                               "<OptionMenu param=\"21\" x=\"300\" y=\"50\" w=\"90\" h=\"18\"><OptionItem name=\"Soft\" value=\"0\"/><OptionItem name=\"Loud\" value=\"1.0\"/></OptionMenu>\n"
                               "<OnOffButton param=\"22\" x=\"400\" y=\"50\" w=\"30\" h=\"30\" image=\"button.png\"/></GUI>\n");
        write("Drawn.bank.xml", "<AriaBank name=\"Drawn\"><Define name=\"$sample_dir\" value=\"../Samples\"/>"
                                "<AriaProgram name=\"Drawn\" gui=\"GUI/drawn.xml\"><AriaElement path=\"Drawn/one.sfz\"/></AriaProgram></AriaBank>");
        bank.getChildFile("Programs").copyDirectoryTo(bank.getChildFile("Drawn"));
        {
            auto w = make();
            w->loadInstrument(bank.getChildFile("Drawn/one.sfz"));
            std::unique_ptr<juce::AudioProcessorEditor> ed(w->createEditor());
            std::vector<juce::Slider*> sliders;
            std::vector<juce::ComboBox*> menus;
            std::function<void(juce::Component&)> look = [&](juce::Component& c) {
                for (auto* child : c.getChildren())
                {
                    // On the instrument's own screen, a control stands on a surface of the screen's size
                    if (c.getWidth() == 775 && c.getHeight() == 335)
                    {
                        if (auto* sl = dynamic_cast<juce::Slider*>(child)) sliders.push_back(sl);
                        if (auto* cb = dynamic_cast<juce::ComboBox*>(child)) menus.push_back(cb);
                    }
                    look(*child);
                }
            };
            look(*ed);
            const bool found = sliders.size() == 2 && menus.size() == 1;
            const auto m = w->screen();
            const bool firsts = found && sliders[1]->getValue() == 1.0 && menus[0]->getSelectedId() == 1 && std::abs(m->ccValue(2) - 0.25f) < 1.0e-6f;
            if (found)
            {
                sliders[1]->setValue(0.25, juce::sendNotificationSync);
                menus[0]->setSelectedId(2, juce::sendNotificationSync);
            }
            const float slot = w->state.getRawParameterValue(ParamId::slot(1))->load();
            check(firsts && std::abs(m->ccValue(1) - 0.25f) < 1.0e-6f && m->ccValue(2) == 1.0f && std::abs(slot - 0.25f) < 1.0e-6f
                      && sliders[0]->getWidth() == 30 && sliders[0]->getHeight() == 30,
                  juce::String::formatted("ARIA screen drawn: %d sliders, %d menu; the slider moves its controller to %.2f and its host "
                                          "parameter to %.2f", (int) sliders.size(), (int) menus.size(), m->ccValue(1), slot));
            // Another instrument while the editor shows this one's screen
            w->loadInstrument(one);
            ed.reset();
        }
        bank.getChildFile("Drawn.bank.xml").deleteFile();
        bank.getChildFile("Drawn").deleteRecursively();

        // The library lists what the bank lists, by its names
        write("Programs/two.sfz", "<region> sample=../Samples/a.wav\n");
        write("Elsewhere/own.sfz", "<region> sample=../Samples/a.wav\n");
        Library lib(root.getChildFile("aria-library"));
        juce::StringArray listed, inside;
        for (const auto& f : lib.instrumentsIn(bank))
            listed.add(f.getFileName() + "=" + lib.title(f).name + "/" + lib.title(f).from);
        for (const auto& f : lib.instrumentsIn(bank.getChildFile("Programs")))
            inside.add(f.getFileName());
        check(listed.joinIntoString(",") == "own.sfz=own/Elsewhere,one.sfz=One/Test" && inside.joinIntoString(",") == "one.sfz"
                  && Library::neighbour(one, 1) == one,
              "ARIA library: " + listed.joinIntoString(",") + "; in Programs " + inside.joinIntoString(","));

        // Read in the background: a bounce has its first note, a save meanwhile (or while the file is missing) keeps
        // the controls, and of two asked for in a row the last one plays
        q->setControl(3, 0, 1.0);
        q->setControl(1, 0, 0.625);
        q->setControl(2, 0, 2.0);
        juce::MemoryBlock saved, again;
        q->getStateInformation(saved);
        auto restore = [&](SamplerProcessor& to, const juce::MemoryBlock& from) { to.setStateInformation(from.getData(), (int) from.getSize()); };
        auto bounce = make();
        bounce->setNonRealtime(true);
        restore(*bounce, saved);
        const float start = play(*bounce, { juce::MidiMessage::noteOn(1, 69, (juce::uint8) 127) }).getMagnitude(0, 0, 2400);
        auto quick = make();
        restore(*quick, saved);
        quick->getStateInformation(again);
        auto after = make();
        restore(*after, again);
        const bool kept = after->finishLoading() && std::abs(after->screen()->get(1) - 0.625) < 1.0e-6;
        const auto away = one.getSiblingFile("away.sfz");
        one.moveFileTo(away);
        restore(*quick, saved);
        const bool missing = !quick->finishLoading();
        quick->getStateInformation(again);
        away.moveFileTo(one);
        restore(*after, again);
        const bool back = after->finishLoading() && after->screen() != nullptr && std::abs(after->screen()->get(1) - 0.625) < 1.0e-6;
        after->openInstrument(one);
        after->openInstrument(bank.getChildFile("Elsewhere/own.sfz"));
        after->finishLoading();
        check(start > 0.1f && kept && missing && back && after->instrumentFile().getFileName() == "own.sfz" && after->screen() == nullptr,
              juce::String::formatted("Loading: a bounce sounds from its start (%.2f), controls kept in a save meanwhile %d, "
                                      "over a missing file %d, the last one asked for plays", start, (int) kept, (int) back));

        const auto keys = keymap::scan(one);
        check(keys[69] == keymap::plays && keys[60] == keymap::none, "Key band: an #include inside an #include counts from the opened file");
        }
        root.deleteRecursively();
    }
    {
        // Instruments that are damaged or made to do harm: refused or played, without a crash, an endless wait or a
        // sound beyond measure
        const auto root = juce::File(juce::SystemStats::getEnvironmentVariable("TEMP", juce::File::getSpecialLocation(
                                         juce::File::tempDirectory).getFullPathName())).getChildFile("SamplerGuardTest");
        root.deleteRecursively();
        root.createDirectory();
        auto p = make();   // writes the sine sample
        root.getSiblingFile("TuneSamplerTests").getChildFile("sine100ms.wav").copyFileTo(root.getChildFile("a.wav"));
        const juce::String sample = "<region> sample=a.wav lokey=0 hikey=127 pitch_keycenter=69 ";
        auto preset = [](const juce::String& effects, const juce::String& tab = {}) {
            return "<DecentSampler><ui><tab>" + tab + "</tab></ui><groups><group><sample path=\"a.wav\" rootNote=\"69\"/></group></groups><effects>"
                   + effects + "</effects></DecentSampler>";
        };
        juce::String defines, circle, targets;
        for (char c = 't'; c > 'a'; --c)
            defines = "#define $v" + juce::String::charToString(c) + " " + juce::String::repeatedString("$v" + juce::String::charToString(c - 1), 10) + "\n" + defines;
        for (int i = 0; i < 20; ++i)
        {
            circle << "<labeled-knob value=\"1\">";
            for (int j = 0; j < 20; ++j)
                circle << "<binding type=\"control\" level=\"ui\" position=\"" << j << "\" parameter=\"VALUE\"/>";
            circle << "</labeled-knob>";
        }
        for (int i = 0; i < 400; ++i)
            targets << "<labeled-knob value=\"nan\"><binding type=\"amp\" level=\"group\" position=\"" << i << "\" parameter=\"AMP_VOLUME\"/></labeled-knob>";
        const std::pair<const char*, juce::String> files[] = {
            { "offset.sfz", sample + "offset=99999999999 loop_mode=loop_continuous loop_start=5 loop_end=600" },
            { "tiny-loop.sfz", sample + "tune=9600 loop_mode=loop_continuous loop_start=5 loop_end=6 loop_crossfade=5" },
            { "numbers.sfz", "<control> label_cc600=x set_cc600=1 set_hdcc99999=1\n" + sample + "cutoff_oncc512=100 lfo70000_freq=2 eg60000_time1=1 fil65535_type=lpf_2p" },
            { "itself.sfz", "#define $a $a\n#define $b $b$b\n" + sample + "tune=$a pan=$b" },
            { "defines.sfz", "#define $va xxxxxxxx\n" + defines + sample + "label=$vt" },
            { "includes.sfz", "#include \"includes.sfz\"\n#include \"includes.sfz\"\n" + sample },
            { "deep.dspreset", juce::String::repeatedString("<DecentSampler>", 50000) },
            { "comment.dspreset", "<!-- " + juce::String::repeatedString("</a>", 60000) + " -->" + juce::String::repeatedString("<a>", 50000) },
            { "effects.dspreset", preset("<effect type=\"delay\" delayTime=\"nan\" stereoOffset=\"nan\" wetLevel=\"inf\"/><effect type=\"gain\" level=\"1000\"/>"
                                         "<effect type=\"lowpass\" frequency=\"nan\" resonance=\"inf\"/><effect type=\"phaser\" mix=\"nan\"/>") },
            { "delays.dspreset", preset(juce::String::repeatedString("<effect type=\"delay\" delayTime=\"1\"/>", 500)) },
            { "circle.dspreset", preset({}, circle) },
            { "targets.dspreset", preset({}, targets) } };
        juce::String wrong;
        for (const auto& [name, text] : files)
        {
            const auto f = root.getChildFile(name);
            f.replaceWithText(text);
            p->loadInstrument(f);
            const auto out = play(*p, { juce::MidiMessage::noteOn(1, 69, (juce::uint8) 127) });
            const float peak = std::max(out.getMagnitude(0, 0, 48000), out.getMagnitude(1, 0, 48000));
            if (!(peak < 100.0f))
                wrong << " " << name;
        }
        check(wrong.isEmpty(), "Harmful instruments: " + juce::String((int) std::size(files)) + " opened and played"
                                   + (wrong.isEmpty() ? juce::String() : ", wrong:" + wrong));

        // Names outside the system's code page, for the instrument's folder, its files and the cache
        const auto abroad = root.getChildFile(juce::String::fromUTF8(u8"\u30d4\u30a2\u30ce \u2605 \u00e9 \ud55c")), inside = abroad.getChildFile(juce::String::fromUTF8(u8"\u9332\u97f3"));
        inside.createDirectory();
        const auto wav = juce::String::fromUTF8(u8"\u97f3 \u00e9 A4.wav");
        root.getChildFile("a.wav").copyFileTo(inside.getChildFile(wav));
        const auto part = inside.getFileName() + "/" + wav;
        abroad.getChildFile("plain.sfz").replaceWithText("<region> sample=" + part + " pitch_keycenter=69");
        abroad.getChildFile(inside.getFileName() + ".sfz").replaceWithText("#include \"plain.sfz\"");
        abroad.getChildFile("p.dspreset").replaceWithText("<DecentSampler><groups><group><sample path=\"" + part + "\" rootNote=\"69\"/></group></groups></DecentSampler>");
        writeSoundFont(abroad.getChildFile("s.sf2"));
        // An SFZ in the system's code page rather than UTF-8 is read as far as it can be
        const char old[] = "<region> sample=a\xe9\xef.wav lokey\xef""0 key=60\n<region> sample=../a.wav key=69";
        abroad.getChildFile("old.sfz").replaceWithData(old, sizeof(old) - 1);
        juce::String silent;
        for (const auto& f : { abroad.getChildFile("plain.sfz"), abroad.getChildFile(inside.getFileName() + ".sfz"), abroad.getChildFile("p.dspreset"),
                               inside.getChildFile(wav), abroad.getChildFile("s.sf2"), abroad.getChildFile("old.sfz") })
        {
            const auto read = sampler::read({ f, 0, 0, {} }, abroad.getChildFile("cache"), 48000.0, 512, 16);
            p->loadInstrument(f, 0, 0);
            if (!read->ok || play(*p, { juce::MidiMessage::noteOn(1, 69, (juce::uint8) 127) }).getMagnitude(0, 0, 48000) < 0.05f)
                silent << " " << f.getFileName();
        }
        check(silent.isEmpty(), "Names in other scripts: six instruments play" + (silent.isEmpty() ? juce::String() : ", silent:" + silent));

        const auto folder = root.getChildFile("x");
        check(guard::within(folder, "\\\\server\\share\\a.png") == juce::File() && guard::within(folder, "//server/share/a.png") == juce::File()
                  && guard::within(folder, "\\\\?\\UNC\\server\\share\\a.png") == juce::File() && guard::within(folder, "/\\server/a.png") == juce::File()
                  && guard::within(folder, "..\\a.wav") == root.getChildFile("a.wav")
                  && guard::xml("<!DOCTYPE a [<!ENTITY b \"c\">]><a>&b;</a>") == nullptr && guard::xml("<a><b x='>'/><!-- <c> --></a>") != nullptr,
              "Paths to other computers and entities are not followed; those beside the instrument are");
        root.deleteRecursively();
    }
    std::printf("\n%s (%d failed)\n", failures == 0 ? "ALL PASSED" : "FAILED", failures);
    return failures == 0 ? 0 : 1;
}
