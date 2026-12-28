// Reading back the text a parameter shows. A host's own field hands the plugin what stands there, "50 %" or "8.0 kHz";
// without these JUCE takes the bare number, and 50 % becomes the maximum.
// For AudioParameterFloatAttributes::withValueFromStringFunction. The editors' own fields use ValueEntry.h.
#pragma once

#include <juce_core/juce_core.h>
#include <functional>

namespace ix
{
// "-3.5 dB", "−3.5" with the typographic minus, "+2", "1.25 kHz"
inline float typedNumber (const juce::String& text)
{
    const auto t = text.trim().replace (juce::String::fromUTF8 ("\xe2\x88\x92"), "-");
    return t.getFloatValue() * (t.containsIgnoreCase ("k") ? 1000.0f : 1.0f);
}

// Shown as "50 %", stored as 0.5
inline float typedPercent (const juce::String& text) { return typedNumber (text) * 0.01f; }

// Shown as "L30", "C" and "R30", stored as -1..1; "-30" is to the left too
inline float typedPan (const juce::String& text)
{
    const auto t = text.trim();
    if (t.startsWithIgnoreCase ("L")) return -typedPercent (t.substring (1));
    return typedPercent (t.startsWithIgnoreCase ("R") ? t.substring (1) : t);
}

// A number, or a word that stands for a value ("Off", "Full")
inline std::function<float (const juce::String&)> typedNumberOr (const char* word, float value)
{
    return [word, value] (const juce::String& t) { return t.containsIgnoreCase (word) ? value : typedNumber (t); };
}
} // namespace ix
