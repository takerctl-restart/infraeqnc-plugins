// Moving things in the delay's picture and its range bar, synced times, presets, saved state, broken input.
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
    DelayProcessor proc;
    std::unique_ptr<juce::AudioProcessorEditor> ed { proc.createEditor() };
    DelayEditor& editor = dynamic_cast<DelayEditor&>(*ed);
    DelayView& view = editor.view;

    float get(const char* id) { return proc.state.getRawParameterValue(id)->load(); }
    void set(const char* id, float v)
    {
        auto* p = proc.state.getParameter(id);
        p->setValueNotifyingHost(p->convertTo0to1(v));
        view.advance(10.0); // long enough for the scale to settle
    }
    juce::String text(const char* id) { return proc.state.getParameter(id)->getCurrentValueAsText(); }

    // The picture's own scales, written out again: 526 across from 40; the middle line at 154, a level of 1 is 122
    static float x(double seconds, double span) { return 40.0f + 526.0f * (float) (seconds / span); }
    static float y(double level) { return 154.0f - 2.0f - 122.0f * (float) level; }

    static juce::MouseEvent event(juce::Component& c, juce::Point<float> at, juce::Point<float> down)
    {
        const auto now = juce::Time::getCurrentTime();
        return { juce::Desktop::getInstance().getMainMouseSource(), at, juce::ModifierKeys::leftButtonModifier, 1.0f, 0.0f, 0.0f,
                 0.0f, 0.0f, &c, &c, now, down, now, 1, at != down };
    }
    void drag(juce::Component& c, juce::Point<float> from, juce::Point<float> to)
    {
        c.mouseDown(event(c, from, from));
        c.mouseDrag(event(c, from + (to - from) * 0.5f, from));
        c.mouseDrag(event(c, to, from));
        c.mouseUp(event(c, to, from));
        view.advance(10.0);
    }
};

bool near(double a, double b, double share) { return std::abs(a / b - 1.0) < share; }
int note(const char* name)
{
    for (int i = 0; i < (int) std::size(kNotes); ++i)
        if (juce::String(name) == kNotes[i].name)
            return i;
    return -1;
}

} // namespace

int main()
{
    juce::ScopedJuceInitialiser_GUI init;
    const juce::Image device(juce::Image::ARGB, 8, 8, true); // keeps the graphics device alive between snapshots
    {
        std::printf("Times\n");
        bool rising = true;
        for (int i = 1; i < (int) std::size(kNotes); ++i)
            rising = rising && kNotes[i].quarters > kNotes[i - 1].quarters;
        check(rising, "the notes go from short to long");
        check(near(delay::noteSeconds(note("1/8D"), 120.0), 0.375, 0.001), "a dotted eighth at 120 bpm is 375 ms");
        check(near(delay::noteSeconds(note("1/4T"), 90.0), 0.4444, 0.001), "a quarter triplet at 90 bpm is 444 ms");
        check(near(delay::noteSeconds(note("1/1"), 40.0), 3.0, 0.001), "a whole note at 40 bpm does not fit: half of it");
        Rig r;
        check(r.proc.params(120.0).timeR == r.proc.params(120.0).timeL, "linked, the right side takes the left side's time");
        r.set(ParamId::link, 0.0f);
        check(near(r.proc.params(120.0).timeR, 0.25, 0.001), "unlinked, its own: 1/8");
        r.set(ParamId::sync, 0.0f);
        r.set(ParamId::timeR, 123.0f);
        check(near(r.proc.params(77.0).timeR, 0.123, 0.001), "in milliseconds the tempo plays no part");
    }
    {
        std::printf("Dragging in the picture\n");
        Rig r;
        r.set(ParamId::sync, 0.0f); // 375 ms, 2 s across
        r.drag(r.view, { Rig::x(0.375, 2), Rig::y(1) }, { Rig::x(0.6, 2), 200.0f });
        check(near(r.get(ParamId::timeL), 600.0, 0.01), "Time to 600 ms: " + r.text(ParamId::timeL));
        check(near(r.get(ParamId::feedback), 0.45, 0.001) && near(r.get(ParamId::timeR), 250.0, 0.001), "and nothing else moved");
        // 600 ms: 5 s across; the second repeat carries Feedback
        r.drag(r.view, { Rig::x(1.2, 5), Rig::y(0.45) }, { 0.0f, Rig::y(0.8) });
        check(near(r.get(ParamId::feedback), 0.8, 0.02), "Feedback to 80 %: " + r.text(ParamId::feedback));
        r.drag(r.view, { Rig::x(1.2, 5), Rig::y(0.8) }, { 0.0f, Rig::y(1.1) });
        check(near(r.get(ParamId::feedback), 1.1, 0.02), "past the top it goes over 100 %: " + r.text(ParamId::feedback));
        r.drag(r.view, { Rig::x(1.2, 5), Rig::y(1) }, { 0.0f, Rig::y(0.7) });
        check(near(r.get(ParamId::feedback), 0.8, 0.02), "and comes back from there: " + r.text(ParamId::feedback));
        r.drag(r.view, { Rig::x(0.6, 5), Rig::y(1) }, { -4000.0f, 0.0f });
        check(r.get(ParamId::timeL) >= 1.0f && r.get(ParamId::timeL) <= 1.1f, "far to the left it stops at 1 ms");
        r.view.createComponentSnapshot(r.view.getLocalBounds());
        r.set(ParamId::timeL, 3000.0f);
        r.drag(r.view, { Rig::x(3, 20), Rig::y(1) }, { 9000.0f, 0.0f });
        check(near(r.get(ParamId::timeL), 3000.0, 0.001), "far to the right at 3 s");
    }
    {
        Rig r;
        r.set(ParamId::link, 0.0f);
        r.set(ParamId::routing, 1.0f); // 1/8D and 1/8 at 120 bpm: 0.625 s for both, 4 beats across
        r.drag(r.view, { Rig::x(0.625, 2), 154.0f + 2.0f + 122.0f * 0.45f }, { Rig::x(0.51, 2), 200.0f });
        check(r.text(ParamId::noteR) == "1/16", "ping-pong, Time R to a sixteenth: " + r.text(ParamId::noteR));
        check(r.text(ParamId::noteL) == "1/8D", "Time L stays");
        r.set(ParamId::noteR, (float) note("1/8"));
        r.drag(r.view, { Rig::x(1.0, 2), Rig::y(0.45 * 0.45) }, { 0.0f, Rig::y(0.64) });
        check(near(r.get(ParamId::feedback), 0.8, 0.02), "Feedback on the third repeat, two passes on: " + r.text(ParamId::feedback));
        // Started on the right: 1/8 there, then 1/8D on the left
        r.set(ParamId::noteR, (float) note("1/8"));
        r.set(ParamId::feedback, 0.45f);
        r.set(ParamId::first, 1.0f);
        r.drag(r.view, { Rig::x(0.25, 2), 154.0f + 2.0f + 122.0f }, { Rig::x(0.125, 2), 200.0f });
        check(r.text(ParamId::noteR) == "1/16" && r.text(ParamId::noteL) == "1/8D", "right first, Time R sits on the first repeat: " + r.text(ParamId::noteR));
        r.set(ParamId::noteR, (float) note("1/8"));
        r.drag(r.view, { Rig::x(0.625, 2), Rig::y(0.45) }, { Rig::x(0.5, 2), 100.0f });
        check(r.text(ParamId::noteL) == "1/8" && r.text(ParamId::noteR) == "1/8", "and Time L on the second: " + r.text(ParamId::noteL));
        r.drag(r.view, { Rig::x(0.75, 2), 154.0f + 2.0f + 122.0f * 0.45f * 0.45f }, { 0.0f, 154.0f + 2.0f + 122.0f * 0.64f });
        check(near(r.get(ParamId::feedback), 0.8, 0.02), "Feedback on the third, on the right: " + r.text(ParamId::feedback));
        r.set(ParamId::first, 0.0f);
        r.set(ParamId::noteL, (float) note("1/8D"));
        // The switch turned by the host in the middle of a drag
        const juce::Point<float> at { Rig::x(0.375, 2), Rig::y(1) };
        r.view.mouseDown(Rig::event(r.view, at, at));
        r.set(ParamId::sync, 0.0f);
        r.view.mouseDrag(Rig::event(r.view, at.translated(30.0f, 0.0f), at));
        r.view.mouseUp(Rig::event(r.view, at.translated(30.0f, 0.0f), at));
        check(near(r.get(ParamId::timeL), 375.0, 0.001), "Sync turned off during a drag leaves the milliseconds alone");
    }
    {
        std::printf("Typed values\n");
        Rig r;
        auto type = [&](const char* id, const char* words) {
            for (auto* c : r.editor.getChildren())
                if (auto* s = dynamic_cast<ix::Slider*>(c); s != nullptr && s->param == r.proc.state.getParameter(id))
                    return s->getValueFromText(words);
            return -1.0;
        };
        check(near(type(ParamId::mix, "50"), 0.5, 0.001) && near(type(ParamId::feedback, "110 %"), 1.1, 0.001), "50 under Mix is 50 %, 110 % under Feedback is 110 %");
        check(near(type(ParamId::mix, "what"), r.get(ParamId::mix), 0.001), "words that name no value change nothing");
        auto host = [&](const char* id, const char* words) { auto* p = r.proc.state.getParameter(id); return p->convertFrom0to1(p->getValueForText(words)); };
        check(near(host(ParamId::mix, "50 %"), 0.5, 0.01) && near(host(ParamId::ducking, "40"), 0.4, 0.01) && near(host(ParamId::rangeHigh, "8.0 kHz"), 8000.0, 0.01),
              "a host's own field reads what it shows: 50 %, 8.0 kHz");
        r.set(ParamId::noteL, (float) note("1/1"));
        r.proc.bpm.store(1.0e9);
        r.view.advance(10.0);
        r.view.createComponentSnapshot(r.view.getLocalBounds());
        r.view.setSize(74, 330);
        r.view.createComponentSnapshot(r.view.getLocalBounds());
        check(true, "an absurd tempo and a picture without width are drawn");
    }
    {
        std::printf("Range\n");
        Rig r;
        auto x = [](double hz) { return 74.0f + 520.0f * (float) (std::log2(hz / 20.0) / std::log2(1000.0)); };
        r.drag(r.editor.range, { x(100), 13.0f }, { x(400), 13.0f });
        check(near(r.get(ParamId::rangeLow), 400.0, 0.03) && near(r.get(ParamId::rangeHigh), 8000.0, 0.001), "the low end to 400 Hz: " + r.text(ParamId::rangeLow));
        r.drag(r.editor.range, { x(8000), 13.0f }, { 0.0f, 13.0f });
        check(near(r.get(ParamId::rangeHigh), 800.0, 0.03), "the high end stops an octave above it: " + r.text(ParamId::rangeHigh));
        r.set(ParamId::rangeLow, 200.0f);
        r.set(ParamId::rangeHigh, 2000.0f);
        r.drag(r.editor.range, { x(600), 13.0f }, { x(1200), 13.0f });
        check(near(r.get(ParamId::rangeLow), 400.0, 0.03) && near(r.get(ParamId::rangeHigh), 4000.0, 0.03), "the whole range an octave up");
        r.drag(r.editor.range, { x(1200), 13.0f }, { 5000.0f, 13.0f });
        check(near(r.get(ParamId::rangeLow), 2000.0, 0.03) && near(r.get(ParamId::rangeHigh), 20000.0, 0.01), "and it keeps its width at the edge");
        r.set(ParamId::rangeLow, 9000.0f);
        r.set(ParamId::rangeHigh, 100.0f);
        r.editor.range.createComponentSnapshot(r.editor.range.getLocalBounds());
        check(true, "ends crossed by the host are drawn without harm");
    }
    {
        std::printf("Drawing any setting\n");
        Rig r;
        juce::Random random(5);
        for (int i = 0; i < 300; ++i)
        {
            for (auto* p : r.proc.getParameters())
                p->setValueNotifyingHost(random.nextInt(4) == 0 ? (float) random.nextInt(2) : random.nextFloat());
            r.proc.bpm.store(20.0 + 400.0 * random.nextDouble());
            r.view.advance(random.nextBool() ? 0.016 : 10.0);
            r.editor.createComponentSnapshot(r.editor.getLocalBounds(), true, 0.5f);
        }
        check(true, "300 random settings");
    }
    {
        std::printf("Presets, state, broken input\n");
        Rig r;
        r.set(ParamId::mix, 1.0f);
        r.proc.loadFactoryProgram(2);
        check(r.get(ParamId::routing) == 1.0f && r.text(ParamId::noteR) == "1/8" && r.get(ParamId::link) == 0.0f && r.get(ParamId::mix) == 1.0f, "the Swing preset keeps Mix at 100 %");
        for (int i = 0; i < r.proc.getNumPrograms(); ++i)
        {
            r.proc.loadFactoryProgram(i);
            check(r.proc.presets.currentName() == r.proc.getProgramName(i), r.proc.getProgramName(i));
        }
        r.set(ParamId::feedback, 1.0f);
        check(std::isinf(r.proc.getTailLengthSeconds()), "at 100 % Feedback the tail has no end");
        r.set(ParamId::feedback, 0.5f);
        check(std::isfinite(r.proc.getTailLengthSeconds()), "below it does: " + juce::String(r.proc.getTailLengthSeconds(), 1) + " s");
    }
    {
        Rig r;
        r.proc.prepareToPlay(48000.0, 512);
        r.set(ParamId::feedback, 1.2f);
        juce::AudioBuffer<float> buf(2, 512);
        juce::MidiBuffer midi;
        float peak = 0.0f;
        bool finite = true;
        for (int b = 0; b < 400; ++b)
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
        check(finite && peak < 1.5f, "a block of NaN, infinity and huge values is taken as silence: peak " + juce::String(peak, 2));
        check(near(r.proc.levels.peak(0, 0, 5), 0.1, 0.05), "the picture hears the input's level");
    }
    {
        // The host's tempo reaches the sound: a click at 90 bpm comes back a dotted eighth later
        struct Head : juce::AudioPlayHead
        {
            juce::Optional<PositionInfo> getPosition() const override
            {
                PositionInfo i;
                i.setBpm(90.0);
                return i;
            }
        } head;
        Rig r;
        r.set(ParamId::mix, 1.0f);
        r.proc.setPlayHead(&head);
        r.proc.prepareToPlay(48000.0, 480);
        juce::AudioBuffer<float> buf(2, 480);
        juce::MidiBuffer midi;
        int loudest = 0;
        float peak = 0.0f;
        for (int b = 0; b < 200; ++b)
        {
            buf.clear();
            if (b == 100) // the tempo's change from 120 has settled by then
                for (int c = 0; c < 2; ++c)
                    buf.setSample(c, 0, 1.0f);
            r.proc.processBlock(buf, midi);
            for (int i = 0; i < 480; ++i)
                if (std::abs(buf.getSample(0, i)) > peak)
                {
                    peak = std::abs(buf.getSample(0, i));
                    loudest = (b - 100) * 480 + i;
                }
        }
        r.proc.setPlayHead(nullptr);
        check(std::abs(loudest - 24000) < 12, "at 90 bpm a dotted eighth comes after 500 ms: " + juce::String(loudest / 48.0, 2) + " ms");
    }
    std::printf("\n%s (%d failed)\n", failures == 0 ? "ALL PASSED" : "FAILED", failures);
    return failures == 0 ? 0 : 1;
}
