// Checks ix::valueFromText (shared/infraeqnc/ValueEntry.h) against the cases shared with the demo's
// JavaScript (value-text-cases.json), so typing a value behaves the same in the VST3 and in the browser.
//   ValueEntryTests <path to value-text-cases.json>
#include <juce_audio_processors/juce_audio_processors.h>
#include "infraeqnc/ValueEntry.h"

static std::unique_ptr<juce::RangedAudioParameter> makeParam (const juce::var& d)
{
    const auto kind = d["kind"].toString();
    const juce::ParameterID id { "p", 1 };
    if (kind == "choice")
    {
        juce::StringArray names;
        for (auto& o : *d["options"].getArray()) names.add (o.toString());
        return std::make_unique<juce::AudioParameterChoice> (id, "p", names, (int) d["default"]);
    }
    if (kind == "bool")
        return std::make_unique<juce::AudioParameterBool> (id, "p", (bool) d["default"]);
    if (kind == "int")
        return std::make_unique<juce::AudioParameterInt> (id, "p", (int) d["min"], (int) d["max"], (int) d["default"]);
    // Percent parameters show "60 %" for 0.6, as the plugins' text functions do
    auto attr = juce::AudioParameterFloatAttributes();
    if (d["unit"].toString() == "pct")
        attr = attr.withStringFromValueFunction ([] (float v, int) { return juce::String (juce::roundToInt (v * 100.0f)) + " %"; });
    return std::make_unique<juce::AudioParameterFloat> (id, "p", juce::NormalisableRange<float> ((float) d["min"], (float) d["max"]),
                                                        (float) d["default"], attr);
}

int main (int argc, char** argv)
{
    if (argc < 2) { std::puts ("usage: ValueEntryTests <value-text-cases.json>"); return 2; }
    const auto spec = juce::JSON::parse (juce::File (juce::String (juce::CharPointer_UTF8 (argv[1]))));
    if (! spec.isObject()) { std::puts ("cannot read the cases"); return 2; }

    int failed = 0, count = 0;
    for (auto& c : *spec["cases"].getArray())
    {
        const auto name = c[0].toString();
        const auto typed = c[1].toString();
        auto p = makeParam (spec["params"][juce::Identifier (name)]);
        const auto got = ix::valueFromText (*p, typed);
        const bool ok = c[2].isVoid() ? ! got.has_value()
                                      : got.has_value() && std::abs (*got - (double) c[2]) < 1e-5;
        ++count;
        if (! ok)
        {
            ++failed;
            std::printf ("FAIL %s \"%s\": got %s, want %s\n", name.toRawUTF8(), typed.toRawUTF8(),
                         got ? juce::String (*got).toRawUTF8() : "nothing", c[2].toString().toRawUTF8());
        }
    }
    std::printf (failed ? "%d failed\n" : "all %d passed\n", failed ? failed : count);
    return failed ? 1 : 0;
}
