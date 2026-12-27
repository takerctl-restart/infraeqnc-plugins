#pragma once

#include <juce_data_structures/juce_data_structures.h>
#include <array>
#include <vector>

// How the keys are tuned. Four ways:
//   Scale  each of the 12 keys from the root key up moved by some cents from equal temperament (just, historic)
//   EDO    the octave split into N equal steps, one step per key, from the root key up
//   Scala  a scale from a Scala (.scl) file, from the root key up
//   Chord  equal temperament, except that a new note is tuned justly against the lowest note held when it
//          starts (5-limit ratios; the minor seventh 7/4 or 9/5). Notes already sounding keep their pitch.
// The root key (C4..B4) keeps its usual pitch; A4 sets the pitch of everything. The root is a host parameter of the
// plugin, so a song can move it; Chord has no use for it.
namespace tuning {

enum Mode { scale = 0, edo = 1, scala = 2, chord = 3 };

struct Settings
{
    Mode mode = scale;
    std::array<double, 12> cents {};   // Scale: per key from the root up
    int steps = 19;                    // EDO
    juce::String scl;                  // Scala: the file's text
    int root = 0;                      // 0 = C .. 11 = B; the root key is 60 + root
    double a4 = 440.0;
    bool harmonicSeventh = false;      // Chord: the minor seventh as 7/4 instead of 9/5
    juce::String name = "Equal";       // the preset it came from

    juce::ValueTree toTree() const;
    static Settings fromTree(const juce::ValueTree&);
    bool operator==(const Settings&) const;

    // What sfizz loads: the scale as Scala text (equal temperament for Chord), its root key, and the frequency
    // of key 69 that keeps the root key where it belongs
    juce::String sclText() const;
    int rootKey() const { return 60 + root; }
    double key69Frequency() const;
    // The pitch of a key in cents above C-1 (key 0) as this tuning plays it (Chord: as equal temperament)
    double keyCents(int key) const;
};

// A Scala file: its description and its degrees in cents (the last one is the period, usually 1200)
struct Scl
{
    juce::String description;
    std::vector<double> degrees;
    bool ok() const { return !degrees.empty() && degrees.back() > 0.0; }
    // Cents of a step count from the root (negative goes down)
    double stepCents(int step) const;
};
Scl parseScl(const juce::String& text);
juce::String loadScl(const juce::File&);   // a Scala file's text; empty for one far larger than a scale
juce::String writeScl(const juce::String& description, const std::vector<double>& degrees);

// The cents a new note gets above (or below) the lowest note held, for Chord
double justInterval(int semitones, bool harmonicSeventh);

// One octave as the Tuning tab draws it: each step in cents from the root
std::vector<double> octaveMarks(const Settings&);

// The factory presets, in list order
std::vector<Settings> factory();

juce::String noteName(int pitchClass);

} // namespace tuning
