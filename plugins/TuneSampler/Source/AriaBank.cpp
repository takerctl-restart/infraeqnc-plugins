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

Program find(const juce::File& sfz)
{
    auto folder = sfz.getParentDirectory();
    for (int up = 0; up < 4; ++up)
    {
        for (const auto& file : folder.findChildFiles(juce::File::findFiles, false, "*.bank.xml"))
        {
            const auto bank = parseFrom(file, "AriaBank");
            if (bank == nullptr)
                continue;
            for (const auto* program : bank->getChildWithTagNameIterator("AriaProgram"))
                for (const auto* element : program->getChildWithTagNameIterator("AriaElement"))
                    if (at(folder, element->getStringAttribute("path")) == sfz)
                    {
                        Program p;
                        addDefines(*bank, p.defines);
                        addDefines(*program, p.defines);
                        addDefines(*element, p.defines);
                        if (const auto gui = program->getStringAttribute("gui"); gui.isNotEmpty())
                            p.gui = at(folder, gui);
                        return p;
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
        // Only a controller's number: other parameters (of the ARIA Player itself) have names
        const auto param = e->getStringAttribute("param").trim();
        if (param.isEmpty() || !param.containsOnly("0123456789") || param.getIntValue() >= keymap::numControllers)
            continue;
        Control c;
        c.cc = param.getIntValue();
        if (std::any_of(out.begin(), out.end(), [&](const Control& o) { return o.cc == c.cc; }))
            continue;
        c.name = nameFor(*e, texts);
        if (e->hasTagName("OnOffButton"))
            c.kind = Control::button;
        for (const auto* item : e->getChildWithTagNameIterator("OptionItem"))
            c.choices.emplace_back(item->getStringAttribute("name"), juce::jlimit(0.0f, 1.0f, (float) item->getDoubleAttribute("value")));
        if (!c.choices.empty())
            c.kind = Control::menu;
        out.push_back(std::move(c));
    }
    return out;
}

} // namespace aria
