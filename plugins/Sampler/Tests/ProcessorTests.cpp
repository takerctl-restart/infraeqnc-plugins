// The sampler's own controls around sfizz: Transpose, Velocity, Pan and Width, with the looped 440 Hz sine of
// Tests/HostSetup.cpp as the instrument.
#include "../Source/PluginProcessor.h"
#include "../Source/Library.h"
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
        check(appData.isEmpty() || Library::defaultDir() == juce::File(appData).getChildFile("infraeqnc/Sampler"),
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

        const auto found = Library::instrumentsIn(kit);
        const auto next = Library::neighbour(kit.getChildFile("c.sfz"), 1), prev = Library::neighbour(kit.getChildFile("a.sfz"), -1);
        check(found.size() == 4 && found[0].getFileName() == "a.sfz" && next.getFileName() == "a.sfz" && prev.getFileName() == "c.sfz",
              "Library folder: " + juce::String(found.size()) + " instruments found (with the one inside), after c comes "
                  + next.getFileName() + ", before a comes " + prev.getFileName());
        root.deleteRecursively();
    }
    std::printf("\n%s (%d failed)\n", failures == 0 ? "ALL PASSED" : "FAILED", failures);
    return failures == 0 ? 0 : 1;
}
