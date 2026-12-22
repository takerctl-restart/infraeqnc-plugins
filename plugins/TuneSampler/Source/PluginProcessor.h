#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_basics/juce_audio_basics.h>
#include <sfizz.hpp>
#include "SoundFont.h"
#include "KeyMap.h"
#include "Tuning.h"
#include "InstrumentUi.h"
#include <array>
#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>

namespace ParamId {
inline constexpr const char* voices = "voices";       // how many notes may sound at once
inline constexpr const char* transpose = "transpose"; // semitones added to every note
inline constexpr const char* velocity = "velocity";   // 0..1: how much the playing strength counts (0 = all at full)
inline constexpr const char* pan = "pan";             // -1 left .. 1 right
inline constexpr const char* width = "width";         // 0..1: 0 = both sides the same
inline constexpr const char* output = "output";       // dB
// "inst1".."inst16": the instrument's own controls, in the order of its screen (0..1)
inline juce::String slot(int index) { return "inst" + juce::String(index + 1); }
} // namespace ParamId

// Plays an instrument through sfizz. The instrument is a file the user picked; its path is kept in the
// saved state (not the samples), so a project opens with the same instrument as long as the file is there.
class SamplerProcessor : public juce::AudioProcessor, private juce::AsyncUpdater,
                         private juce::AudioProcessorValueTreeState::Listener
{
public:
    SamplerProcessor();
    ~SamplerProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    void reset() override;
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "TuneSampler"; }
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

    // Opens an instrument (message thread): an SFZ file, or a SoundFont's preset (bank, program; -1 for its
    // first preset), which is written as SFZ under the cache folder first. It is read on a thread of its own; the
    // one before plays on until it is ready, and loadCount() goes up then. A bounce waits for it. A file that
    // cannot be read leaves silence.
    void openInstrument(const juce::File& file, int bank = -1, int program = -1) { request(file, bank, program, {}); }
    bool isLoading() const { return installed.load() != requested.load(); }
    // Waits until what was asked for is there (message thread); false if it could not be read
    bool finishLoading();
    // Both at once, for the tests and tools
    bool loadInstrument(const juce::File& file, int bank = -1, int program = -1)
    {
        openInstrument(file, bank, program);
        return finishLoading();
    }
    static bool isSoundFont(const juce::File& f) { return f.hasFileExtension("sf2;sf3"); }
    // The loaded SoundFont's presets (message thread), and the one playing as (bank, program); -1 without one
    const std::vector<sf2::Preset>& soundFontPresets() const { return presets; }
    int currentPresetIndex() const;
    // What each key does in the loaded instrument (message thread)
    const keymap::Keys& keyMap() const { return shown->keys; }
    // How the keys are tuned (message thread); kept in the saved state
    const tuning::Settings& getTuning() const { return tuningSettings; }
    void setTuning(const tuning::Settings&);
    // A program change received from MIDI is loaded on the message thread; this does it now if one waits
    void applyPendingProgram();
    // The instrument's own screen and controls (message thread); null if it has none
    std::shared_ptr<instui::Model> screen() const { return shown->model; }
    int loadCount() const { return loads; }   // goes up with each instrument loaded (message thread)
    // A control moved on the screen (message thread): through its host parameter if it has one
    void setControl(int element, int axis, double value);
    void beginControl(int element, int axis);
    void endControl(int element, int axis);
    juce::File instrumentFile() const { return juce::File(state.state.getProperty(kFileProperty).toString()); }
    int numRegions() const { return shown->regions; }
    // In place, but showLoaded() has not run yet: what this class says is still of the one before
    bool instrumentPending() const { return shownNumber != installed.load(); }
    bool instrumentFound() const { return shown->ok; }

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

    // An instrument ready to play. The loading thread makes one and puts it in place of the one playing.
    struct Loaded
    {
        sfz::Sfizz synth;
        std::shared_ptr<instui::Model> model;   // the editor may hold it a little longer
        std::vector<float> sent;   // each target's controller value as last given to sfizz
        keymap::Keys keys {};
        int regions = 0;
        bool ok = false;
    };
    std::shared_ptr<Loaded> live { std::make_shared<Loaded>() };   // the one playing (under synthLock)
    std::shared_ptr<Loaded> shown { live };                        // the one the editor shows (message thread)

    struct Job { juce::File file; int bank = -1, program = -1; juce::String controls; int number = 0; };
    void request(const juce::File&, int bank, int program, const juce::String& controls);
    void runLoader();                // the loading thread
    void load(const Job&);
    void waitForLoad();              // any thread but the loading one
    void showLoaded();               // what follows on the message thread once an instrument is in place
    std::thread loader;
    std::mutex jobLock;
    std::condition_variable jobChanged;
    std::optional<Job> waiting;      // the newest one asked for, not begun (under jobLock)
    bool quit = false;               // under jobLock
    std::atomic<int> requested { 0 }, installed { 0 };   // the numbers of the last job asked for and put in place

    std::array<int, 128> sounding {};   // the note each incoming note started (Transpose may move while it is held)
    juce::SmoothedValue<float> panSm, widthSm, gainSm;
    std::mutex synthLock;            // over the live instrument and its settings; never held while one is read
    bool freewheeling = false;       // audio thread only
    int bankSelect = 0;              // audio thread: the bank chosen by MIDI controllers 0 and 32
    std::atomic<int> pendingProgram { -1 };   // bank * 128 + program from MIDI, waiting for the message thread
    std::vector<sf2::Preset> presets;
    void applyTuning(sfz::Sfizz&);   // under synthLock
    tuning::Settings tuningSettings; // changed under synthLock, on the message thread
    // Chord: read by the audio thread
    std::atomic<bool> chordMode { false }, chordSeventh { false };
    std::atomic<double> a4Shift { 0.0 };   // cents
    std::array<double, 128> heldCents {};  // audio thread: the pitch each held key started with (cents above key 0), or -1
    int loads = 0, shownNumber = 0;
    std::atomic<juce::uint32> dirtySlots { 0 };   // host parameters moved off the message thread
    // Saved control values of an instrument not there yet: being read, or its file is missing (under synthLock)
    juce::String savedControls;
    void applySlot(instui::Model*, int slot);
    juce::RangedAudioParameter* slotParameter(int element, int axis) const;
    void syncSlots();                        // the host parameters to the controls' values (message thread)
    double rate = 48000.0;
    int maxBlock = 512;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SamplerProcessor)
};
