#pragma once

#include "EqEngine.h"
#include "infraeqnc/Presets.h"
#include "infraeqnc/ScopeBuffer.h"
#include <juce_audio_processors/juce_audio_processors.h>

// Shown in the window and to the host; the folder of the user presets too
inline constexpr const char* kName = "PlainEQ";

namespace ParamId {
inline constexpr const char* output = "output";
}

// The parameters of one point. A point that is off keeps every other setting, so it comes back as it was.
struct PointParams
{
    juce::RangedAudioParameter *on, *type, *hz, *gain, *q, *slope, *place, *dynamic, *threshold, *release;

    static float plain(const juce::RangedAudioParameter* p) { return p->convertFrom0to1(p->getValue()); }
    static bool isOn(const juce::RangedAudioParameter* p) { return p->getValue() > 0.5f; }
    eq::Point get() const;
    std::array<juce::RangedAudioParameter*, 10> all() const { return { on, type, hz, gain, q, slope, place, dynamic, threshold, release }; }
};

class EqProcessor : public juce::AudioProcessor
{
public:
    EqProcessor();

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
    double getTailLengthSeconds() const override { return 0.0; }

    // The factory presets also appear as the host's program list
    int getNumPrograms() override { return presets.numFactory(); }
    int getCurrentProgram() override { return currentProgram; }
    void loadFactoryProgram(int index); // picked in the editor
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override { return presets.factoryName(index); }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    eq::Params params() const;

    juce::AudioProcessorValueTreeState state;
    ix::PresetManager presets;
    std::array<PointParams, eq::kPoints> points;

    // For the editor's picture, and what it asks for
    ix::ScopeBuffer before, after; // the sound as it comes in and as it goes out
    std::array<std::atomic<float>, eq::kPoints> gainNow {}, levelNow {};
    std::atomic<int> listen { -1 }; // the point heard alone while its button is held; not a setting
    int selected = 0;               // the editor's, so that it opens where it was left

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    eq::Engine engine;
    int currentProgram = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(EqProcessor)
};
