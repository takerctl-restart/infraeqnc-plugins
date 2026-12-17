// State saved before Division became a plain number (no stateVersion; Division = index into the nine common
// divisions) must come back as the same division. New state must round-trip unchanged.
#include "../Source/PluginProcessor.h"

static int failures = 0;
static void check (bool ok, const char* what)
{
    std::printf ("[%s] %s\n", ok ? "PASS" : "FAIL", what);
    if (! ok) ++failures;
}

static int plain (FineTuneProcessor& p, const char* id)
{
    auto* prm = p.apvts.getParameter (id);
    return juce::roundToInt (prm->convertFrom0to1 (prm->getValue()));
}

static juce::MemoryBlock binary (const juce::XmlElement& xml)
{
    juce::MemoryBlock mb;
    juce::AudioProcessor::copyXmlToBinary (xml, mb);
    return mb;
}

int main()
{
    juce::ScopedJuceInitialiser_GUI init;

    {   // Version 1: index 4 meant 24 divisions, index 6 meant 41
        for (auto [index, want] : { std::pair { 0, 12 }, std::pair { 4, 24 }, std::pair { 6, 41 }, std::pair { 8, 72 } })
        {
            juce::XmlElement xml ("FineTune");
            for (auto [id, v] : { std::pair { "ref", 440.0 }, std::pair { "division", (double) index },
                                  std::pair { "steps", 3.0 }, std::pair { "fine", 0.0 } })
            {
                auto* e = xml.createNewChildElement ("PARAM");
                e->setAttribute ("id", id);
                e->setAttribute ("value", v);
            }
            FineTuneProcessor p;
            const auto mb = binary (xml);
            p.setStateInformation (mb.getData(), (int) mb.getSize());
            check (plain (p, "division") == want && plain (p, "steps") == 3,
                   (juce::String ("old index ") + juce::String (index) + " -> " + juce::String (want) + " divisions, steps kept").toRawUTF8());
        }
    }

    {   // Version 2 round trip with a division that was not a choice before
        FineTuneProcessor a;
        a.apvts.getParameter ("division")->setValueNotifyingHost (a.apvts.getParameter ("division")->convertTo0to1 (7.0f));
        a.apvts.getParameter ("steps")->setValueNotifyingHost (a.apvts.getParameter ("steps")->convertTo0to1 (-5.0f));
        juce::MemoryBlock mb;
        a.getStateInformation (mb);
        FineTuneProcessor b;
        b.setStateInformation (mb.getData(), (int) mb.getSize());
        check (plain (b, "division") == 7 && plain (b, "steps") == -5, "7 divisions, -5 steps round-trip");
    }

    std::printf ("\n%s (%d failed)\n", failures == 0 ? "ALL PASSED" : "FAILED", failures);
    return failures == 0 ? 0 : 1;
}
