#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <atomic>
#include <vector>
#include "WideChorusDSP.h"
#include "infraeqnc/ScopeBuffer.h"

class WideChorusProcessor final : public juce::AudioProcessor
{
public:
    WideChorusProcessor();

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    void reset() override { engine.reset(); }
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "WideChorus"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.05; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;

    // Meter values written by the audio thread, read by the editor
    std::atomic<float> correlation { 1.0f };
    std::atomic<float> balanceDb { 0.0f };
    ix::ScopeBuffer scope; // output samples for the vectorscope

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

private:
    wc::Params readParams() const;

    wc::Engine engine;
    std::vector<float> left, right;
    double meterLL = 0.0, meterRR = 0.0, meterLR = 0.0, meterCoeff = 0.999;

    struct Ptrs
    {
        std::atomic<float>* wideOn; std::atomic<float>* width; std::atomic<float>* monoBelow;
        std::atomic<float>* sideTone;
        std::atomic<float>* chorusOn; std::atomic<float>* rate; std::atomic<float>* depth;
        std::atomic<float>* delay; std::atomic<float>* mix; std::atomic<float>* output;
    } p {};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (WideChorusProcessor)
};
