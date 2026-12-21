#pragma once

#include "Path.h"
#include "SpatialEngine.h"
#include <juce_audio_processors/juce_audio_processors.h>

namespace ParamId {
inline constexpr const char* path = "path";
inline constexpr const char* azimuth = "azimuth";     // point A
inline constexpr const char* distance = "distance";   // point A
inline constexpr const char* bAzimuth = "bAzimuth";
inline constexpr const char* bDistance = "bDistance";
inline constexpr const char* position = "position";
inline constexpr const char* width = "width";
inline constexpr const char* depth = "depth";
inline constexpr const char* itdBand = "itdBand";
inline constexpr const char* roomPresence = "roomPresence";
inline constexpr const char* roomSize = "roomSize";
inline constexpr const char* absorption = "absorption";
inline constexpr const char* decay = "decay";
inline constexpr const char* direct = "direct";
inline constexpr const char* early = "early";
inline constexpr const char* late = "late";
inline constexpr const char* mix = "mix";
inline constexpr const char* doppler = "doppler";
inline constexpr const char* dopplerAmount = "dopplerAmount";
inline constexpr const char* earX = "earX";       // where the ear sits: share of the room's width, from the left wall
inline constexpr const char* earY = "earY";       // ... and of its length, from the back wall
inline constexpr const char* earMode = "earMode"; // 0 With Ear: the path moves with the ear; 1 In Room: it stays put
} // namespace ParamId

class SpacePanProcessor : public juce::AudioProcessor, private juce::AsyncUpdater
{
public:
    SpacePanProcessor();

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void reset() override { engine.reset(); }
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "SpacePan"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 20.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    float stereoness() const { return engine.stereoness(); }

    // The ITD Band knob reads "Full" at the top of its range.
    static constexpr float kItdBandMinHz = 500.0f;
    static constexpr float kItdBandFullHz = 4000.0f;
    static bool isItdFull(float hz) { return hz >= kItdBandFullHz - 0.5f; }

    // Where the source stands now, from the path parameters: the ear's own view, or about the room's
    // reference point while the path is kept in the room (see space::Params::pathInRoom)
    space::PathPoint sourcePoint() const;

    juce::AudioProcessorValueTreeState state;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    float value(const char* id) const { return state.getRawParameterValue(id)->load(); }
    space::Params readParams() const;
    void handleAsyncUpdate() override { setLatencySamples(pendingLatency.load()); }

    space::SpatialEngine engine;
    std::atomic<int> pendingLatency { 0 };   // Doppler on/off changes the latency; reported from the message thread

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SpacePanProcessor)
};
