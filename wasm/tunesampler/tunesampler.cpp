// The demo page's side of TuneSampler: what the page's scripts (site/assets/tunesampler/) call. The sound and the
// reading of instruments are the plugin's own (plugins/TuneSampler/Source); this passes them files, notes and settings,
// and tells the page as JSON what the plugin's window would draw. Files are paths in Emscripten's file system,
// which the scripts fill.
#include "Library.h"
#include "Player.h"
#include "SoundFont.h"
#include <emscripten.h>

namespace {

using juce::var;

const juce::File cacheDir { "/cache" };
constexpr int maxBlock = 1024;

std::shared_ptr<sampler::Instrument> instrument = std::make_shared<sampler::Instrument>();
sampler::Player player;
sampler::Common common;
tuning::Settings tuningNow;
sampler::Source source;
std::vector<sf2::Preset> presets;
juce::MidiBuffer midi;
juce::AudioBuffer<float> out { 2, maxBlock };
std::vector<float> values;
std::string reply;

const char* give(const var& v)
{
    reply = juce::JSON::toString(v, true).toStdString();
    return reply.c_str();
}

struct Object
{
    juce::DynamicObject::Ptr o { new juce::DynamicObject() };
    Object& set(const char* name, const var& v) { o->setProperty(name, v); return *this; }
    operator var() const { return var(o.get()); }
};
template <typename... T> var list(T... v) { return juce::Array<var> { var(v)... }; }
var boxOf(juce::Rectangle<float> r) { return list(r.getX(), r.getY(), r.getWidth(), r.getHeight()); }
juce::String css(juce::Colour c)
{
    return "rgba(" + juce::String(c.getRed()) + "," + juce::String(c.getGreen()) + "," + juce::String(c.getBlue()) + ","
           + juce::String(c.getFloatAlpha(), 3) + ")";
}
juce::String pathOf(const juce::File& f) { return f == juce::File() ? juce::String() : f.getFullPathName(); }

var attributes(const juce::XmlElement& x)
{
    Object o;
    for (int i = 0; i < x.getNumAttributes(); ++i)
        o.o->setProperty(juce::Identifier(x.getAttributeName(i)), x.getAttributeValue(i));
    return o;
}

var choicesOf(const std::vector<std::pair<juce::String, float>>& choices)
{
    juce::Array<var> a;
    for (const auto& [name, value] : choices)
        a.add(list(name, value));
    return a;
}

var elementOf(const instui::Element& e, const instui::Target* target)
{
    static const char* kinds[] = { "image", "label", "rect", "line", "knob", "button", "menu", "xypad" };
    Object o;
    o.set("kind", kinds[(int) e.kind]).set("tag", e.xml.getTagName()).set("attrs", attributes(e.xml)).set("box", boxOf(e.box));
    if (e.kind == instui::Kind::line)
        o.set("line", list(e.line.getStartX(), e.line.getStartY(), e.line.getEndX(), e.line.getEndY()));
    if (!e.interactive())
        return o;
    o.set("min", e.minValue).set("max", e.maxValue).set("whole", e.whole).set("first", e.initial);
    if (target != nullptr && target->first)
        o.set("ccFirst", *target->first);
    juce::Array<var> choices, states;
    for (const auto& c : e.choices)
        choices.add(c);
    for (const auto* s : e.xml.getChildWithTagNameIterator("state"))
        states.add(attributes(*s));
    return o.set("choices", choices).set("states", states);
}

var screenOf(const instui::Model& m)
{
    static const char* kinds[] = { "image", "text", "knob", "slider", "menu", "button" };
    juce::Array<var> elements, parts, colours;
    for (size_t i = 0; i < m.elements.size(); ++i)
        elements.add(elementOf(m.elements[i], m.generic && i < m.targets.size() ? &m.targets[i] : nullptr));
    for (const auto& p : m.ariaScreen.parts)
        parts.add(Object().set("kind", kinds[(int) p.kind]).set("box", boxOf(p.box)).set("picture", pathOf(p.picture)).set("slot", pathOf(p.slot))
                      .set("frames", p.frames).set("vertical", p.vertical).set("words", p.words).set("ink", css(p.ink)).set("back", css(p.back))
                      .set("align", p.place.testFlags(juce::Justification::left) ? "left" : p.place.testFlags(juce::Justification::right) ? "right" : "center")
                      .set("small", p.small).set("element", p.cc >= 0 ? m.elementForCc(p.cc) : -1).set("choices", choicesOf(p.choices)));
    for (const auto& c : m.keyColours)
        colours.add(list(c.lo, c.hi, css(c.colour)));
    return Object().set("generic", m.generic).set("width", m.width).set("height", m.height).set("background", css(m.background))
        .set("image", pathOf(m.backgroundImage)).set("folder", pathOf(m.folder)).set("elements", elements).set("keyColours", colours)
        .set("aria", parts.isEmpty() ? var() : var(Object().set("width", m.ariaScreen.width).set("height", m.ariaScreen.height).set("parts", parts)));
}

tuning::Settings settingsFrom(const char* json)
{
    const auto v = juce::JSON::parse(juce::String::fromUTF8(json));
    tuning::Settings s;
    s.mode = (tuning::Mode) juce::jlimit(0, 3, (int) v["mode"]);
    if (const auto* c = v["cents"].getArray())
        for (int i = 0; i < 12 && i < c->size(); ++i)
            s.cents[(size_t) i] = juce::jlimit(-100.0, 100.0, (double) (*c)[i]);
    s.steps = juce::jlimit(1, 96, (int) v["steps"]);
    s.scl = v["scl"].toString();
    s.root = juce::jlimit(0, 11, (int) v["root"]);
    s.a4 = juce::jlimit(400.0, 480.0, (double) v["a4"]);
    s.harmonicSeventh = (bool) v["seventh"];
    s.name = v["name"].toString();
    return s;
}

var toVar(const tuning::Settings& s)
{
    juce::Array<var> cents;
    for (double c : s.cents)
        cents.add(c);
    return Object().set("mode", (int) s.mode).set("cents", cents).set("steps", s.steps).set("scl", s.scl).set("root", s.root)
        .set("a4", s.a4).set("seventh", s.harmonicSeventh).set("name", s.name);
}

juce::String utf8(const char* t) { return juce::String::fromUTF8(t); }

} // namespace

extern "C" {

// ---------------------------------------------------------------- playing (the audio thread)

// Reads an instrument; 1 if it can be played. controls: values from ts_control_values, or ""
EMSCRIPTEN_KEEPALIVE int ts_open(const char* path, int bank, int program, const char* controls, double rate, int voices)
{
    source = { juce::File(utf8(path)), bank, program, utf8(controls) };
    presets.clear();
    if (sampler::isSoundFont(source.file))
    {
        presets = sf2::presets(source.file);
        const bool there = std::any_of(presets.begin(), presets.end(), [&](const sf2::Preset& p) { return p.bank == bank && p.program == program; });
        if (!there && !presets.empty())
        {
            source.bank = presets.front().bank;
            source.program = presets.front().program;
        }
    }
    instrument = sampler::read(source, cacheDir, rate, maxBlock, voices);
    player.forgetNotes();
    player.prepare(*instrument, rate, maxBlock, common);
    player.setTuning(*instrument, tuningNow);
    return instrument->ok ? 1 : 0;
}

// What the window shows of the instrument
EMSCRIPTEN_KEEPALIVE const char* ts_describe()
{
    juce::Array<var> keys, names;
    for (auto k : instrument->keys)
        keys.add((int) k);
    for (const auto& p : presets)
        names.add(Object().set("name", p.name).set("bank", p.bank).set("program", p.program));
    return give(Object().set("ok", instrument->ok).set("regions", instrument->regions).set("keys", keys).set("presets", names)
                    .set("bank", source.bank).set("program", source.program)
                    .set("screen", instrument->model != nullptr ? screenOf(*instrument->model) : var()));
}

EMSCRIPTEN_KEEPALIVE void ts_common(int transpose, float velocity, float pan, float width, float outputDb)
{
    common = { transpose, velocity, pan, width, outputDb, tuningNow.root };
}
EMSCRIPTEN_KEEPALIVE void ts_voices(int voices) { instrument->synth.setNumVoices(voices); }
EMSCRIPTEN_KEEPALIVE void ts_tuning(const char* json)
{
    tuningNow = settingsFrom(json);
    common.root = tuningNow.root;
    player.setTuning(*instrument, tuningNow);
}
EMSCRIPTEN_KEEPALIVE void ts_silence() { player.silence(*instrument); }
// A MIDI message for the next block, at a frame of it
EMSCRIPTEN_KEEPALIVE void ts_midi(int status, int data1, int data2, int frame)
{
    const int kind = status & 0xf0;
    midi.addEvent(kind == 0xc0 || kind == 0xd0 ? juce::MidiMessage(status, data1) : juce::MidiMessage(status, data1, data2), frame);
}
// The bank * 128 + program asked for by MIDI since the last call, or -1
EMSCRIPTEN_KEEPALIVE int ts_program() { return player.takeProgram(); }
EMSCRIPTEN_KEEPALIVE void ts_render(int frames)
{
    juce::AudioBuffer<float> block(out.getArrayOfWritePointers(), 2, juce::jlimit(1, maxBlock, frames));
    block.clear();
    player.process(*instrument, block, midi, common);
    midi.clear();
}
EMSCRIPTEN_KEEPALIVE const float* ts_output(int channel) { return out.getReadPointer(channel); }
EMSCRIPTEN_KEEPALIVE int ts_active() { return instrument->synth.getNumActiveVoices(); }

EMSCRIPTEN_KEEPALIVE void ts_control(int element, int axis, double value)
{
    if (auto* m = instrument->model.get(); m != nullptr && juce::isPositiveAndBelow(element, (int) m->elements.size()))
        m->set(element, axis, value);
}
// Four numbers per element: its value, an XY pad's other one, visible, enabled; then, for an ARIA screen, the controller
// value of each element's control
EMSCRIPTEN_KEEPALIVE const float* ts_values()
{
    values.clear();
    if (const auto* m = instrument->model.get())
    {
        for (int i = 0; i < (int) m->elements.size(); ++i)
            for (float v : { (float) m->get(i, 0), (float) m->get(i, 1), m->visible(i) ? 1.0f : 0.0f, m->enabled(i) ? 1.0f : 0.0f })
                values.push_back(v);
        if (!m->ariaScreen.parts.empty())
            for (int i = 0; i < (int) std::min(m->elements.size(), m->targets.size()); ++i)
                values.push_back(m->ccValue(i));
    }
    return values.data();
}
EMSCRIPTEN_KEEPALIVE int ts_values_count() { return (int) values.size(); }
// A control's value for a controller value on its ARIA screen
EMSCRIPTEN_KEEPALIVE double ts_element_value(int element, float cc)
{
    const auto* m = instrument->model.get();
    return m != nullptr && juce::isPositiveAndBelow(element, (int) m->elements.size()) ? m->elementValue(element, cc) : 0.0;
}

// ---------------------------------------------------------------- the library and the tunings (a worker)

// The instruments under a folder: path, name, where it comes from, whether an ARIA bank named it
EMSCRIPTEN_KEEPALIVE const char* ts_instruments(const char* folder)
{
    Library library { juce::File("/library") };
    juce::Array<var> a;
    for (const auto& f : library.instrumentsIn(juce::File(utf8(folder))))
    {
        const auto t = library.title(f);
        a.add(Object().set("path", f.getFullPathName()).set("name", t.name).set("from", t.from).set("inBank", t.inBank));
    }
    return give(a);
}
EMSCRIPTEN_KEEPALIVE const char* ts_neighbour(const char* path, int step)
{
    return give(pathOf(Library::neighbour(juce::File(utf8(path)), step)));
}
EMSCRIPTEN_KEEPALIVE const char* ts_factory()
{
    juce::Array<var> a;
    for (const auto& s : tuning::factory())
        a.add(toVar(s));
    return give(a);
}
// What the Tuning tab draws of a tuning: the marks of one octave in cents from its root, and a Scala file's own words
EMSCRIPTEN_KEEPALIVE const char* ts_tuning_info(const char* json)
{
    const auto s = settingsFrom(json);
    juce::Array<var> marks;
    for (double c : tuning::octaveMarks(s))
        marks.add(c);
    const auto scl = tuning::parseScl(s.scl);
    return give(Object().set("marks", marks).set("sclOk", scl.ok()).set("description", scl.description).set("degrees", (int) scl.degrees.size())
                    .set("period", scl.ok() ? scl.degrees.back() : 0.0));
}

} // extern "C"
