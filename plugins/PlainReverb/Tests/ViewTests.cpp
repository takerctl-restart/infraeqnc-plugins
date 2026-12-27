// Moving things in the reverb's picture: each point and each end of the range changes its own parameters, by as
// much as the picture says, and stays within its limits.
#include "../Source/PluginEditor.h"
#include <cstdio>

namespace {

int failures = 0;

void check(bool ok, const juce::String& what)
{
    std::printf("[%s] %s\n", ok ? "PASS" : "FAIL", what.toRawUTF8());
    if (! ok)
        ++failures;
}

struct Rig
{
    ReverbProcessor proc;
    std::unique_ptr<juce::AudioProcessorEditor> ed { proc.createEditor() };
    ReverbView& view = dynamic_cast<ReverbEditor&>(*ed).view;

    float get(const char* id) { return proc.state.getRawParameterValue(id)->load(); }
    void set(const char* id, float v)
    {
        auto* p = proc.state.getParameter(id);
        p->setValueNotifyingHost(p->convertTo0to1(v));
        view.advance(0.0);
    }

    // The picture's own scales, written out again: 4 s to half speed, 32 s across; 20 Hz to 20 kHz upwards
    static float x(double s) { return 52.0f + 528.0f * (float) ((1.0 - std::exp2(-s / 4.0)) / (1.0 - std::exp2(-8.0))); }
    static float y(double hz) { return 346.0f - 324.0f * (float) (std::log2(hz / 20.0) / std::log2(1000.0)); }
    juce::Point<float> onCurve(double hz) { return { x(reverb::Engine::decayAt(proc.params(120.0), hz)), y(hz) }; }

    juce::MouseEvent event(juce::Point<float> at, juce::Point<float> down)
    {
        const auto now = juce::Time::getCurrentTime();
        return { juce::Desktop::getInstance().getMainMouseSource(), at, juce::ModifierKeys::leftButtonModifier, 1.0f, 0.0f, 0.0f,
                 0.0f, 0.0f, &view, &view, now, down, now, 1, at != down };
    }
    void drag(juce::Point<float> from, juce::Point<float> to)
    {
        view.mouseDown(event(from, from));
        view.mouseDrag(event(from + (to - from) * 0.5f, from));
        view.mouseDrag(event(to, from));
        view.mouseUp(event(to, from));
    }
};

bool near(double a, double b, double share) { return std::abs(a / b - 1.0) < share; }

} // namespace

int main()
{
    juce::ScopedJuceInitialiser_GUI init;
    {
        Rig r;
        const auto p = r.onCurve(std::sqrt(250.0 * 5000.0));
        r.drag(p, { p.x + Rig::x(6.0) - Rig::x(2.6), p.y + 40.0f });
        check(near(r.get(ParamId::decay), 6.0, 0.02), "Decay to where 6 s is: " + juce::String(r.get(ParamId::decay), 2));
        check(near(r.get(ParamId::lowDecay), 1.2, 0.001) && near(r.get(ParamId::lowFreq), 250.0, 0.001), "and nothing else moved");
        r.drag(r.onCurve(std::sqrt(250.0 * 5000.0)), { 2000.0f, 100.0f });
        check(near(r.get(ParamId::decay), 30.0, 0.001), "dragged far out of the window it stops at 30 s");
        r.drag({ Rig::x(30.0), Rig::y(std::sqrt(250.0 * 5000.0)) }, { -500.0f, 100.0f });
        check(r.get(ParamId::decay) >= 0.2f, "and at 0.2 s the other way: " + juce::String(r.get(ParamId::decay), 2));
    }
    {
        Rig r;
        const auto p = r.onCurve(5000.0 * 1.5);
        r.drag(p, { p.x, p.y + Rig::y(2500.0) - Rig::y(5000.0) });
        check(near(r.get(ParamId::highFreq), 2500.0, 0.02), "High an octave down: " + juce::String(r.get(ParamId::highFreq), 0) + " Hz");
        check(near(r.get(ParamId::highDecay), 0.4, 0.03), "its length stays: " + juce::String(r.get(ParamId::highDecay), 2));
    }
    {
        Rig r;
        r.drag({ 60.0f, Rig::y(120.0) }, { 60.0f, Rig::y(480.0) });
        check(near(r.get(ParamId::rangeLow), 480.0, 0.03), "Low Range to 480 Hz: " + juce::String(r.get(ParamId::rangeLow), 0));
        r.drag({ 60.0f, Rig::y(480.0) }, { 60.0f, 0.0f });
        check(r.get(ParamId::rangeLow) <= r.get(ParamId::rangeHigh) * 0.505f, "it stops an octave below High Range: " + juce::String(r.get(ParamId::rangeLow), 0));
    }
    {
        Rig r;
        r.set(ParamId::rangeLow, 200.0f);
        r.set(ParamId::rangeHigh, 2000.0f);
        r.drag({ 54.0f, Rig::y(700.0) }, { 54.0f, Rig::y(1400.0) });
        check(near(r.get(ParamId::rangeLow), 400.0, 0.03) && near(r.get(ParamId::rangeHigh), 4000.0, 0.03), "the whole range an octave up");
        r.drag({ 54.0f, Rig::y(1400.0) }, { 54.0f, -2000.0f });
        check(near(r.get(ParamId::rangeLow), 2000.0, 0.03) && near(r.get(ParamId::rangeHigh), 20000.0, 0.01), "and it keeps its width at the top edge");
    }
    {
        // A preset changes the sound but leaves Mix and Freeze to the place the plugin sits in
        Rig r;
        r.set(ParamId::mix, 1.0f);
        r.proc.loadFactoryProgram(3);
        check(r.get(ParamId::type) == 3.0f && near(r.get(ParamId::decay), 9.0, 0.001) && r.get(ParamId::mix) == 1.0f, "the Vast preset keeps Mix at 100 %");
    }
    {
        Rig r;
        r.set(ParamId::preSync, 1.0f);
        check(near(r.proc.params(120.0).preDelay, 0.125, 0.001), "a synced 1/16 at 120 bpm is 125 ms");
    }
    {
        Rig r;
        const auto typed = ix::valueFromText(*r.proc.state.getParameter(ParamId::ducking), "50");
        check(typed && near(*typed, 0.5, 0.001), "50 typed into Ducking while it shows Off is 50 %");
        r.set(ParamId::rangeLow, 9000.0f);
        r.set(ParamId::rangeHigh, 100.0f);
        r.view.createComponentSnapshot(r.view.getLocalBounds());
        check(true, "the ends of the range crossed by the host are drawn without harm");
    }
    {
        // Presets on disk: damaged values, names Windows keeps for itself
        Rig r;
        auto& pm = r.proc.presets;
        juce::MemoryBlock saved;
        r.set(ParamId::decay, 5.0f);
        r.proc.getStateInformation(saved);
        auto xml = juce::AudioProcessor::getXmlFromBinary(saved.getData(), (int) saved.getSize());
        for (auto* e : xml->getChildIterator())
            if (e->getStringAttribute("id") == ParamId::decay || e->getStringAttribute("id") == ParamId::size)
                e->setAttribute("value", "nan");
        juce::AudioProcessor::copyXmlToBinary(*xml, saved);
        r.proc.setStateInformation(saved.getData(), (int) saved.getSize());
        bool finite = true;
        for (auto* p : r.proc.getParameters())
            finite = finite && std::isfinite(p->getValue());
        check(finite && std::isfinite(r.get(ParamId::decay)), "a state with nan in it leaves every value finite: Decay " + juce::String(r.get(ParamId::decay), 1));
        check(pm.currentName() == "Hall", "the preset's name is kept with the state");
    }
    {
        // One broken block from another plugin must not stay in the reverb
        Rig r;
        r.proc.prepareToPlay(48000.0, 512);
        juce::AudioBuffer<float> buf(2, 512);
        juce::MidiBuffer midi;
        float peak = 0.0f;
        bool finite = true;
        for (int b = 0; b < 200; ++b)
        {
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < 512; ++i)
                    buf.setSample(c, i, b == 20 ? (i % 3 == 0 ? std::numeric_limits<float>::quiet_NaN() : i % 3 == 1 ? std::numeric_limits<float>::infinity() : -1.0e30f)
                                                : 0.1f * std::sin(0.05f * (float) (b * 512 + i)));
            r.proc.processBlock(buf, midi);
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < 512; ++i)
                    finite = finite && std::isfinite(buf.getSample(c, i));
            peak = juce::jmax(peak, buf.getMagnitude(0, 512));
        }
        check(finite && peak < 1.0f, "a block of NaN, infinity and huge values is taken as silence: peak " + juce::String(peak, 2));
    }
    std::printf("\n%s (%d failed)\n", failures == 0 ? "ALL PASSED" : "FAILED", failures);
    return failures == 0 ? 0 : 1;
}
