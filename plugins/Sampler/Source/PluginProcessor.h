#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_basics/juce_audio_basics.h>
#include <sfizz.hpp>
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

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    // Loads an SFZ file (message thread). Returns false and keeps silent if the file cannot be read.
    bool loadInstrument(const juce::File& file);
    juce::File instrumentFile() const { return juce::File(state.state.getProperty(kFileProperty).toString()); }
    int numRegions() const { return regions.load(); }

    // Keys pressed on the editor's keyboard reach the synth through this
    juce::MidiKeyboardState keyboardState;

    juce::AudioProcessorValueTreeState state;
    static const juce::Identifier kFileProperty;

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
    double rate = 48000.0;
    int maxBlock = 512;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SamplerProcessor)
};
