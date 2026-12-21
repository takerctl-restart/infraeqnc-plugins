#pragma once

#include <juce_core/juce_core.h>
#include <array>

// What each key does in an SFZ instrument, for the band over the keyboard: plays a sound, switches
// articulations (a keyswitch), or nothing. Read from the file's text with its #define and #include,
// following the header levels (global, master, group, region); sfizz itself does not say.
namespace keymap {

enum Kind : juce::uint8 { none = 0, plays = 1, keyswitch = 2 };
using Keys = std::array<juce::uint8, 128>;

Keys scan(const juce::File& sfz);

// A key as SFZ writes it: a number, or a note name such as c4, c#4, db4 (c4 = 60); -1 if neither
int parseKey(const juce::String& text);

} // namespace keymap
