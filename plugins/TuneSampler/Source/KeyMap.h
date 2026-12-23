#pragma once

#include <juce_core/juce_core.h>
#include <array>
#include <map>
#include <vector>

// What each key does in an SFZ instrument, for the band over the keyboard: plays a sound, switches
// articulations (a keyswitch), or nothing. Read from the file's text with its #define and #include,
// following the header levels (global, master, group, region); sfizz itself does not say.
namespace keymap {

enum Kind : juce::uint8 { none = 0, plays = 1, keyswitch = 2 };
using Keys = std::array<juce::uint8, 128>;

// $names and what they stand for, set from outside the file (an ARIA bank does)
using Defines = std::map<juce::String, juce::String>;
constexpr int numControllers = 512;   // as many as sfizz has

Keys scan(const juce::File& sfz, const Defines& = {});

// Whether its texts, with everything they include and define, come to a size an instrument can have. A few lines that
// include or define each other over and over would fill the memory when read.
bool reasonable(const juce::File& sfz, const Defines& = {});

// The <control> header's image and the controllers it names: label_ccN (its name), set_ccN and set_hdccN
// (its first value)
struct Controls
{
    juce::File image;
    std::vector<std::pair<int, juce::String>> labels;   // controller number and name
    std::map<int, float> defaults;                     // controller number and its first value, 0..1
};
Controls controls(const juce::File& sfz, const Defines& = {});

// A key as SFZ writes it: a number, or a note name such as c4, c#4, db4 (c4 = 60); -1 if neither
int parseKey(const juce::String& text);

} // namespace keymap
