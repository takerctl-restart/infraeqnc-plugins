#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_basics/juce_audio_basics.h>
#include <sfizz.hpp>
#include "SoundFont.h"
#include "KeyMap.h"
#include "Tuning.h"
#include <array>
#include <atomic>
#include <mutex>

namespace ParamId {
inline constexpr const char* voices = "voices";       // how many notes may sound at once
inline constexpr const char* transpose = "transpose"; // semitones added to every note
inline constexpr const char* velocity = "velocity";   // 0..1: how much the playing strength counts (0 = all at full)
inline constexpr const char* pan = "pan";             // -1 left .. 1 right
inline constexpr const char* width = "width";         // 0..1: 0 = both sides the same
inline constexpr const char* output = "output";       // dB
} // namespace ParamId

// Plays an instrument through sfizz. The instrument is a file the user picked; its path is kept in the
// saved state (not the samples), so a project opens with the same instrument as long as the file is there.
class SamplerProcessor : public juce::AudioProcessor, private juce::AsyncUpdater,
                         private juce::AudioProcessorValueTreeState::Listener
{
public:
    SamplerProcessor();

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    void reset() override;
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Sampler"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    // A SoundFont's presets are the host's programs; any other instrument has one
    int getNumPrograms() override { return std::max(1, (int) presets.size()); }
    int getCurrentProgram() override;
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override;
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    // Loads an instrument (message thread): an SFZ file, or a SoundFont's preset (bank, program; -1 for its
    // first preset), which is written as SFZ under the cache folder first. Returns false and keeps silent if
    // the file cannot be read.
    bool loadInstrument(const juce::File& file, int bank = -1, int program = -1);
    static bool isSoundFont(const juce::File& f) { return f.hasFileExtension("sf2;sf3"); }
    // The loaded SoundFont's presets (message thread), and the one playing as (bank, program); -1 without one
    const std::vector<sf2::Preset>& soundFontPresets() const { return presets; }
    int currentPresetIndex() const;
    // What each key does in the loaded instrument (message thread)
    const keymap::Keys& keyMap() const { return keys; }
    // How the keys are tuned (message thread); kept in the saved state
    const tuning::Settings& getTuning() const { return tuningSettings; }
    void setTuning(const tuning::Settings&);
    // A program change received from MIDI is loaded on the message thread; this does it now if one waits
    void applyPendingProgram();
    juce::File instrumentFile() const { return juce::File(state.state.getProperty(kFileProperty).toString()); }
    int numRegions() const { return regions.load(); }

    // Keys pressed on the editor's keyboard reach the synth through this
    juce::MidiKeyboardState keyboardState;

    juce::AudioProcessorValueTreeState state;
    static const juce::Identifier kFileProperty, kBankProperty, kProgramProperty;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    float value(const char* id) const { return state.getRawParameterValue(id)->load(); }
    // Voices change sfizz's allocations, so they are set on the message thread
    void parameterChanged(const juce::String& id, float) override;
    void handleAsyncUpdate() override;

    sfz::Sfizz synth;
    std::array<int, 128> sounding {};   // the note each incoming note started (Transpose may move while it is held)
    juce::SmoothedValue<float> panSm, widthSm, gainSm;
    std::mutex synthLock;            // loading replaces the instrument while the audio thread may render
    std::atomic<int> regions { 0 };
    bool freewheeling = false;       // audio thread only
    int bankSelect = 0;              // audio thread: the bank chosen by MIDI controllers 0 and 32
    std::atomic<int> pendingProgram { -1 };   // bank * 128 + program from MIDI, waiting for the message thread
    std::vector<sf2::Preset> presets;
    void applyTuning();              // gives sfizz the tuning (message thread)
    tuning::Settings tuningSettings;
    // Chord: read by the audio thread
    std::atomic<bool> chordMode { false }, chordSeventh { false };
    std::atomic<double> a4Shift { 0.0 };   // cents
    std::array<double, 128> heldCents {};  // audio thread: the pitch each held key started with (cents above key 0), or -1
    keymap::Keys keys {};
    double rate = 48000.0;
    int maxBlock = 512;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SamplerProcessor)
};
