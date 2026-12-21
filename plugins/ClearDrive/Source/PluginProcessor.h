#pragma once

#include "DriveEngine.h"
#include "PresetManager.h"
#include "infraeqnc/ScopeBuffer.h"
#include <juce_audio_processors/juce_audio_processors.h>

namespace ParamId {
inline constexpr const char* gain = "gain";
inline constexpr const char* tight = "tight";
inline constexpr const char* low = "low";
inline constexpr const char* mid = "mid";
inline constexpr const char* high = "high";
inline constexpr const char* harmonics = "harmonics";
inline constexpr const char* mud = "mud";
inline constexpr const char* presence = "presence";
inline constexpr const char* lead = "lead";
inline constexpr const char* leadFreq = "leadFreq";
inline constexpr const char* hiCut = "hiCut";
inline constexpr const char* air = "air";
inline constexpr const char* cab = "cab";
inline constexpr const char* width = "width";
inline constexpr const char* gate = "gate";
inline constexpr const char* output = "output";
} // namespace ParamId

class ClearDriveProcessor : public juce::AudioProcessor
{
public:
    ClearDriveProcessor();

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    void reset() override { engine.reset(); }
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "ClearDrive"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.05; }

    // The factory presets also appear as the host's program list.
    int getNumPrograms() override { return presets.numFactory(); }
    int getCurrentProgram() override { return currentProgram; }
    // A factory preset picked in the editor: loads it and makes it the host's current program
    void loadFactoryProgram(int index);
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override { return presets.factoryName(index); }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState state;
    PresetManager presets { state };
    // What comes out, for the spectrum behind the editor's graph
    ix::ScopeBuffer output;
    std::atomic<double> outputRate { 48000.0 };

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    float value(const char* id) const { return state.getRawParameterValue(id)->load(); }

    drive::DriveEngine engine;
    int currentProgram = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ClearDriveProcessor)
};
