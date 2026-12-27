#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <sfizz.hpp>
#include "InstrumentUi.h"
#include "KeyMap.h"
#include "Tuning.h"
#include <array>
#include <atomic>
#include <memory>
#include <vector>

// Reading an instrument and playing it: everything between the notes and the sound, without a host, a window or
// threads. The VST3 (PluginProcessor) and the demo page (wasm/tunesampler) both play through this.
namespace sampler {

// An instrument ready to play
struct Instrument
{
    sfz::Sfizz synth;
    std::shared_ptr<instui::Model> model;   // the instrument's own screen and controls; null if it has none
    std::vector<float> sent;   // each target's controller value as last given to sfizz
    keymap::Keys keys {};
    int regions = 0;
    bool ok = false;
};

struct Source
{
    juce::File file;               // an SFZ, SoundFont, DecentSampler preset or audio file
    int bank = -1, program = -1;   // a SoundFont's preset
    juce::String controls;         // saved values of the instrument's controls (see controlValues), or nothing
};

bool isSoundFont(const juce::File& f);

// Reads an instrument; formats other than SFZ are written as SFZ under cacheDir first. Not ok if it cannot be read.
std::shared_ptr<Instrument> read(const Source&, const juce::File& cacheDir, double rate, int maxBlock, int voices);

// Every control's value as text, for a later Source::controls
juce::String controlValues(const instui::Model&);

// The controls every instrument has
struct Common
{
    int transpose = 0;
    float velocity = 1.0f, pan = 0.0f, width = 1.0f, outputDb = 0.0f;
    int root = 0;   // the tuning's root, 0 = C .. 11 = B; it can move while playing (see Player::setTuning)
};

// Plays one instrument at a time. The caller keeps calls from overlapping.
class Player
{
public:
    Player();
    void prepare(Instrument&, double rate, int maxBlock, const Common&);
    void forgetNotes();                    // the instrument was replaced
    void silence(Instrument&);             // stops every sound
    // The root comes with each block instead (Common::root)
    void setTuning(Instrument&, const tuning::Settings&);
    void setFreewheeling(Instrument&, bool on);   // offline: sfizz waits for the samples it reads from disk
    // Plays the MIDI and fills the stereo buffer
    void process(Instrument&, juce::AudioBuffer<float>&, const juce::MidiBuffer&, const Common&);
    // The program last asked for by MIDI as bank * 128 + program, once; -1 without one
    int takeProgram() { return program.exchange(-1); }

private:
    // A part of a block no longer than sfizz was told: the messages from sample `from` of the block on
    void render(Instrument&, juce::AudioBuffer<float>&, const juce::MidiBuffer&, int from, bool last, const Common&);
    std::array<int, 128> sounding {};      // the note each incoming note started (Transpose may move while it is held)
    std::array<double, 128> heldCents {};  // the pitch each held key started with (cents above key 0), or -1
    juce::SmoothedValue<float> panSm, widthSm, gainSm;
    bool freewheeling = false;
    int maxBlock = 512;
    int bankSelect = 0;                    // the bank chosen by MIDI controllers 0 and 32
    std::atomic<int> program { -1 };
    // Chord
    bool chordMode = false, chordSeventh = false;
    double a4Shift = 0.0;   // cents
    // The frequency of key 69 for each root, worked out beforehand; the root in use, -1 to set it again
    std::array<float, 12> key69 {};
    int rootNow = -1;
};

} // namespace sampler
