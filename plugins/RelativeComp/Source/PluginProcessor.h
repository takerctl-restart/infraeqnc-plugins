#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
#include <atomic>
#include <vector>
#include "RelativeCompDSP.h"

class RelativeCompProcessor final : public juce::AudioProcessor, private juce::AsyncUpdater
{
public:
    // Parameter sets: 0 = Full, 1 = Low, 2 = Mid, 3 = High
    static constexpr int numSets = 4;
    static const std::array<juce::String, numSets> setPrefix;
    static const std::array<juce::String, numSets> setName;

    RelativeCompProcessor();

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    void reset() override { engine.reset(); }
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "RelativeComp"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;

    struct Meter { std::atomic<float> gainDb { 0 }, mainDb { -150 }, keyDb { -150 }; };
    std::array<Meter, numSets> meters;
    std::atomic<bool> keyConnected { false };
    std::atomic<float> outPeak { 0.0f }, limiterGain { 1.0f };   // editor reads and resets

    // Analyser feed (mono): the input before processing with the key, and the output after it.
    // Only filled while an editor is open.
    static constexpr int analyserFifoSize = 16384;
    std::atomic<bool> analyserOn { false };
    std::atomic<double> currentSampleRate { 48000.0 };
    int pullAnalyser (float* self, float* key, int maxSamples);   // message thread
    int pullOutput (float* out, int maxSamples);                  // message thread

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    rc::BandParams readBand (int set) const;   // the set's own values (Link not applied)

private:
    void handleAsyncUpdate() override;
    rc::Params readParams() const;
    struct SetPtrs
    {
        std::atomic<float> *on, *mode, *attack, *release, *maxCut, *maxBoost, *thresh, *ratio, *knee,
                           *duckThresh, *duckRatio, *target, *amount, *floor, *gain;
    };
    std::array<SetPtrs, numSets> sets {};
    std::atomic<float> *bandMode = nullptr, *link = nullptr, *lookahead = nullptr, *weighting = nullptr,
                       *xLow = nullptr, *xHigh = nullptr, *output = nullptr,
                       *hpf = nullptr, *lpf = nullptr, *hpfSlope = nullptr, *lpfSlope = nullptr, *limit = nullptr, *ceiling = nullptr;

    rc::Engine engine;
    std::vector<float> scratchR;
    std::atomic<int> pendingLatency { 0 };

    void pushAnalyser (const float* L, const float* R, const float* kL, const float* kR, int n);
    juce::AbstractFifo analyserFifo { analyserFifoSize };
    std::vector<float> fifoSelf = std::vector<float> ((size_t) analyserFifoSize, 0.0f);
    std::vector<float> fifoKey  = std::vector<float> ((size_t) analyserFifoSize, 0.0f);
    void pushOutput (const float* L, const float* R, int n);
    juce::AbstractFifo outputFifo { analyserFifoSize };
    std::vector<float> fifoOut = std::vector<float> ((size_t) analyserFifoSize, 0.0f);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RelativeCompProcessor)
};
