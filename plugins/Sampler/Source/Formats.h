#pragma once

#include <juce_core/juce_core.h>

// Instruments that are not SFZ, written as SFZ for sfizz under a cache folder (one folder per source file as it is
// now). The samples stay where they are: the SFZ points at them.
namespace formats {

// DecentSampler (.dspreset): groups, their samples and what they share. Carried over: key and velocity ranges,
// root, tuning, volume (multiplied over the levels), pan, the envelope, loops, start and end, pitch tracking,
// velocity tracking, triggers (release, first, legato), round robins, CC ranges, tags that silence others.
// Not carried over: the <ui>, effects and MIDI bindings (the instrument's own screen), disabled groups,
// oscillators, loop crossfades, glide and slices.
juce::File decentSampler(const juce::File& dspreset, const juce::File& cacheDir);

// A plain audio file: with the other files in its folder that are named alike, each on the key its name gives
// (a note name such as C4, F#3 or Db5, C4 = 60, or else a MIDI number), each reaching halfway to the next.
// Files on the same key take turns. A file with no key in its name plays on every key from C4.
juce::File audioFiles(const juce::File& audio, const juce::File& cacheDir);

bool isAudio(const juce::File& f);
bool isDecentSampler(const juce::File& f);

// The key a file name gives, and the name with that key taken out; -1 if none
int keyInName(const juce::String& name, juce::String* rest = nullptr);

} // namespace formats
