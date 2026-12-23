#include "InstrumentUi.h"
#include "Guard.h"

namespace instui {
namespace {

// Settings a binding may move inside the sound (carried into the SFZ)
bool carried(const juce::String& p)
{
    static const char* names[] = { "AMP_VOLUME", "TAG_VOLUME", "PAN", "GLOBAL_TUNING", "GROUP_TUNING", "ENV_ATTACK",
                                   "ENV_DECAY", "ENV_SUSTAIN", "ENV_RELEASE", "ENV_HOLD", "ENV_DELAY", "AMP_VEL_TRACK",
                                   "ENABLED", "TAG_ENABLED" };
    for (auto* n : names)
        if (p == n)
            return true;
    return false;
}

// What a setting is before anything moves it
double neutral(const juce::String& p)
{
    if (p == "AMP_VOLUME" || p == "TAG_VOLUME" || p == "ENV_SUSTAIN" || p == "AMP_VEL_TRACK" || p == "ENABLED"
        || p == "TAG_ENABLED")
        return 1.0;
    if (p == "FX_FILTER_FREQUENCY")
        return 22000.0;
    return 0.0;
}

double valueOf(const juce::String& text)
{
    const auto t = text.trim();
    if (t.equalsIgnoreCase("true")) return 1.0;
    if (t.equalsIgnoreCase("false")) return 0.0;
    return guard::number(t);
}

juce::Colour colourOf(const juce::String& text, juce::Colour fallback)
{
    auto t = text.trim().removeCharacters("#");
    if (t.startsWithIgnoreCase("0x"))
        t = t.substring(2);
    if (t.length() == 6)
        t = "FF" + t;
    if (t.length() != 8 || !t.containsOnly("0123456789abcdefABCDEF"))
        return fallback;
    return juce::Colour((juce::uint32) t.getHexValue64());
}

Binding readBinding(const juce::XmlElement& e)
{
    Binding b;
    b.type = e.getStringAttribute("type").toLowerCase();
    b.level = e.getStringAttribute("level").toLowerCase();
    b.parameter = e.getStringAttribute("parameter").toUpperCase();
    b.identifier = e.getStringAttribute("identifier");
    b.position = e.getIntAttribute("position", 0);
    if (b.level == "group" && e.hasAttribute("groupIndex")) b.position = e.getIntAttribute("groupIndex");
    if (b.type == "control" && e.hasAttribute("controlIndex")) b.position = e.getIntAttribute("controlIndex");
    if (e.hasAttribute("effectIndex")) b.effectIndex = e.getIntAttribute("effectIndex");
    if (b.type == "effect" && b.level == "instrument" && b.effectIndex < 0) b.effectIndex = b.position;
    const auto translation = e.getStringAttribute("translation").toLowerCase();
    if (translation == "table")
    {
        b.translation = Binding::table;
        for (const auto& pair : juce::StringArray::fromTokens(e.getStringAttribute("translationTable", "0,0;1,1"), ";", ""))
            if (pair.contains(","))
                b.points.emplace_back(guard::number(pair.upToFirstOccurrenceOf(",", false, false)),
                                      guard::number(pair.fromFirstOccurrenceOf(",", false, false)));
        std::sort(b.points.begin(), b.points.end());
    }
    else if (translation == "fixed_value")
    {
        b.translation = Binding::fixed;
        b.fixedValue = valueOf(e.getStringAttribute("translationValue"));
    }
    b.scaled = e.hasAttribute("translationOutputMin") || e.hasAttribute("translationOutputMax");
    b.outMin = guard::number(e, "translationOutputMin", 0.0);
    b.outMax = guard::number(e, "translationOutputMax", 1.0);
    b.reversed = e.getBoolAttribute("translationReversed", false);
    b.triggerOnLoad = e.getBoolAttribute("triggerOnLoad", true);
    return b;
}

std::vector<Binding> bindingsIn(const juce::XmlElement& e)
{
    std::vector<Binding> list;
    for (const auto* b : e.getChildWithTagNameIterator("binding"))
        list.push_back(readBinding(*b));
    return list;
}

// Gives each binding that moves a setting inside the sound its target, shared by bindings to the same setting
void resolve(Model& m, Binding& b)
{
    Target t;
    if ((b.type == "amp" || b.type == "general") && carried(b.parameter))
    {
        if (b.level == "instrument") t.scope = Target::inInstrument;
        else if (b.level == "group") { t.scope = Target::inGroup; t.group = b.position; }
        else if (b.level == "tag" && b.identifier.isNotEmpty()) { t.scope = Target::inTag; t.tag = b.identifier; }
        else return;
    }
    else if (b.type == "effect" && b.level == "group" && b.parameter == "FX_FILTER_FREQUENCY")
    {
        t.scope = Target::inGroup;
        t.group = b.position;
        t.effect = std::max(0, b.effectIndex);
    }
    else
        return;
    t.parameter = b.parameter;
    for (size_t i = 0; i < m.targets.size(); ++i)
    {
        const auto& o = m.targets[i];
        if (o.scope == t.scope && o.parameter == t.parameter && o.group == t.group && o.tag == t.tag && o.effect == t.effect)
        {
            b.target = (int) i;
            return;
        }
    }
    if (firstCC + (int) m.targets.size() >= keymap::numControllers)
        return;   // no controller left to carry it
    t.cc = firstCC + (int) m.targets.size();
    b.target = (int) m.targets.size();
    m.targets.push_back(t);
}

} // namespace

double Binding::translate(double v, double inMin, double inMax) const
{
    switch (translation)
    {
        case fixed:
            return fixedValue;
        case table:
        {
            if (points.empty())
                return v;
            if (v <= points.front().first)
                return points.front().second;
            for (size_t i = 1; i < points.size(); ++i)
                if (v <= points[i].first)
                {
                    const auto [x0, y0] = points[i - 1];
                    const auto [x1, y1] = points[i];
                    return x1 > x0 ? y0 + (v - x0) / (x1 - x0) * (y1 - y0) : y1;
                }
            return points.back().second;
        }
        case linear:
        default:
        {
            if (!scaled)
                return reversed ? inMax - (v - inMin) : v;
            double t = inMax > inMin ? (v - inMin) / (inMax - inMin) : v;
            if (reversed)
                t = 1.0 - t;
            return outMin + t * (outMax - outMin);
        }
    }
}

double Target::norm(double v) const
{
    double n = v;
    if (parameter == "AMP_VOLUME" || parameter == "TAG_VOLUME")
        n = ((v > 0.0 ? juce::jlimit(-90.0, 24.0, 20.0 * std::log10(v)) : -90.0) + 90.0) / 114.0;
    else if (parameter == "PAN") n = (v + 100.0) / 200.0;
    else if (parameter.endsWith("_TUNING")) n = (v + 36.0) / 72.0;
    else if (parameter == "ENV_ATTACK" || parameter == "ENV_HOLD" || parameter == "ENV_DELAY") n = v / 10.0;
    else if (parameter == "ENV_DECAY" || parameter == "ENV_RELEASE") n = v / 25.0;
    else if (parameter.endsWith("ENABLED")) n = v > 0.5 ? 1.0 : 0.0;
    else if (parameter == "FX_FILTER_FREQUENCY") n = std::log2(std::max(20.0, v) / 20.0) / 10.0;
    return juce::jlimit(0.0, 1.0, guard::finite(n));
}

void Model::start()
{
    const size_t n = elements.size();
    values = std::make_unique<std::atomic<double>[]>(n * 2 + 1);
    flags = std::make_unique<std::atomic<bool>[]>(n * 2 + 1);
    ccOut = std::make_unique<std::atomic<float>[]>(targets.size() + 1);
    for (size_t i = 0; i < targets.size(); ++i)
        ccOut[i] = (float) targets[i].norm(targets[i].first.value_or(neutral(targets[i].parameter)));
    midiWanted.fill(false);
    for (const auto& [number, list] : midi)
        if (juce::isPositiveAndBelow(number, 128))
            midiWanted[(size_t) number] = true;
    int slot = 0;
    for (size_t i = 0; i < n; ++i)
    {
        auto& e = elements[i];
        flags[i * 2] = e.xml.getBoolAttribute("visible", true);
        flags[i * 2 + 1] = e.xml.getBoolAttribute("enabled", true);
        if (e.kind == Kind::knob)
            e.initial = juce::jlimit(std::min(e.minValue, e.maxValue), std::max(e.minValue, e.maxValue), e.initial);
        values[i * 2] = e.initial;
        values[i * 2 + 1] = e.kind == Kind::xypad ? guard::number(e.xml, "yValue", 0.0) : 0.0;
        if (e.interactive() && slot < numSlots)
            e.slot = slot++;
        if (e.kind == Kind::xypad && slot < numSlots)
            e.slotY = slot++;
    }
    // Each control's first value reaches what it moves, in the order of the screen
    for (size_t i = 0; i < n; ++i)
    {
        const auto& e = elements[i];
        for (int axis = 0; axis < (e.kind == Kind::xypad ? 2 : 1); ++axis)
        {
            const double v = get((int) i, axis);
            const int choice = e.kind == Kind::button ? juce::roundToInt(v) : e.kind == Kind::menu ? juce::roundToInt(v) - 1 : axis;
            if (!juce::isPositiveAndBelow(choice, (int) e.bindings.size()))
                continue;
            int left = maxMoves;
            for (const auto& b : e.bindings[(size_t) choice])
                if (b.triggerOnLoad)
                    fire(b, v, e.kind == Kind::xypad ? 0.0 : e.minValue, e.kind == Kind::xypad ? 1.0 : e.maxValue, left);
        }
    }
}

double Model::get(int element, int axis) const
{
    return juce::isPositiveAndBelow(element, (int) elements.size()) ? values[(size_t) element * 2 + (size_t) axis].load() : 0.0;
}

void Model::set(int element, int axis, double value)
{
    int left = maxMoves;
    setValue(element, axis, value, left);
}

void Model::setValue(int element, int axis, double value, int& left)
{
    if (--left < 0 || !juce::isPositiveAndBelow(element, (int) elements.size()))
        return;
    const auto& e = elements[(size_t) element];
    double v = guard::finite(value);
    int choice = axis;
    double inMin = 0.0, inMax = 1.0;
    switch (e.kind)
    {
        case Kind::knob:
            inMin = std::min(e.minValue, e.maxValue);
            inMax = std::max(e.minValue, e.maxValue);
            v = juce::jlimit(inMin, inMax, e.whole ? (double) juce::roundToInt(v) : v);
            inMin = e.minValue;
            inMax = e.maxValue;
            choice = 0;
            break;
        case Kind::button:
            v = juce::jlimit(0, std::max(0, e.choices.size() - 1), juce::roundToInt(v));
            choice = (int) v;
            break;
        case Kind::menu:
            v = juce::jlimit(0, e.choices.size(), juce::roundToInt(v));
            choice = (int) v - 1;
            break;
        case Kind::xypad:
            v = juce::jlimit(0.0, 1.0, v);
            break;
        default:
            choice = -1;
            break;
    }
    values[(size_t) element * 2 + (size_t) juce::jlimit(0, 1, axis)] = v;
    if (juce::isPositiveAndBelow(choice, (int) e.bindings.size()))
        for (const auto& b : e.bindings[(size_t) choice])
            fire(b, v, inMin, inMax, left);
}

void Model::fire(const Binding& b, double value, double inMin, double inMax, int& left)
{
    const double out = b.translate(value, inMin, inMax);
    if (b.type == "control")
    {
        if (!juce::isPositiveAndBelow(b.position, (int) elements.size()))
            return;
        if (b.parameter == "VALUE") setValue(b.position, 0, out, left);
        else if (b.parameter == "X_VALUE") setValue(b.position, 0, out, left);
        else if (b.parameter == "Y_VALUE") setValue(b.position, 1, out, left);
        else if (b.parameter == "VISIBLE") flags[(size_t) b.position * 2] = out > 0.5;
        else if (b.parameter == "ENABLED") flags[(size_t) b.position * 2 + 1] = out > 0.5;
    }
    else if (b.type == "effect" && b.level == "instrument")
    {
        if (chain == nullptr)
            return;
        if (auto* fx = chain->at(b.effectIndex))
        {
            if (b.parameter == "ENABLED")
                fx->enabled = out > 0.5;
            else if (const int p = fx::paramFromBinding(b.parameter); p >= 0)
                fx->params[(size_t) p] = fx::limited(out);
        }
    }
    else if (juce::isPositiveAndBelow(b.target, (int) targets.size()))
        ccOut[(size_t) b.target] = (float) targets[(size_t) b.target].norm(out);
}

void Model::midiController(int number, int value)
{
    const auto it = midi.find(number);
    int left = maxMoves;
    if (it != midi.end())
        for (const auto& b : it->second)
            fire(b, value, 0.0, 127.0, left);
}

double Model::fromSlot(int element, int axis, float n) const
{
    if (!juce::isPositiveAndBelow(element, (int) elements.size()))
        return 0.0;
    const auto& e = elements[(size_t) element];
    switch (e.kind)
    {
        case Kind::knob: return e.minValue + n * (e.maxValue - e.minValue);
        case Kind::button: return juce::roundToInt(n * (float) std::max(0, e.choices.size() - 1));
        case Kind::menu: return e.choices.isEmpty() ? 0 : 1 + juce::roundToInt(n * (float) (e.choices.size() - 1));
        case Kind::xypad: return n;
        default: return 0.0;
    }
    juce::ignoreUnused(axis);
}

float Model::toSlot(int element, int axis) const
{
    if (!juce::isPositiveAndBelow(element, (int) elements.size()))
        return 0.0f;
    const auto& e = elements[(size_t) element];
    const double v = get(element, axis);
    switch (e.kind)
    {
        case Kind::knob: return e.maxValue != e.minValue ? (float) juce::jlimit(0.0, 1.0, (v - e.minValue) / (e.maxValue - e.minValue)) : 0.0f;
        case Kind::button: return e.choices.size() > 1 ? (float) (v / (e.choices.size() - 1)) : 0.0f;
        case Kind::menu: return e.choices.size() > 1 ? (float) juce::jlimit(0.0, 1.0, (v - 1) / (e.choices.size() - 1)) : 0.0f;
        case Kind::xypad: return (float) v;
        default: return 0.0f;
    }
}

int Model::elementForSlot(int slot, int* axis) const
{
    for (size_t i = 0; i < elements.size(); ++i)
    {
        if (elements[i].slot == slot) { *axis = 0; return (int) i; }
        if (elements[i].slotY == slot) { *axis = 1; return (int) i; }
    }
    return -1;
}

std::unique_ptr<Model> fromDecentSampler(const juce::XmlElement& root, const juce::File& folder)
{
    const auto* ui = root.getChildByName("ui");
    const auto* effects = root.getChildByName("effects");
    const auto* midi = root.getChildByName("midi");
    auto m = std::make_unique<Model>();
    m->folder = folder;
    m->chain = std::make_unique<fx::Chain>(effects);
    if (ui != nullptr)
    {
        m->width = std::max(1, ui->getIntAttribute("width", 812));
        m->height = std::max(1, ui->getIntAttribute("height", 375));
        m->background = colourOf(ui->getStringAttribute("bgColor"), juce::Colour(0xff000000));
        if (const auto bg = ui->getStringAttribute("bgImage"); bg.isNotEmpty())
            m->backgroundImage = guard::within(folder, bg);
        if (const auto* keyboard = ui->getChildByName("keyboard"))
            for (const auto* c : keyboard->getChildWithTagNameIterator("color"))
                m->keyColours.push_back({ c->getIntAttribute("loNote"), c->getIntAttribute("hiNote"),
                                          colourOf(c->getStringAttribute("color"), juce::Colours::transparentBlack) });
        if (const auto* tab = ui->getChildByName("tab"))
            for (const auto* x : tab->getChildIterator())
            {
                const auto tag = x->getTagName().toLowerCase();
                Element e;
                e.xml = *x;
                e.box = { (float) guard::number(*x, "x"), (float) guard::number(*x, "y"),
                          (float) guard::number(*x, "width"), (float) guard::number(*x, "height") };
                if (tag == "label") e.kind = Kind::label;
                else if (tag == "image" || tag == "multiframeimage") e.kind = Kind::image;
                else if (tag == "rectangle") e.kind = Kind::rect;
                else if (tag == "line")
                {
                    e.kind = Kind::line;
                    e.line = { (float) guard::number(*x, "x1"), (float) guard::number(*x, "y1"),
                               (float) guard::number(*x, "x2"), (float) guard::number(*x, "y2") };
                }
                else if (tag == "labeled-knob" || tag == "control")
                {
                    e.kind = Kind::knob;
                    e.minValue = guard::number(*x, "minValue", 0.0);
                    e.maxValue = guard::number(*x, "maxValue", 1.0);
                    e.initial = guard::number(*x, "value", 0.0);
                    const auto type = x->getStringAttribute(x->hasAttribute("valueType") ? "valueType" : "type").toLowerCase();
                    e.whole = type == "integer" || type == "multi_state";
                    e.bindings.push_back(bindingsIn(*x));
                }
                else if (tag == "button")
                {
                    e.kind = Kind::button;
                    e.initial = x->getIntAttribute("value", 0);
                    for (const auto* s : x->getChildWithTagNameIterator("state"))
                    {
                        e.choices.add(s->getStringAttribute("name"));
                        e.bindings.push_back(bindingsIn(*s));
                    }
                }
                else if (tag == "menu")
                {
                    e.kind = Kind::menu;
                    for (const auto* o : x->getChildWithTagNameIterator("option"))
                    {
                        e.choices.add(o->getStringAttribute("name"));
                        e.bindings.push_back(bindingsIn(*o));
                    }
                    e.initial = x->getIntAttribute("value", e.choices.isEmpty() ? 0 : 1);
                }
                else if (tag == "xypad")
                {
                    e.kind = Kind::xypad;
                    e.initial = guard::number(*x, "xValue", 0.0);
                    for (const char* axis : { "x", "y" })
                    {
                        const auto* a = x->getChildByName(axis);
                        e.bindings.push_back(a != nullptr ? bindingsIn(*a) : std::vector<Binding> {});
                    }
                }
                else
                    continue;   // drawbars, oscilloscopes: not drawn; they do not count as controls here either
                m->elements.push_back(std::move(e));
            }
    }
    if (midi != nullptr)
        for (const auto* cc : midi->getChildWithTagNameIterator("cc"))
        {
            auto& list = m->midi[cc->getIntAttribute("number", -1)];
            for (auto& b : bindingsIn(*cc))
                list.push_back(b);
        }
    if (ui == nullptr && m->chain->size() == 0 && m->midi.empty())
        return nullptr;
    for (auto& e : m->elements)
        for (auto& list : e.bindings)
            for (auto& b : list)
                resolve(*m, b);
    for (auto& [number, list] : m->midi)
        for (auto& b : list)
            resolve(*m, b);
    m->start();
    return m;
}

int Model::elementForCc(int cc) const
{
    // An SFZ's controls and targets go in pairs
    for (int i = 0; i < (int) targets.size() && i < (int) elements.size(); ++i)
        if (targets[(size_t) i].cc == cc)
            return i;
    return -1;
}

double Model::elementValue(int element, float cc) const
{
    const auto& e = elements[(size_t) element];
    if (e.kind == Kind::knob)
        return cc;
    int nearest = 0;
    auto off = [&](int i) { return std::abs(e.bindings[(size_t) i].front().fixedValue - (double) cc); };
    for (int i = 1; i < (int) e.bindings.size(); ++i)
        if (off(i) < off(nearest))
            nearest = i;
    return e.kind == Kind::menu ? nearest + 1 : nearest;
}

std::unique_ptr<Model> fromSfz(const keymap::Controls& c, const std::vector<aria::Control>& screen, aria::Screen drawn)
{
    if (c.labels.empty() && screen.empty() && !c.image.existsAsFile())
        return nullptr;
    auto m = std::make_unique<Model>();
    m->generic = true;
    m->ariaScreen = std::move(drawn);
    m->backgroundImage = c.image;
    m->folder = c.image.getParentDirectory();
    m->chain = std::make_unique<fx::Chain>();

    // The SFZ's names say more than the texts on the screen, which lean on where they stand ("Volume" under "KICK")
    auto list = screen;
    for (const auto& [number, name] : c.labels)
    {
        const auto it = std::find_if(list.begin(), list.end(), [n = number](const aria::Control& a) { return a.cc == n; });
        if (it != list.end())
        {
            if (name.isNotEmpty())
                it->name = name;
            continue;
        }
        aria::Control a;
        a.cc = number;
        a.name = name;
        list.push_back(std::move(a));
    }
    for (const auto& a : list)
    {
        Element e;
        e.xml.setAttribute("label", a.name.isNotEmpty() ? a.name : "CC " + juce::String(a.cc));
        const auto it = c.defaults.find(a.cc);
        const double first = it != c.defaults.end() ? it->second : 0.0;
        Target t;
        t.parameter = "CC";
        t.cc = a.cc;
        t.first = first;
        Binding b;
        b.type = "cc";
        b.target = (int) m->targets.size();
        m->targets.push_back(t);
        if (a.kind == aria::Control::knob)
        {
            e.kind = Kind::knob;
            e.initial = first;
            e.bindings.push_back({ b });
        }
        else
        {
            // A choice sends its value when it is picked; until then the controller keeps the SFZ's own first value,
            // which may lie between two choices
            const bool menu = a.kind == aria::Control::menu;
            e.kind = menu ? Kind::menu : Kind::button;
            const auto choices = menu ? a.choices : std::vector<std::pair<juce::String, float>> { { "Off", 0.0f }, { "On", 1.0f } };
            b.translation = Binding::fixed;
            b.triggerOnLoad = false;
            int nearest = 0;
            for (int i = 0; i < (int) choices.size(); ++i)
            {
                e.choices.add(choices[(size_t) i].first);
                b.fixedValue = choices[(size_t) i].second;
                e.bindings.push_back({ b });
                if (std::abs(b.fixedValue - first) < std::abs(choices[(size_t) nearest].second - first))
                    nearest = i;
            }
            e.initial = menu ? nearest + 1 : nearest;
        }
        m->elements.push_back(std::move(e));
    }
    m->start();
    return m;
}

} // namespace instui
