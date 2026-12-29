// The points in PlainEQ's picture, the numbers under it, what each control says and does, presets, saved state and
// broken input.
#include "../Source/PluginEditor.h"
#include <algorithm>
#include <cstdio>

namespace {

int failures = 0;
void check(bool ok, const juce::String& what)
{
    std::printf("[%s] %s\n", ok ? "PASS" : "FAIL", what.toRawUTF8());
    if (! ok) ++failures;
}

struct Rig
{
    EqProcessor proc;
    std::unique_ptr<juce::AudioProcessorEditor> ed { proc.createEditor() };
    EqEditor& editor = dynamic_cast<EqEditor&>(*ed);
    EqView& view = editor.view;

    eq::Point point(int number) { return proc.points[(size_t) (number - 1)].get(); }
    int on() { int n = 0; for (auto& p : proc.points) n += p.get().on ? 1 : 0; return n; }
    void set(const char* id, float v) { auto* p = proc.state.getParameter(id); p->setValueNotifyingHost(p->convertTo0to1(v)); editor.follow(); }
    juce::String text(const char* id) { return proc.state.getParameter(id)->getCurrentValueAsText(); }

    // The picture's own scales, written out again: 814 across from 40; the middle at 189, 21 dB are 177
    static juce::Point<float> at(double hz, double db) { return { 40.0f + 814.0f * (float) (std::log10(hz / 20.0) / 3.0), 189.0f - 177.0f * (float) (db / 21.0) }; }

    static juce::MouseEvent event(juce::Component& c, juce::Point<float> p, juce::Point<float> down, int clicks = 1, juce::ModifierKeys keys = juce::ModifierKeys::leftButtonModifier)
    {
        const auto now = juce::Time::getCurrentTime();
        return { juce::Desktop::getInstance().getMainMouseSource(), p, keys, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &c, &c, now, down, now, clicks, p != down };
    }
    void press(juce::Component& c, juce::Point<float> p, int clicks = 1)
    {
        for (int n = 1; n <= clicks; ++n) { c.mouseDown(event(c, p, p, n)); c.mouseUp(event(c, p, p, n)); }
        editor.follow();
    }
    void drag(juce::Component& c, juce::Point<float> from, juce::Point<float> to)
    {
        c.mouseDown(event(c, from, from));
        c.mouseDrag(event(c, from + (to - from) * 0.5f, from));
        c.mouseDrag(event(c, to, from));
        c.mouseUp(event(c, to, from));
        editor.follow();
    }
    void tab(int number, int clicks) { press(editor.tabs, editor.tabs.cell(number - 1).getCentre().toFloat(), clicks); }
    juce::Component* knob(const char* id)
    {
        for (auto* c : editor.getChildren())
            if (auto* s = dynamic_cast<ix::Slider*>(c); s != nullptr && s->param == proc.state.getParameter(id)) return s;
        return nullptr;
    }
};

bool near(double a, double b, double by) { return std::abs(a - b) <= by; }

void testPicture()
{
    std::printf("The picture\n");
    Rig r;
    check(r.on() == 0, "it starts with every point off");
    r.press(r.view, Rig::at(1000, 6));
    check(r.on() == 0, "one click on an empty place does nothing");
    r.press(r.view, Rig::at(1000, 6), 2);
    check(r.on() == 1 && near(r.point(1).hz, 1000, 5) && near(r.point(1).gainDb, 6, 0.11) && r.point(1).type == eq::Type::bell && r.view.selected() == 0, "a double click turns point 1 on there");
    r.drag(r.view, Rig::at(1000, 6), Rig::at(4000, -9));
    check(near(r.point(1).hz, 4000, 25) && near(r.point(1).gainDb, -9, 0.11), "it can be dragged: " + r.text("freq1") + ", " + r.text("gain1"));
    r.drag(r.view, Rig::at(4000, -9), { 5000.0f, -5000.0f });
    check(near(r.point(1).hz, 20000, 1) && near(r.point(1).gainDb, 18, 0.01), "and stops at the edges");
    r.set("freq1", 700);
    r.set("gain1", -7);
    r.set("q1", 3);
    r.press(r.view, Rig::at(700, -7), 2);
    check(r.on() == 0 && near(r.point(1).hz, 700, 0.5) && near(r.point(1).gainDb, -7, 0.01) && near(r.point(1).q, 3, 0.01), "a double click on it turns it off, and it keeps its settings");
    r.drag(r.view, Rig::at(700, -7), Rig::at(2000, 5));
    check(near(r.point(1).hz, 700, 0.5), "a point that is off cannot be taken hold of");
    r.press(r.view, Rig::at(300, 3), 2);
    check(r.point(2).on && ! r.point(1).on, "the next new one is a number that was never used");
    const std::pair<double, eq::Type> kinds[] = { { 30, eq::Type::lowCut }, { 80, eq::Type::lowShelf }, { 11000, eq::Type::highShelf }, { 18000, eq::Type::highCut } };
    int n = 3;
    for (auto [hz, type] : kinds)
    {
        r.press(r.view, Rig::at(hz, 8), 2);
        check(r.point(n).on && r.point(n).type == type && near(r.point(n).gainDb, eq::isCut(type) ? 0 : 8, 0.11), "near the ends it is another kind: " + r.text(("type" + juce::String(n)).toRawUTF8()));
        ++n;
    }
    for (int i = 0; i < 4; ++i) r.press(r.view, Rig::at(400 * std::pow(2.0, i), -14), 2);
    check(r.on() == 8 && near(r.point(1).gainDb, -14, 0.11), "eight at the most; the last one takes the number that was off");

    Rig k;
    k.press(k.view, Rig::at(1000, 0), 2);
    juce::MouseWheelDetails wheel {};
    wheel.deltaY = 0.1f;
    k.view.mouseWheelMove(Rig::event(k.view, Rig::at(1000, 0), Rig::at(1000, 0)), wheel);
    check(k.point(1).q > 1.05, "the wheel upwards raises Q: " + k.text("q1"));
    k.view.keyPressed(juce::KeyPress(juce::KeyPress::upKey));
    k.view.keyPressed(juce::KeyPress(juce::KeyPress::rightKey));
    check(near(k.point(1).gainDb, 0.5, 0.01) && near(k.point(1).hz, 1059.5, 1), "arrow keys move it by half a dB and a semitone");
    k.view.keyPressed(juce::KeyPress(juce::KeyPress::deleteKey));
    check(k.on() == 0, "Delete turns it off");

    // The button beside the point
    k.view.turn(0);
    auto& hear = k.view.hear;
    check(hear.isVisible() && k.proc.listen == -1, "a point that is on has its button");
    hear.mouseDown(Rig::event(hear, { 5, 5 }, { 5, 5 }));
    const bool held = k.proc.listen == 0;
    hear.mouseDrag(Rig::event(hear, { 100, 5 }, { 5, 5 }));
    const bool searched = k.point(1).hz > 1500;
    hear.mouseUp(Rig::event(hear, { 100, 5 }, { 5, 5 }));
    check(held && searched && k.proc.listen == -1, "held, its part is heard alone and dragging searches; let go, everything is back");
}

void testBar()
{
    std::printf("The bar of a cut\n");
    Rig r;
    r.press(r.view, Rig::at(1000, 0), 2);
    check(! r.view.hasBar(), "a bell has none");
    r.set("type1", 0);
    check(r.view.hasBar() && r.text("slope1") == "12 dB/oct", "a cut has one and starts at 12 dB/oct");
    // It lies along the fall: 12 dB down one octave below
    const auto dot = Rig::at(1000, 0), way = Rig::at(500, -12) - dot, bar = r.view.barEnd() - dot;
    check(near(std::atan2(bar.y, bar.x), std::atan2(way.y, way.x), 0.01) && near(bar.getDistanceFromOrigin(), 40, 0.1), "as steep as the curve");
    auto turnTo = [&](double octaves, double db) { // the end is pulled to where a curve that steep would pass
        const auto from = r.view.barEnd();
        const auto to = Rig::at(1000 * std::pow(2.0, octaves), db) - dot;
        r.drag(r.view, from, dot + to * (40.0f / to.getDistanceFromOrigin()));
    };
    const auto hz = r.point(1).hz;
    bool all = true;
    for (int order : { 1, 2, 3, 4, 6, 8, 3, 1 }) { turnTo(-1, -6.0 * order); all = all && r.point(1).order == order; }
    check(all && r.point(1).hz == hz && r.on() == 1, "its end picks each of 6, 12, 18, 24, 36 and 48 dB/oct and leaves the point where it is");
    r.drag(r.view, r.view.barEnd(), r.view.barEnd() + juce::Point<float>(0.0f, 300.0f));
    check(r.point(1).order == 8, "straight down is the steepest");
    r.press(r.view, r.view.barEnd(), 2);
    check(r.on() == 1 && r.point(1).order == 8, "clicks on it change nothing");
    r.set("type1", 4);
    turnTo(1, -24);
    check(r.view.barEnd().x > dot.x && r.point(1).order == 4, "a high cut falls to the right");
    bool clear = true, inside = true, still = true;
    for (float type : { 0.0f, 4.0f })
        for (float f : { 20.0f, 60.0f, 1000.0f, 15000.0f, 20000.0f })
            for (float s = 0; s < 6; ++s)
            {
                r.set("type1", type);
                r.set("freq1", f);
                r.set("slope1", s);
                r.view.advance();
                const auto end = r.view.barEnd();
                clear = clear && ! r.view.hear.getBounds().toFloat().expanded(4.0f).contains(end) && ! r.view.hear.getBounds().toFloat().intersects(r.view.valueBox(0));
                inside = inside && r.view.getLocalBounds().toFloat().reduced(7.0f).contains(end) && r.view.getLocalBounds().contains(r.view.hear.getBounds());
                r.drag(r.view, end, end + juce::Point<float>(0.0f, 0.01f));
                still = still && r.point(1).order == eq::kOrders[(size_t) s];
            }
    check(clear && inside, "at every height it stays in the picture and clear of the button and the numbers");
    check(still, "taking hold of it changes nothing");
    juce::MouseWheelDetails wheel {};
    wheel.deltaY = -0.1f;
    r.view.mouseWheelMove(Rig::event(r.view, r.view.pointAt(0), {}), wheel);
    check(r.point(1).order == 6, "the wheel goes one step: " + r.text("slope1"));
    r.view.turn(0);
    check(! r.view.hasBar(), "a point that is off has none");
}

void testSpectra()
{
    std::printf("Before and after\n");
    Rig r;
    r.set("on1", 1);
    r.set("freq1", 1000);
    r.set("gain1", -12);
    r.set("output", 3);
    r.proc.prepareToPlay(48000.0, 480);
    juce::AudioBuffer<float> buf(2, 480);
    juce::MidiBuffer midi;
    for (int k = 0; k < 100; ++k)
    {
        for (int i = 0; i < 480; ++i)
            for (int c = 0; c < 2; ++c) buf.setSample(c, i, 0.2f * std::sin(juce::MathConstants<float>::twoPi * 1000.0f * (float) (k * 480 + i) / 48000.0f));
        r.proc.processBlock(buf, midi);
    }
    std::vector<float> l, rr;
    r.proc.before.read(l, rr, 4096);
    const float in = *std::max_element(l.begin(), l.end());
    r.proc.after.read(l, rr, 4096);
    const float out = *std::max_element(l.begin(), l.end());
    check(near(in, 0.2, 0.001) && near(juce::Decibels::gainToDecibels(out / in), -9.0, 0.1), "one is the sound as it came in, the other as it goes out, Output included");
}

void testNumbers()
{
    std::printf("The numbers and the controls\n");
    Rig r;
    r.tab(5, 1);
    check(r.view.selected() == 4 && r.on() == 0, "a click on a number only chooses it");
    r.tab(5, 2);
    check(r.point(5).on && near(r.point(5).hz, 1600, 1) && r.point(5).gainDb == 0.0, "a double click turns it on: " + r.text("freq5"));
    r.set("freq5", 2345);
    r.set("place5", 2);
    r.tab(5, 2);
    r.tab(5, 2);
    check(r.point(5).on && near(r.point(5).hz, 2345, 0.5) && r.point(5).place == eq::Place::sides, "off and on again it is where it was");
    r.editor.tabs.mouseDown(Rig::event(r.editor.tabs, r.editor.tabs.cell(6).getCentre().toFloat(), {}, 2));
    check(! r.point(7).on && r.view.selected() == 6, "two numbers pressed quickly: the second is only chosen");

    r.tab(5, 1);
    auto* q = r.knob("q5");
    auto* slope = r.knob("slope5");
    auto* gain = r.knob("gain5");
    auto* release = r.knob("release5");
    check(q != nullptr && slope != nullptr && gain != nullptr && release != nullptr && q->isVisible() && ! slope->isVisible(), "the knobs belong to the chosen point");
    check(! r.editor.threshold.isEnabled() && r.editor.threshold.isVisible() && release->isVisible() && ! release->isEnabled(), "without Dynamic, Threshold and Release stay in sight and rest");
    r.set("dynamic5", 1);
    check(r.editor.threshold.isEnabled() && release->isEnabled(), "with it they work");
    r.press(r.editor.threshold, { 6.0f + 200.0f * 0.25f, 10.0f });
    check(near(r.point(5).thresholdDb, -45, 0.2), "a quarter along the bar is -45 dB: " + r.text("threshold5"));
    r.press(r.editor.types, r.editor.types.cell(0).getCentre().toFloat());
    check(r.point(5).type == eq::Type::lowCut && slope->isVisible() && ! q->isVisible() && ! gain->isEnabled() && ! r.editor.threshold.isEnabled(), "a cut has a slope and no gain, and does not follow");
    r.press(r.editor.places, r.editor.places.cell(1).getCentre().toFloat());
    check(r.point(5).place == eq::Place::centre, "All, Center and Sides are picked in sight");
    r.tab(5, 2);
    check(! q->isEnabled() && ! r.knob("freq5")->isEnabled() && r.knob("output")->isEnabled(), "a point that is off rests, the output does not");

    std::printf("Words\n");
    check(r.proc.state.getParameter("freq1")->getText(r.proc.state.getParameter("freq1")->convertTo0to1(2500), 32) == "2.50 kHz", "2.50 kHz");
    check(r.proc.state.getParameter("gain1")->getText(r.proc.state.getParameter("gain1")->convertTo0to1(-0.04f), 32) == "0.0 dB", "no minus zero");
    // Lines broken by hand: none so long that the window breaks it again
    int longest = 0;
    std::function<void(juce::Component&)> look = [&](juce::Component& c) {
        if (auto* t = dynamic_cast<juce::SettableTooltipClient*>(&c))
            for (const auto& line : juce::StringArray::fromLines(t->getTooltip()))
                longest = juce::jmax(longest, (int) std::ceil(juce::GlyphArrangement::getStringWidth(juce::Font(juce::FontOptions("Yu Gothic UI", 14.0f, juce::Font::plain)), line)));
        for (auto* k : c.getChildren()) look(*k);
    };
    look(r.editor);
    check(longest > 100 && longest < 338, "every line of the tips fits: " + juce::String(longest) + " of 340");
}

void testRest()
{
    std::printf("Presets, state, broken input\n");
    Rig r;
    for (int i = 0; i < r.proc.getNumPrograms(); ++i)
    {
        r.proc.loadFactoryProgram(i);
        check(r.proc.presets.currentName() == r.proc.getProgramName(i) && (r.on() > 0) == (i > 0), r.proc.getProgramName(i) + ": " + juce::String(r.on()) + " points");
    }
    r.set("freq3", 4321);
    r.set("on3", 0);
    juce::MemoryBlock saved;
    r.proc.getStateInformation(saved);
    Rig b;
    b.proc.setStateInformation(saved.getData(), (int) saved.getSize());
    check(! b.point(3).on && near(b.point(3).hz, 4321, 0.5), "a saved song remembers a point that is off");

    // The list opens under its button and a press elsewhere puts it away
    PresetSheet* sheet = nullptr;
    PresetButton* button = nullptr;
    for (auto* c : r.editor.getChildren())
    {
        if (auto* s = dynamic_cast<PresetSheet*>(c)) sheet = s;
        if (auto* s = dynamic_cast<PresetButton*>(c)) button = s;
    }
    const bool closed = ! sheet->isVisible();
    button->onClick();
    const bool open = sheet->isVisible();
    static_cast<juce::MouseListener&>(r.editor).mouseDown(Rig::event(r.view, { 300, 300 }, { 300, 300 }));
    check(closed && open && ! sheet->isVisible(), "the presets open on the button and close on a press elsewhere");

    // The window can go while its button is held
    r.view.turn(0);
    r.view.hear.mouseDown(Rig::event(r.view.hear, { 5, 5 }, { 5, 5 }));
    r.ed.reset();
    check(r.proc.listen == -1, "a window that closes stops the listening");

    EqProcessor p;
    for (int i = 0; i < 8; ++i)
    {
        const juce::String n(i + 1);
        p.state.getParameter("on" + n)->setValueNotifyingHost(1.0f);
        p.state.getParameter("gain" + n)->setValueNotifyingHost(0.7f);
    }
    p.prepareToPlay(48000.0, 480);
    juce::AudioBuffer<float> buf(2, 480);
    juce::MidiBuffer midi;
    bool finite = true;
    float last = 0.0f;
    for (int k = 0; k < 200; ++k)
    {
        buf.clear();
        if (k == 20)
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < 480; ++i)
                    buf.setSample(c, i, i % 3 == 0 ? std::numeric_limits<float>::quiet_NaN() : i % 3 == 1 ? std::numeric_limits<float>::infinity() : -1.0e30f);
        p.processBlock(buf, midi);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < 480; ++i) finite = finite && std::isfinite(buf.getSample(c, i));
        last = buf.getMagnitude(0, 480);
    }
    check(finite && last < 1e-6f, "a block of NaN, infinity and huge values is taken as silence");
}

} // namespace

int main()
{
    juce::ScopedJuceInitialiser_GUI init;
    testPicture();
    testBar();
    testSpectra();
    testNumbers();
    testRest();
    std::printf("\n%s (%d failed)\n", failures == 0 ? "ALL PASSED" : "FAILED", failures);
    return failures == 0 ? 0 : 1;
}
