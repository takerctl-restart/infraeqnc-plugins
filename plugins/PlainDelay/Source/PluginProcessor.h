#pragma once

#include "DelayEngine.h"
#include "infraeqnc/Presets.h"
#include <juce_audio_processors/juce_audio_processors.h>

namespace ParamId {
inline constexpr const char* routing = "routing";
inline constexpr const char* character = "character";
inline constexpr const char* timeL = "timeL";
inline constexpr const char* timeR = "timeR";
inline constexpr const char* noteL = "noteL";
inline constexpr const char* noteR = "noteR";
inline constexpr const char* link = "link";
inline constexpr const char* sync = "sync";
inline constexpr const char* feedback = "feedback";
inline constexpr const char* smear = "smear";
inline constexpr const char* drive = "drive";
inline constexpr const char* wobble = "wobble";
inline constexpr const char* rangeLow = "rangeLow";
inline constexpr const char* rangeHigh = "rangeHigh";
inline constexpr const char* width = "width";
inline constexpr const char* ducking = "ducking";
inline constexpr const char* mix = "mix";
} // namespace ParamId

// Note lengths for synced times, in quarter notes
struct Note { const char* name; double quarters; };
inline constexpr Note kNotes[] = {
    { "1/64", 1.0 / 16 }, { "1/32T", 1.0 / 12 }, { "1/32", 1.0 / 8 }, { "1/16T", 1.0 / 6 }, { "1/32D", 3.0 / 16 }, { "1/16", 1.0 / 4 },
    { "1/8T", 1.0 / 3 }, { "1/16D", 3.0 / 8 }, { "1/8", 1.0 / 2 }, { "1/4T", 2.0 / 3 }, { "1/8D", 3.0 / 4 }, { "1/4", 1.0 },
    { "1/2T", 4.0 / 3 }, { "1/4D", 3.0 / 2 }, { "1/2", 2.0 }, { "1/2D", 3.0 }, { "1/1", 4.0 },
};

// How loud the input was over the last seconds, one peak per side every 10 ms, for the editor's picture
class LevelHistory
{
public:
    static constexpr int size = 4096, perSecond = 100;
    void push(float l, float r) noexcept
    {
        const auto i = (size_t) (count.load(std::memory_order_relaxed) & (size - 1));
        data[0][i].store(l, std::memory_order_relaxed);
        data[1][i].store(r, std::memory_order_relaxed);
        count.fetch_add(1, std::memory_order_release);
    }
    // side 0 or 1, the loudest between two ages in columns; 0 is the newest
    float peak(int side, int youngest, int oldest) const noexcept
    {
        const auto n = count.load(std::memory_order_acquire);
        float m = 0.0f;
        for (int age = juce::jmax(0, youngest); age <= juce::jmin(oldest, size - 64) && age < n; ++age)
            m = juce::jmax(m, data[(size_t) side][(size_t) ((n - 1 - age) & (size - 1))].load(std::memory_order_relaxed));
        return m;
    }

private:
    std::array<std::array<std::atomic<float>, size>, 2> data {};
    std::atomic<juce::int64> count { 0 };
};

// Shown in the window and to the host; the folder of the user presets too
inline constexpr const char* kName = "PlainDelay";

class DelayProcessor : public juce::AudioProcessor
{
public:
    DelayProcessor();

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

    // The engine's settings as the parameters stand; bpm turns synced times into seconds
    delay::Params params(double bpm) const;
    // A note that would not fit the delay is halved until it does, which keeps it on the beat
    static double noteSeconds(int note, double bpm);

    juce::AudioProcessorValueTreeState state;
    ix::PresetManager presets;
    // For the editor's picture
    LevelHistory levels;
    std::atomic<double> bpm { 120.0 };

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    float value(const char* id) const { return state.getRawParameterValue(id)->load(); }

    delay::Engine engine;
    float peakL = 0.0f, peakR = 0.0f;
    int peakLeft = 480, peakEvery = 480; // samples
    int currentProgram = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DelayProcessor)
};
