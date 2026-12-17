#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "FineTuneDSP.h"

class FineTuneProcessor final : public juce::AudioProcessor
{
public:
    FineTuneProcessor();

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void reset() override { engine.reset(); }

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "FineTune"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.25; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    ft::Params currentParams() const;
    // Rewrites state saved before Division became a plain number (public for the state test)
    static void upgradeState (juce::XmlElement&);
    double currentSampleRate() const { return sampleRate.load(); }   // read by the editor

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    juce::AudioProcessorValueTreeState apvts;

private:
    ft::Engine engine;
    std::atomic<double> sampleRate { 48000.0 };   // written in prepareToPlay, read by the editor
    std::atomic<float>* refHz = nullptr;
    std::atomic<float>* division = nullptr;
    std::atomic<float>* steps = nullptr;
    std::atomic<float>* fine = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (FineTuneProcessor)
};
