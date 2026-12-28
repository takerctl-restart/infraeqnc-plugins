// What a host sees of a plugin, checked the same way for every plugin (built once per plugin as <Name>HostTests):
//  - the latency reported before prepareToPlay is the one reported after it at 48 kHz, so a host that asks early
//    lines the track up correctly,
//  - reset() (the host's stop and seek) clears what is still sounding: silence in gives silence out right after,
//  - saved state comes back with every parameter as it was,
//  - the text a host shows for a value names the same value when it is typed back ("50 %", "8.0 kHz", "Off"),
//  - empty or broken saved state is refused without a crash, leaving the parameters valid and the output finite.
// pluginval checks the general rules of the format; these are the promises of these plugins.
#include "infraeqnc/ValueEntry.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <cstdio>
#include <memory>
#include <random>

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();
#ifdef INFRAEQNC_HOST_SETUP
// An instrument needs something to play: the plugin's own Tests/HostSetup.cpp gives it a small one
void hostTestSetup (juce::AudioProcessor&);
#endif

namespace
{
int failures = 0;

void check (bool ok, const juce::String& what)
{
    std::printf ("[%s] %s\n", ok ? "PASS" : "FAIL", what.toRawUTF8());
    if (! ok) ++failures;
}

std::unique_ptr<juce::AudioProcessor> make()
{
    std::unique_ptr<juce::AudioProcessor> p (createPluginFilter());
#ifdef INFRAEQNC_HOST_SETUP
    hostTestSetup (*p);
#endif
    return p;
}

int channels (juce::AudioProcessor& p) { return juce::jmax (p.getTotalNumInputChannels(), p.getTotalNumOutputChannels()); }

// Plays numSamples through the plugin in blocks; noise (when given) feeds every input channel, sidechain included,
// and an instrument (a plugin that takes MIDI) gets a held middle C instead. Returns the output peak.
float play (juce::AudioProcessor& p, int numSamples, std::mt19937* noise)
{
    std::normal_distribution<float> nd (0.0f, 0.2f);
    juce::AudioBuffer<float> buf (channels (p), 512);
    juce::MidiBuffer midi;
    float peak = 0.0f;
    for (int done = 0; done < numSamples; done += 512)
    {
        buf.clear();
        if (noise != nullptr)
            for (int c = 0; c < p.getTotalNumInputChannels(); ++c)
                for (int i = 0; i < 512; ++i)
                    buf.setSample (c, i, nd (*noise));
        midi.clear();
        if (noise != nullptr && done == 0 && p.acceptsMidi())
            midi.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
        p.processBlock (buf, midi);
        for (int c = 0; c < p.getTotalNumOutputChannels(); ++c)
        {
            for (int i = 0; i < 512; ++i)
                if (! std::isfinite (buf.getSample (c, i))) return std::numeric_limits<float>::infinity();
            peak = juce::jmax (peak, buf.getMagnitude (c, 0, 512));
        }
    }
    return peak;
}

void testLatency()
{
    auto p = make();
    const int early = p->getLatencySamples();
    p->prepareToPlay (48000.0, 512);
    const int prepared = p->getLatencySamples();
    check (early == prepared, juce::String::formatted ("latency before prepareToPlay %d = after it at 48 kHz %d", early, prepared));
}

void testReset()
{
    auto p = make();
    p->prepareToPlay (48000.0, 512);
    std::mt19937 rng (1);
    const float loud = play (*p, 48000, &rng);
    p->reset();
    const float after = play (*p, 48000 / 2, nullptr);
    check (loud > 0.01f && after < 1e-5f,
           juce::String::formatted ("reset clears the sound: peak while playing %.3f, silence right after reset %.2e (limit 1e-5)",
                                    loud, after));
}

void testState()
{
    auto a = make();
    std::mt19937 rng (2);
    std::uniform_real_distribution<float> u (0.0f, 1.0f);
    for (auto* prm : a->getParameters())
    {
        float v = u (rng);
        const int steps = prm->getNumSteps();
        if ((prm->isDiscrete() || prm->isBoolean()) && steps > 1)
            v = (float) juce::roundToInt (v * (float) (steps - 1)) / (float) (steps - 1);   // a value the parameter can hold
        prm->setValueNotifyingHost (v);
    }
    juce::MemoryBlock saved;
    a->getStateInformation (saved);

    auto b = make();
    b->setStateInformation (saved.getData(), (int) saved.getSize());
    int differ = 0;
    juce::String first;
    const auto pa = a->getParameters(), pb = b->getParameters();
    for (int i = 0; i < pa.size(); ++i)
        if (std::abs (pa[i]->getValue() - pb[i]->getValue()) > 1e-4f)
        {
            if (differ++ == 0) first = " (first: " + pa[i]->getName (40) + ")";
        }
    check (pa.size() == pb.size() && differ == 0,
           juce::String::formatted ("saved state restores all %d parameters, %d differ", pa.size(), differ) + first);
}

void testText()
{
    auto p = make();
    int wrong = 0;
    juce::String all;
    for (auto* prm : p->getParameters())
        for (int i = 0; i <= 200; ++i)
        {
            // Compared as positions: what is shown is rounded, by a few percent of the way at the most
            const float at = (float) i / 200.0f;
            const auto shown = prm->getText (at, 64);
            const float back = prm->getValueForText (shown);
            const auto again = prm->getText (back, 64);
            // The same words in the editor's own fields; a switched-off filter's "Off" is its default there
            bool field = true;
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (prm); ranged != nullptr && ! shown.equalsIgnoreCase ("off"))
            {
                const auto v = ix::valueFromText (*ranged, shown);
                const float to = v ? ranged->convertTo0to1 (ranged->getNormalisableRange().snapToLegalValue (*v)) : -1.0f;
                field = std::abs (to - at) < 0.03f || (v && prm->getText (to, 64) == shown);
            }
            if (field && (shown == again || std::abs (back - at) < 0.03f)) continue;
            if (wrong++ < 400) all << "\n         " << prm->getName (40) << ": " << shown << " -> " << (field ? again : juce::String ("something else in the editor"));
            break; // one example per parameter
        }
    check (wrong == 0, juce::String::formatted ("text typed back names the same value, %d parameters do not", wrong) + all);
}

void testBrokenState()
{
    auto p = make();
    std::mt19937 rng (3);
    std::uniform_int_distribution<int> byte (0, 255);
    juce::MemoryBlock junk (2000);
    for (size_t i = 0; i < junk.getSize(); ++i) static_cast<unsigned char*> (junk.getData())[i] = (unsigned char) byte (rng);

    p->setStateInformation (nullptr, 0);
    p->setStateInformation (junk.getData(), (int) junk.getSize());
    juce::MemoryBlock half;
    make()->getStateInformation (half);
    p->setStateInformation (half.getData(), (int) half.getSize() / 2);

    bool valid = true;
    for (auto* prm : p->getParameters())
        valid = valid && std::isfinite (prm->getValue()) && prm->getValue() >= 0.0f && prm->getValue() <= 1.0f;
    p->prepareToPlay (48000.0, 512);
    std::mt19937 noise (4);
    const float peak = play (*p, 48000, &noise);
    check (valid && std::isfinite (peak), "empty, random and cut-off state is survived: parameters valid, output finite");
}
} // namespace

int main()
{
    juce::ScopedJuceInitialiser_GUI init;
    testLatency();
    testReset();
    testState();
    testText();
    testBrokenState();
    std::printf ("\n%s (%d failed)\n", failures == 0 ? "ALL PASSED" : "FAILED", failures);
    return failures == 0 ? 0 : 1;
}
