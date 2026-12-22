#pragma once

#include <juce_core/juce_core.h>
#include <vector>

// SoundFont 2 (.sf2) and its compressed form (.sf3, samples in Ogg Vorbis) read into what sfizz plays: one
// preset becomes an SFZ instrument, written with the samples it uses under a cache folder.
//   SF2 samples are written as 16-bit WAV files; SF3 samples are written as they are, as .ogg (sfizz reads Ogg).
//   What is carried over: key and velocity ranges, root key, tuning (coarse, fine, the sample's correction,
//   scale tuning), loops, sample offsets, volume, pan, the volume envelope, the low-pass filter and exclusive
//   classes. Modulators, LFOs, the modulation envelope and the reverb/chorus sends are not.
namespace sf2 {

struct Preset
{
    juce::String name;
    int bank = 0, program = 0;
};

// The presets of a SoundFont, sorted by bank and program; empty when the file is not one
std::vector<Preset> presets(const juce::File& soundFont);

// Writes the preset (bank, program) as an SFZ file under cacheDir and returns it; an empty File on failure.
// Samples already written for the same SoundFont are kept and shared between its presets.
juce::File toSfz(const juce::File& soundFont, int bank, int program, const juce::File& cacheDir);

} // namespace sf2
