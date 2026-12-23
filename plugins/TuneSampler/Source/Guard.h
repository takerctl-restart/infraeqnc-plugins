#pragma once

#include <juce_core/juce_core.h>
#include <cmath>

// Instruments come from anywhere, so what is in their files is checked before it is used.
namespace guard {

// A number, or 0 for nan and the infinities, which clamping lets through
template <typename T> T finite(T v) { return std::isfinite(v) ? v : T(0); }
inline double number(const juce::XmlElement& e, const char* name, double fallback = 0.0)
{
    const double v = e.getDoubleAttribute(name, fallback);
    return std::isfinite(v) ? v : fallback;
}
inline double number(const juce::String& text) { return finite(text.getDoubleValue()); }

// Whether a path names another computer (//server/share) or a device (//./, //?/). Windows signs in to a server by
// itself as soon as a file on it is asked for, so opening an instrument must not reach for one its file names.
inline bool elsewhere(const juce::String& path) { return path.trimStart().replaceCharacter('\\', '/').startsWith("//"); }

// A file an instrument names, seen from its folder; no file if it is elsewhere. (An instrument that lies on a server
// itself names its files from its folder, and that works.)
inline juce::File within(const juce::File& folder, const juce::String& path)
{
    return path.isEmpty() || elsewhere(path) ? juce::File() : folder.getChildFile(path.replaceCharacter('\\', '/'));
}

// One line of text: a name or path written into an SFZ must not start a line of its own
inline juce::String oneLine(const juce::String& text) { return text.replaceCharacters("\r\n\t", "   "); }

constexpr juce::int64 maxText = 16 * 1024 * 1024;   // bytes; the largest instruments' texts are a few MB

// An XML text read into elements, or null. JUCE's reader calls itself for each level and unfolds the entities a text
// declares, so one that is nested deeper than any instrument, or declares some, is not read.
inline std::unique_ptr<juce::XmlElement> xml(const juce::String& text)
{
    if (text.containsIgnoreCase("<!ENTITY"))
        return nullptr;
    int depth = 0;
    for (auto p = text.getCharPointer(); !p.isEmpty();)
    {
        if (p.getAndAdvance() != '<')
            continue;
        if (*p == '!')
        {
            // Tags in comments and CDATA are no tags
            const char* end = p.compareUpTo(juce::CharPointer_ASCII("!--"), 3) == 0 ? "-->"
                            : p.compareUpTo(juce::CharPointer_ASCII("![CDATA["), 8) == 0 ? "]]>" : ">";
            const int at = juce::CharacterFunctions::indexOf(p, juce::CharPointer_ASCII(end));
            if (at < 0)
                break;
            p += at;
        }
        else if (*p == '/')
            depth = std::max(0, depth - 1);
        else if (*p != '?')
        {
            // To the end of the tag; "/>" closes it at once
            juce::juce_wchar last = 0, quote = 0;
            for (; !p.isEmpty() && (quote != 0 || *p != '>'); ++p)
            {
                last = *p;
                if (quote != 0) quote = last == quote ? 0 : quote;
                else if (last == '"' || last == '\'') quote = last;
            }
            if (last != '/' && ++depth > 64)
                return nullptr;
        }
    }
    return juce::parseXML(text);
}
inline std::unique_ptr<juce::XmlElement> xml(const juce::File& file)
{
    return file.existsAsFile() && file.getSize() <= maxText ? xml(file.loadFileAsString()) : nullptr;
}

} // namespace guard
