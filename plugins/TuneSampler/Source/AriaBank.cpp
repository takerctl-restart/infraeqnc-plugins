#include "AriaBank.h"

namespace aria {
namespace {

// A bank starts with a <Key> beside its <AriaBank>, which an XML reader takes for the whole document:
// read from the element that is wanted
std::unique_ptr<juce::XmlElement> parseFrom(const juce::File& file, const char* tag)
{
    if (!file.existsAsFile() || file.getSize() > 4 * 1024 * 1024)
        return nullptr;
    const auto text = file.loadFileAsString();
    const int start = text.indexOf(juce::String("<") + tag);
    auto xml = start < 0 ? nullptr : juce::parseXML(text.substring(start));
    return xml != nullptr && xml->hasTagName(tag) ? std::move(xml) : nullptr;
}

juce::File at(const juce::File& folder, const juce::String& path) { return folder.getChildFile(path.replaceCharacter('\\', '/')); }

void addDefines(const juce::XmlElement& e, keymap::Defines& into)
{
    for (const auto* d : e.getChildWithTagNameIterator("Define"))
    {
        const auto name = d->getStringAttribute("name").trim();
        if (name.isNotEmpty())
            into[name.startsWith("$") ? name : "$" + name] = d->getStringAttribute("value");
    }
}

// Only a controller's number: other parameters (of the ARIA Player itself) have names, and give -1
int controller(const juce::XmlElement& e)
{
    const auto param = e.getStringAttribute("param").trim();
    return param.isNotEmpty() && param.length() < 5 && param.containsOnly("0123456789") && param.getIntValue() < keymap::numControllers
               ? param.getIntValue() : -1;
}

std::vector<std::pair<juce::String, float>> choices(const juce::XmlElement& e)
{
    std::vector<std::pair<juce::String, float>> out;
    for (const auto* item : e.getChildWithTagNameIterator("OptionItem"))
        out.emplace_back(item->getStringAttribute("name"), juce::jlimit(0.0f, 1.0f, (float) item->getDoubleAttribute("value")));
    return out;
}

// #RRGGBB or #RRGGBBAA
juce::Colour colour(const juce::XmlElement& e, const char* name, juce::Colour fallback)
{
    auto t = e.getStringAttribute(name).trim().removeCharacters("#");
    if (t.length() == 6)
        t << "FF";
    if (t.length() != 8 || !t.containsOnly("0123456789abcdefABCDEF"))
        return fallback;
    const auto v = (juce::uint32) t.getHexValue64();
    return juce::Colour((v >> 8) | (v << 24));
}

void addParts(const juce::XmlElement& parent, const juce::File& folder, Screen& s)
{
    for (const auto* e : parent.getChildIterator())
    {
        Part p;
        p.box = juce::Rectangle<double>(e->getDoubleAttribute("x"), e->getDoubleAttribute("y"),
                                        e->getDoubleAttribute("w"), e->getDoubleAttribute("h")).toFloat();
        auto file = [&](const char* name) {
            const auto path = e->getStringAttribute(name).trim();
            return path.isEmpty() ? juce::File() : at(folder, path);
        };
        p.picture = file("image");
        p.cc = controller(*e);
        p.ink = colour(*e, "color_text", p.ink);
        p.small = e->getStringAttribute("font_size").equalsIgnoreCase("small");
        const auto align = e->getStringAttribute("alignment").trim().toLowerCase();
        p.place = align == "left" ? juce::Justification::centredLeft : align == "right" ? juce::Justification::centredRight
                                                                                        : juce::Justification::centred;
        bool known = true;
        if (e->hasTagName("StaticImage"))
            p.kind = Part::image;
        else if (e->hasTagName("StaticText"))
        {
            p.kind = Part::text;
            p.words = e->getStringAttribute("text");
        }
        else if (p.cc < 0)
            known = false;
        else if (e->hasTagName("Knob"))
        {
            p.kind = Part::knob;
            p.frames = juce::jlimit(1, 4096, e->getIntAttribute("frames", 1));
        }
        else if (e->hasTagName("Slider"))
        {
            p.kind = Part::slider;
            p.picture = file("image_handle");
            p.slot = file("image_bg");
            p.vertical = !e->getStringAttribute("orientation").equalsIgnoreCase("horizontal");
        }
        else if (e->hasTagName("OnOffButton"))
        {
            p.kind = Part::button;
            p.frames = 2;
        }
        else if (e->hasTagName("OptionMenu"))
        {
            p.kind = Part::menu;
            p.choices = choices(*e);
            if (!e->getBoolAttribute("transparent", false))
                p.back = colour(*e, "color_back", p.back);
            known = !p.choices.empty();
        }
        else
            known = false;
        if (known)
            s.parts.push_back(std::move(p));
        addParts(*e, folder, s);
    }
}

struct Text { juce::String text; float x, y; };

void collect(const juce::XmlElement& e, std::vector<Text>& texts, std::vector<const juce::XmlElement*>& found)
{
    for (const auto* c : e.getChildIterator())
    {
        if (c->hasTagName("StaticText"))
            texts.push_back({ c->getStringAttribute("text").trim(),
                              (float) (c->getDoubleAttribute("x") + c->getDoubleAttribute("w") * 0.5),
                              (float) c->getDoubleAttribute("y") });
        else if (c->hasAttribute("param"))
            found.push_back(c);
        collect(*c, texts, found);
    }
}

// The text over a control's middle, closest to it
juce::String nameFor(const juce::XmlElement& c, const std::vector<Text>& texts)
{
    const float x = (float) (c.getDoubleAttribute("x") + c.getDoubleAttribute("w", 34.0) * 0.5);   // a knob gives no width
    const float y = (float) c.getDoubleAttribute("y");
    juce::String best;
    float nearest = 1.0e9f;
    for (const auto& t : texts)
    {
        const float across = std::abs(t.x - x), up = y - t.y;
        if (t.text.isEmpty() || across > 30.0f || up <= 0.0f || up > 50.0f || across + up >= nearest)
            continue;
        nearest = across + up;
        best = t.text;
    }
    return best;
}

} // namespace

std::vector<Program> programs(const juce::File& bankFile)
{
    std::vector<Program> out;
    const auto bank = parseFrom(bankFile, "AriaBank");
    if (bank == nullptr)
        return out;
    const auto folder = bankFile.getParentDirectory();
    for (const auto* program : bank->getChildWithTagNameIterator("AriaProgram"))
        for (const auto* element : program->getChildWithTagNameIterator("AriaElement"))
        {
            Program p;
            p.sfz = at(folder, element->getStringAttribute("path"));
            if (!p.sfz.existsAsFile())
                continue;
            p.name = program->getStringAttribute("name").trim();
            p.bank = bank->getStringAttribute("name").trim();
            addDefines(*bank, p.defines);
            addDefines(*program, p.defines);
            addDefines(*element, p.defines);
            if (const auto gui = program->getStringAttribute("gui"); gui.isNotEmpty())
                p.gui = at(folder, gui);
            if (p.name.isEmpty())
                p.name = p.sfz.getFileNameWithoutExtension();
            out.push_back(std::move(p));
        }
    return out;
}

Program find(const juce::File& sfz, std::vector<Program>* siblings)
{
    auto folder = sfz.getParentDirectory();
    for (int up = 0; up < 4; ++up)
    {
        for (const auto& file : folder.findChildFiles(juce::File::findFiles, false, "*.bank.xml"))
        {
            auto all = programs(file);
            for (const auto& p : all)
                if (p.sfz == sfz)
                {
                    const auto found = p;
                    if (siblings != nullptr)
                        *siblings = std::move(all);
                    return found;
                }
        }
        const auto parent = folder.getParentDirectory();
        if (parent == folder)
            break;
        folder = parent;
    }
    return {};
}

std::vector<Control> controls(const juce::File& gui)
{
    std::vector<Control> out;
    const auto xml = parseFrom(gui, "GUI");
    if (xml == nullptr)
        return out;
    std::vector<Text> texts;
    std::vector<const juce::XmlElement*> found;
    collect(*xml, texts, found);
    for (const auto* e : found)
    {
        Control c;
        c.cc = controller(*e);
        if (c.cc < 0)
            continue;
        if (std::any_of(out.begin(), out.end(), [&](const Control& o) { return o.cc == c.cc; }))
            continue;
        c.name = nameFor(*e, texts);
        if (e->hasTagName("OnOffButton"))
            c.kind = Control::button;
        c.choices = choices(*e);
        if (!c.choices.empty())
            c.kind = Control::menu;
        out.push_back(std::move(c));
    }
    return out;
}

Screen screen(const juce::File& gui)
{
    Screen s;
    const auto xml = parseFrom(gui, "GUI");
    if (xml == nullptr)
        return s;
    s.width = juce::jlimit(50, 4000, xml->getIntAttribute("w", s.width));
    s.height = juce::jlimit(50, 4000, xml->getIntAttribute("h", s.height));
    addParts(*xml, gui.getParentDirectory(), s);
    if (std::none_of(s.parts.begin(), s.parts.end(), [](const Part& p) { return p.cc >= 0; }))
        s.parts.clear();
    return s;
}

} // namespace aria
