#pragma once

#include "ReverbEngine.h"
#include "infraeqnc/Presets.h"
#include "infraeqnc/ScopeBuffer.h"
#include <juce_audio_processors/juce_audio_processors.h>

namespace ParamId {
inline constexpr const char* type = "type";
inline constexpr const char* decay = "decay";
inline constexpr const char* size = "size";
inline constexpr const char* preDelay = "preDelay";
inline constexpr const char* preSync = "preSync";
inline constexpr const char* preNote = "preNote";
inline constexpr const char* diffusion = "diffusion";
inline constexpr const char* modulation = "modulation";
inline constexpr const char* lowDecay = "lowDecay";
inline constexpr const char* lowFreq = "lowFreq";
inline constexpr const char* highDecay = "highDecay";
inline constexpr const char* highFreq = "highFreq";
inline constexpr const char* rangeLow = "rangeLow";
inline constexpr const char* rangeHigh = "rangeHigh";
inline constexpr const char* width = "width";
inline constexpr const char* ducking = "ducking";
inline constexpr const char* mix = "mix";
inline constexpr const char* freeze = "freeze";
} // namespace ParamId

// What goes into the reverb, kept long enough for the editor to pick it up without gaps
class InputTap
{
public:
    static constexpr int size = 1 << 16;
    void push(float x) noexcept
    {
        const auto n = count.load(std::memory_order_relaxed);
        data[(size_t) (n & (size - 1))].store(x, std::memory_order_relaxed);
        count.store(n + 1, std::memory_order_release);
    }
    juce::int64 total() const noexcept { return count.load(std::memory_order_acquire); }
    float at(juce::int64 n) const noexcept { return data[(size_t) (n & (size - 1))].load(std::memory_order_relaxed); }

private:
    std::vector<std::atomic<float>> data = std::vector<std::atomic<float>>((size_t) size);
    std::atomic<juce::int64> count { 0 };
};

// Shown in the window and to the host; the folder of the user presets too
inline constexpr const char* kName = "PlainReverb";

class ReverbProcessor : public juce::AudioProcessor
{
public:
    ReverbProcessor();

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    void reset() override { engine.reset(); }
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return kName; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override;

    // The factory presets also appear as the host's program list
    int getNumPrograms() override { return presets.numFactory(); }
    int getCurrentProgram() override { return currentProgram; }
    void loadFactoryProgram(int index); // picked in the editor
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override { return presets.factoryName(index); }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    // The engine's settings as the parameters stand; bpm turns a synced pre-delay into time
    reverb::Params params(double bpm) const;

    juce::AudioProcessorValueTreeState state;
    ix::PresetManager presets;
    // For the editor's picture
    InputTap input;
    ix::ScopeBuffer output;
    std::atomic<double> rate { 48000.0 };

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    float value(const char* id) const { return state.getRawParameterValue(id)->load(); }

    reverb::Engine engine;
    double lastBpm = 120.0;
    int currentProgram;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ReverbProcessor)
};
