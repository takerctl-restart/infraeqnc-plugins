#pragma once

#include <juce_dsp/juce_dsp.h>
#include <array>
#include <atomic>
#include <memory>
#include <vector>

// The effects a DecentSampler instrument puts after its sound (its <effects> element), run after sfizz.
// Each setting is an atomic the instrument's controls write on any thread; the audio thread reads them.
// Made: the filters (lowpass, lowpass_1pl, highpass, bandpass, notch, peak, low_shelf, high_shelf), gain,
// reverb, delay, chorus and phaser. Other types keep their place in the chain (so bindings count the same)
// and pass the sound through.
namespace fx {

enum Param { frequency, resonance, gain, roomSize, damping, wetLevel, delayTime, feedback, stereoOffset,
             feedbackCutoff, mix, modDepth, modRate, centerFrequency, numParams };

// The setting a binding's FX_* parameter name changes; -1 if none here
int paramFromBinding(const juce::String& name);

// A setting as the file or a binding gives it, made a number the effects can work with
float limited(double value);

class Effect
{
public:
    explicit Effect(const juce::String& t) : type(t) { for (auto& p : params) p = 0.0f; }
    virtual ~Effect() = default;
    virtual void prepare(double rate, int maxBlock) = 0;
    virtual void reset() {}
    virtual void process(juce::AudioBuffer<float>& stereo, int numSamples) = 0;

    const juce::String type;
    std::array<std::atomic<float>, numParams> params;
    std::atomic<bool> enabled { true };
    bool gainInDecibels = false;   // peak and shelf filters: the gain setting is in dB rather than a factor
};

class Chain
{
public:
    // From the <effects> element (or an empty chain); a slot is empty for an effect type not made here
    explicit Chain(const juce::XmlElement* effects = nullptr);
    void prepare(double rate, int maxBlock);
    void reset();
    void process(juce::AudioBuffer<float>& stereo, int numSamples);
    Effect* at(int index) const { return juce::isPositiveAndBelow(index, (int) slots.size()) ? slots[(size_t) index].get() : nullptr; }
    int size() const { return (int) slots.size(); }

private:
    std::vector<std::unique_ptr<Effect>> slots;
};

} // namespace fx
