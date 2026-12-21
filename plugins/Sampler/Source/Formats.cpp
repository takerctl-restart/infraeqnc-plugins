#include "Formats.h"
#include "KeyMap.h"
#include <juce_audio_basics/juce_audio_basics.h>
#include <map>

namespace formats {
namespace {

juce::File folderFor(const juce::File& source, const juce::File& cacheDir)
{
    const auto key = juce::String::toHexString((source.getFullPathName() + "|v1").hashCode64());
    const auto safe = source.getFileNameWithoutExtension().retainCharacters(
        "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_ ").trim();
    return cacheDir.getChildFile(safe + "-" + key);
}

juce::String folderPath(const juce::File& dir) { return dir.getFullPathName().replaceCharacter('\\', '/') + "/"; }

juce::File writeSfz(const juce::File& source, const juce::File& cacheDir, const juce::String& text)
{
    const auto dir = folderFor(source, cacheDir);
    if (!dir.createDirectory())
        return {};
    const auto out = dir.getChildFile("instrument.sfz");
    return out.replaceWithText(text) ? out : juce::File();
}

// A DecentSampler volume: linear (1.0) or decibels ("-3dB"), as a gain
double gainOf(const juce::String& v)
{
    const auto t = v.trim();
    if (t.endsWithIgnoreCase("db"))
        return juce::Decibels::decibelsToGain(t.dropLastCharacters(2).getDoubleValue(), -200.0);
    return t.isEmpty() ? 1.0 : juce::jmax(0.0, t.getDoubleValue());
}

juce::String num(double v) { return juce::String(v, 4).trimCharactersAtEnd("0").trimCharactersAtEnd("."); }

} // namespace

bool isAudio(const juce::File& f) { return f.hasFileExtension("wav;flac;ogg;aif;aiff"); }
bool isDecentSampler(const juce::File& f) { return f.hasFileExtension("dspreset"); }

int keyInName(const juce::String& name, juce::String* rest)
{
    juce::StringArray tokens;
    tokens.addTokens(name, " _.()[],-", "");
    tokens.removeEmptyStrings();
    // A note name first (from the end, where it usually is), then a plain number
    for (int pass = 0; pass < 2; ++pass)
        for (int i = tokens.size(); --i >= 0;)
        {
            auto t = tokens[i].toLowerCase();
            int key = -1;
            if (pass == 0 && t.length() >= 2 && t[0] >= 'a' && t[0] <= 'g' && !t.containsOnly("abcdefg"))
            {
                if (t.length() >= 3 && t[1] == 's' && juce::CharacterFunctions::isDigit(t[2]))
                    t = t.substring(0, 1) + "#" + t.substring(2); // Cs4 = C#4
                key = keymap::parseKey(t);
            }
            else if (pass == 1 && t.containsOnly("0123456789") && t.length() <= 3)
                key = t.getIntValue() <= 127 ? t.getIntValue() : -1;
            if (key >= 0)
            {
                if (rest != nullptr)
                {
                    auto others = tokens;
                    others.remove(i);
                    // Numbers beside a note name count takes ("Pno_G4 (2)"), not a different instrument
                    if (pass == 0)
                        for (int j = others.size(); --j >= 0;)
                            if (others[j].containsOnly("0123456789"))
                                others.remove(j);
                    *rest = others.joinIntoString(" ").toLowerCase();
                }
                return key;
            }
        }
    if (rest != nullptr)
        *rest = tokens.joinIntoString(" ").toLowerCase();
    return -1;
}

juce::File audioFiles(const juce::File& audio, const juce::File& cacheDir)
{
    juce::String mine;
    const int myKey = keyInName(audio.getFileNameWithoutExtension(), &mine);
    juce::String sfz;
    sfz << "// " << audio.getFileName() << "\n<control> default_path=" << folderPath(audio.getParentDirectory()) << "\n";
    if (myKey < 0)
    {
        sfz << "<region> sample=" << audio.getFileName() << " pitch_keycenter=60\n";
        return writeSfz(audio, cacheDir, sfz);
    }
    // The files named alike, by key
    std::map<int, juce::StringArray> byKey;
    auto files = audio.getParentDirectory().findChildFiles(juce::File::findFiles | juce::File::ignoreHiddenFiles, false);
    files.sort();
    for (const auto& f : files)
    {
        if (!isAudio(f))
            continue;
        juce::String rest;
        const int key = keyInName(f.getFileNameWithoutExtension(), &rest);
        if (key >= 0 && rest == mine)
            byKey[key].add(f.getFileName());
    }
    std::vector<int> keys;
    for (auto& [k, names] : byKey)
        keys.push_back(k);
    for (size_t i = 0; i < keys.size(); ++i)
    {
        const int lo = i == 0 ? 0 : (keys[i - 1] + keys[i]) / 2 + 1;
        const int hi = i + 1 == keys.size() ? 127 : (keys[i] + keys[i + 1]) / 2;
        const auto& names = byKey[keys[i]];
        for (int n = 0; n < names.size(); ++n)
        {
            sfz << "<region> sample=" << names[n] << " lokey=" << lo << " hikey=" << hi << " pitch_keycenter=" << keys[i];
            if (names.size() > 1)
                sfz << " seq_length=" << names.size() << " seq_position=" << (n + 1);
            sfz << "\n";
        }
    }
    return writeSfz(audio, cacheDir, sfz);
}

juce::File decentSampler(const juce::File& file, const juce::File& cacheDir)
{
    const auto xml = juce::XmlDocument::parse(file);
    if (xml == nullptr || !xml->hasTagName("DecentSampler"))
        return {};
    const auto* groups = xml->getChildByName("groups");
    if (groups == nullptr)
        return {};

    juce::String sfz;
    sfz << "// " << file.getFileName() << "\n<control> default_path=" << folderPath(file.getParentDirectory()) << "\n";
    std::map<juce::String, int> tagNumbers;   // DecentSampler tags as SFZ group numbers
    auto tagNumber = [&](const juce::String& tag) {
        auto it = tagNumbers.find(tag);
        if (it == tagNumbers.end())
            it = tagNumbers.emplace(tag, 1000 + (int) tagNumbers.size()).first;
        return it->second;
    };
    int regions = 0;

    for (const auto* group : groups->getChildWithTagNameIterator("group"))
    {
        if (group->getStringAttribute("enabled", "true").equalsIgnoreCase("false"))
            continue;
        // The most specific level that sets an attribute wins (volume, pan offsets and tuning are combined below)
        int seqCount = 0;
        for (const auto* s : group->getChildWithTagNameIterator("sample"))
            seqCount = std::max(seqCount, s->getIntAttribute("seqPosition", 1));
        for (const auto* s : group->getChildWithTagNameIterator("sample"))
        {
            auto attr = [&](const char* name, const char* alt = nullptr) -> juce::String {
                for (const auto* level : { s, group, groups })
                {
                    if (alt != nullptr && level->hasAttribute(alt))
                        return level->getStringAttribute(alt);
                    if (level->hasAttribute(name))
                        return level->getStringAttribute(name);
                }
                return {};
            };
            const auto path = s->getStringAttribute("path").replaceCharacter('\\', '/');
            if (path.isEmpty() || !s->hasAttribute("rootNote"))
                continue;
            sfz << "<region> sample=" << path << " pitch_keycenter=" << s->getIntAttribute("rootNote");
            sfz << " lokey=" << s->getIntAttribute("loNote", 0) << " hikey=" << s->getIntAttribute("hiNote", 127);
            sfz << " lovel=" << s->getIntAttribute("loVel", 0) << " hivel=" << s->getIntAttribute("hiVel", 127);
            if (s->hasAttribute("start"))
                sfz << " offset=" << s->getIntAttribute("start");
            if (s->hasAttribute("end"))
                sfz << " end=" << s->getIntAttribute("end");

            const double tune = groups->getDoubleAttribute("globalTuning") + group->getDoubleAttribute("groupTuning")
                                + s->getDoubleAttribute("tuning");
            if (tune != 0.0)
                sfz << " tune=" << juce::roundToInt(tune * 100.0);
            // Volume: one setting per level, multiplied (globalVolume and groupVolume name the same ones)
            const double gain = gainOf(groups->getStringAttribute(groups->hasAttribute("globalVolume") ? "globalVolume" : "volume"))
                                * gainOf(group->getStringAttribute(group->hasAttribute("groupVolume") ? "groupVolume" : "volume"))
                                * gainOf(s->getStringAttribute("volume"));
            if (gain != 1.0)
                sfz << " volume=" << num(juce::Decibels::gainToDecibels(gain, -144.0));
            const double pan = juce::jlimit(-100.0, 100.0, attr("pan").getDoubleValue() + groups->getDoubleAttribute("globalPan")
                                                                + group->getDoubleAttribute("groupPan"));
            if (pan != 0.0)
                sfz << " pan=" << num(pan);

            if (attr("ampEnvEnabled").equalsIgnoreCase("false"))
                sfz << " loop_mode=one_shot";
            else
            {
                const auto loop = attr("loopEnabled");
                if (loop.equalsIgnoreCase("true"))
                {
                    sfz << " loop_mode=loop_continuous";
                    if (s->hasAttribute("loopStart"))
                        sfz << " loop_start=" << s->getIntAttribute("loopStart");
                    if (s->hasAttribute("loopEnd"))
                        sfz << " loop_end=" << s->getIntAttribute("loopEnd");
                }
                else if (loop.equalsIgnoreCase("false"))
                    sfz << " loop_mode=no_loop";
                const std::pair<const char*, const char*> env[] = {
                    { "attack", "ampEnvAttack" }, { "decay", "ampEnvDecay" }, { "release", "ampEnvRelease" } };
                for (auto [name, alt] : env)
                    if (const auto v = attr(name, alt); v.isNotEmpty())
                        sfz << " ampeg_" << name << "=" << num(v.getDoubleValue());
                if (const auto v = attr("sustain", "ampEnvSustain"); v.isNotEmpty())
                    sfz << " ampeg_sustain=" << num(100.0 * v.getDoubleValue());
                if (const auto v = attr("ampEnvHold"); v.isNotEmpty())
                    sfz << " ampeg_hold=" << num(v.getDoubleValue());
                if (const auto v = attr("ampEnvDelay"); v.isNotEmpty())
                    sfz << " ampeg_delay=" << num(v.getDoubleValue());
            }
            if (const auto v = attr("pitchKeyTrack"); v.isNotEmpty())
                sfz << " pitch_keytrack=" << num(100.0 * v.getDoubleValue());
            if (const auto v = attr("ampVelTrack"); v.isNotEmpty())
                sfz << " amp_veltrack=" << num(100.0 * v.getDoubleValue()) << " amp_velcurve_0=0 amp_velcurve_127=1"; // linear

            const auto trigger = attr("trigger").toLowerCase();
            if (trigger == "release" || trigger == "first" || trigger == "legato")
                sfz << " trigger=" << trigger;
            const auto seq = attr("seqMode").toLowerCase();
            const int position = juce::jmax(1, attr("seqPosition").getIntValue());
            const int length = juce::jmax(1, attr("seqLength").getIntValue() > 0 ? attr("seqLength").getIntValue() : seqCount);
            if (seq == "round_robin" && length > 1)
                sfz << " seq_length=" << length << " seq_position=" << position;
            else if ((seq == "random" || seq == "true_random") && length > 1)
                sfz << " lorand=" << num((position - 1) / (double) length) << " hirand=" << num(position / (double) length);

            // CC ranges: loCCn/hiCCn hold the zone, onLoCCn/onHiCCn trigger it
            for (int i = 0; i < s->getNumAttributes(); ++i)
            {
                const auto name = s->getAttributeName(i);
                for (auto [prefix, opcode] : { std::pair { "loCC", "locc" }, std::pair { "hiCC", "hicc" },
                                               std::pair { "onLoCC", "on_locc" }, std::pair { "onHiCC", "on_hicc" } })
                    if (name.startsWith(prefix) && name.substring((int) strlen(prefix)).containsOnly("0123456789"))
                        sfz << " " << opcode << name.substring((int) strlen(prefix)) << "=" << s->getAttributeValue(i);
            }
            // Tags: the first one is the region's group; the first silencing tag stops it
            const auto tags = juce::StringArray::fromTokens(attr("tags"), ",", "");
            const auto silencedBy = juce::StringArray::fromTokens(attr("silencedByTags"), ",", "");
            if (!tags.isEmpty() && tags[0].trim().isNotEmpty())
                sfz << " group=" << tagNumber(tags[0].trim());
            if (!silencedBy.isEmpty() && silencedBy[0].trim().isNotEmpty())
                sfz << " off_by=" << tagNumber(silencedBy[0].trim())
                    << " off_mode=" << (attr("silencingMode").equalsIgnoreCase("normal") ? "normal" : "fast");
            sfz << "\n";
            ++regions;
        }
    }
    return regions > 0 ? writeSfz(file, cacheDir, sfz) : juce::File();
}

} // namespace formats
