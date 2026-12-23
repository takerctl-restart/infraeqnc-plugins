#include "KeyMap.h"
#include "Guard.h"
#include <string>

namespace keymap {
namespace {

// The opcodes read here, per header level
struct Ranges
{
    int lokey = -1, hikey = -1;
    void set(const juce::String& op, int key)
    {
        if (op == "key") lokey = hikey = key;
        else if (op == "lokey") lokey = key;
        else if (op == "hikey") hikey = key;
    }
    void inherit(const Ranges& parent)
    {
        if (lokey < 0) lokey = parent.lokey;
        if (hikey < 0) hikey = parent.hikey;
    }
};

struct Scanner
{
    Keys keys {};
    Defines defines;
    Ranges global, master, group, region;
    bool inRegion = false;
    std::array<bool, 128> switches {};
    int swLo = -1, swHi = -1;
    Controls controls;
    juce::File root;              // the instrument's folder: paths count from it
    juce::String defaultPath;
    int files = 0;                // read so far, and the characters in them once their names are filled in
    juce::int64 characters = 0;
    bool tooMuch = false;
    static constexpr int maxFiles = 4096;
    static constexpr juce::int64 maxCharacters = 128 * 1024 * 1024;
    static constexpr size_t maxLine = 1024 * 1024;

    // An opcode of the <control> header
    void control(const juce::String& op, const juce::String& value)
    {
        auto number = [&](const char* prefix) { return op.substring((int) strlen(prefix)).getIntValue(); };
        if (op == "default_path")
            defaultPath = value.replace("\\", "/");
        else if (op == "image")
            controls.image = guard::within(root, defaultPath + value);
        else if (op.startsWith("label_cc"))
        {
            if (juce::isPositiveAndBelow(number("label_cc"), numControllers))
                controls.labels.emplace_back(number("label_cc"), value);
        }
        else if (op.startsWith("set_hdcc"))
            controls.defaults[number("set_hdcc")] = juce::jlimit(0.0f, 1.0f, (float) guard::number(value));
        else if (op.startsWith("set_cc"))
            controls.defaults[number("set_cc")] = juce::jlimit(0.0f, 1.0f, (float) guard::number(value) / 127.0f);
    }

    void endRegion()
    {
        if (!inRegion)
            return;
        Ranges r = region;
        r.inherit(group);
        r.inherit(master);
        r.inherit(global);
        const int lo = juce::jlimit(0, 127, r.lokey < 0 ? 0 : r.lokey), hi = juce::jlimit(0, 127, r.hikey < 0 ? 127 : r.hikey);
        for (int k = lo; k <= hi; ++k)
            keys[(size_t) k] = plays;
        inRegion = false;
    }

    void header(const juce::String& name)
    {
        endRegion();
        if (name == "region") { region = {}; inRegion = true; }
        else if (name == "group") group = {};
        else if (name == "master") { master = {}; group = {}; }
        else if (name == "global") { global = {}; master = {}; group = {}; }
    }
    Ranges* current(const juce::String& level)
    {
        if (level == "region") return &region;
        if (level == "group") return &group;
        if (level == "master") return &master;
        if (level == "global") return &global;
        return nullptr;
    }

    juce::String expand(juce::String text)
    {
        if (!text.containsChar('$'))
            return text;
        // Longest names first, so $A does not eat the start of $AB
        // (as a std::string, once through for each name: juce::String::replace copies the whole text at each place)
        auto now = text.toStdString();
        for (auto it = defines.rbegin(); it != defines.rend(); ++it)
        {
            const auto name = it->first.toStdString(), value = it->second.toStdString();
            std::string next;
            size_t from = 0;
            for (size_t at; (at = now.find(name, from)) != std::string::npos; from = at + name.size())
            {
                next.append(now, from, at - from).append(value);
                if (next.size() > maxLine)
                {
                    tooMuch = true;
                    return {};
                }
            }
            if (from > 0)
                now = next.append(now, from, std::string::npos);
        }
        return juce::String::fromUTF8(now.data(), (int) now.size());
    }

    void file(const juce::File& f, int depth)
    {
        if (tooMuch || depth > 32 || !f.existsAsFile())
            return;
        characters += f.getSize();
        if (++files > maxFiles || f.getSize() > guard::maxText || characters > maxCharacters)
        {
            tooMuch = true;
            return;
        }
        juce::String level;
        const auto text = f.loadFileAsString();
        // Comments out
        // (byte by byte: finding the n-th character of a juce::String walks it from its start)
        const auto raw = text.toStdString();
        std::string clean;
        clean.reserve(raw.size());
        for (size_t i = 0; i < raw.size(); ++i)
        {
            if (raw.compare(i, 2, "//") == 0)
                i = std::min(raw.size(), raw.find('\n', i));
            else if (raw.compare(i, 2, "/*") == 0)
            {
                const auto end = raw.find("*/", i + 2);
                i = end == std::string::npos ? raw.size() : end + 1;
                continue;
            }
            if (i < raw.size())
                clean += raw[i];
        }
        for (auto line : juce::StringArray::fromLines(juce::String::fromUTF8(clean.data(), (int) clean.size())))
        {
            if (tooMuch)
                return;
            line = line.trim();
            if (line.startsWith("#define"))
            {
                auto rest = line.substring(7).trim();
                const auto name = rest.upToFirstOccurrenceOf(" ", false, false).trim();
                if (name.startsWith("$"))
                    defines[name] = rest.fromFirstOccurrenceOf(" ", false, false).trim();
                continue;
            }
            if (line.startsWith("#include"))
            {
                const auto path = line.fromFirstOccurrenceOf("\"", false, false).upToLastOccurrenceOf("\"", false, false);
                // Every #include counts from the folder of the file that was opened, nested ones too
                file(guard::within(root, expand(path)), depth + 1);
                continue;
            }
            line = expand(line);
            characters += line.length();
            // Headers and opcodes in the order they come; values here never hold spaces
            for (int i = 0; i < line.length();)
            {
                if (line[i] == '<')
                {
                    const int close = line.indexOfChar(i, '>');
                    if (close < 0) break;
                    level = line.substring(i + 1, close).trim().toLowerCase();
                    header(level);
                    i = close + 1;
                    continue;
                }
                if (juce::CharacterFunctions::isWhitespace(line[i])) { ++i; continue; }
                int j = i;
                while (j < line.length() && !juce::CharacterFunctions::isWhitespace(line[j]) && line[j] != '<') ++j;
                const auto token = line.substring(i, j);
                i = j;
                const int eq = token.indexOfChar('=');
                if (eq <= 0)
                    continue;
                const auto op = token.substring(0, eq).toLowerCase();
                auto value = token.substring(eq + 1);
                if (level == "control")
                {
                    // A controller's name may hold spaces: the words up to the next opcode
                    if (op.startsWith("label_cc"))
                        for (;;)
                        {
                            int k = i;
                            while (k < line.length() && juce::CharacterFunctions::isWhitespace(line[k])) ++k;
                            int e = k;
                            while (e < line.length() && !juce::CharacterFunctions::isWhitespace(line[e]) && line[e] != '<') ++e;
                            const auto word = line.substring(k, e);
                            if (word.isEmpty() || word.containsChar('='))
                                break;
                            value << " " << word;
                            i = e;
                        }
                    control(op, value);
                    continue;
                }
                const int key = parseKey(value);
                if (key < 0)
                    continue;
                if (op == "sw_lokey") swLo = key;
                else if (op == "sw_hikey") swHi = key;
                else if (op == "sw_last" || op == "sw_down" || op == "sw_up" || op == "sw_previous")
                    switches[(size_t) key] = true;
                else if (auto* r = current(level))
                    r->set(op, key);
            }
        }
    }
};

} // namespace

int parseKey(const juce::String& textIn)
{
    const auto text = textIn.trim().toLowerCase();
    if (text.isEmpty())
        return -1;
    if (text.containsOnly("0123456789"))
        return juce::jlimit(-1, 127, text.getIntValue());
    static const int semis[] = { 9, 11, 0, 2, 4, 5, 7 }; // a b c d e f g
    const auto c = text[0];
    if (c < 'a' || c > 'g')
        return -1;
    int note = semis[c - 'a'], i = 1;
    if (text[i] == '#') { ++note; ++i; }
    else if (text[i] == 'b') { --note; ++i; }
    const auto octave = text.substring(i);
    if (octave.isEmpty() || !octave.containsOnly("-0123456789"))
        return -1;
    const int key = (octave.getIntValue() + 1) * 12 + note;
    return juce::isPositiveAndBelow(key, 128) ? key : -1;
}

Controls controls(const juce::File& sfz, const Defines& defines)
{
    Scanner s;
    s.defines = defines;
    s.root = sfz.getParentDirectory();
    s.file(sfz, 0);
    return s.controls;
}

Keys scan(const juce::File& sfz, const Defines& defines)
{
    Scanner s;
    s.defines = defines;
    s.root = sfz.getParentDirectory();
    s.file(sfz, 0);
    s.endRegion();
    if (s.swLo >= 0 && s.swHi >= s.swLo)
        for (int k = s.swLo; k <= std::min(127, s.swHi); ++k)
            s.switches[(size_t) k] = true;
    for (int k = 0; k < 128; ++k)
        if (s.switches[(size_t) k])
            s.keys[(size_t) k] = keyswitch;
    return s.keys;
}

bool reasonable(const juce::File& sfz, const Defines& defines)
{
    Scanner s;
    s.defines = defines;
    s.root = sfz.getParentDirectory();
    s.file(sfz, 0);
    return !s.tooMuch;
}

} // namespace keymap
