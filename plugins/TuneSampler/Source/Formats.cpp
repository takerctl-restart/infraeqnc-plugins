#include "Formats.h"
#include "KeyMap.h"
#include "Guard.h"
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
        return juce::Decibels::decibelsToGain(guard::number(t.dropLastCharacters(2)), -200.0);
    return t.isEmpty() ? 1.0 : juce::jmax(0.0, guard::number(t));
}

juce::String num(double v) { return juce::String(juce::jlimit(-1.0e6, 1.0e6, guard::finite(v)), 4).trimCharactersAtEnd("0").trimCharactersAtEnd("."); }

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
    sfz << "// " << guard::oneLine(audio.getFileName()) << "\n<control> default_path=" << folderPath(audio.getParentDirectory()) << "\n";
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

juce::File decentSampler(const juce::File& file, const juce::File& cacheDir, std::unique_ptr<instui::Model>* modelOut)
{
    const auto xml = guard::xml(file);
    if (xml == nullptr || !xml->hasTagName("DecentSampler"))
        return {};
    const auto* groups = xml->getChildByName("groups");
    if (groups == nullptr)
        return {};

    // The screen first: the settings its controls move are written below as controllers, starting where they start
    auto model = instui::fromDecentSampler(*xml, file.getParentDirectory());
    static const std::vector<instui::Target> none;
    const auto& targets = model != nullptr ? model->targets : none;

    juce::String sfz;
    sfz << "// " << guard::oneLine(file.getFileName()) << "\n<control> default_path=" << folderPath(file.getParentDirectory());
    for (size_t t = 0; t < targets.size(); ++t)
        sfz << " set_hdcc" << targets[t].cc << "=" << num(model->ccValue((int) t));
    sfz << "\n";
    std::map<juce::String, int> tagNumbers;   // DecentSampler tags as SFZ group numbers
    auto tagNumber = [&](const juce::String& tag) {
        auto it = tagNumbers.find(tag);
        if (it == tagNumbers.end())
            it = tagNumbers.emplace(tag, 1000 + (int) tagNumbers.size()).first;
        return it->second;
    };
    int regions = 0;

    int groupIndex = -1;
    for (const auto* group : groups->getChildWithTagNameIterator("group"))
    {
        ++groupIndex;
        auto boundHere = [&](const instui::Target& t) {
            return t.scope == instui::Target::inInstrument || (t.scope == instui::Target::inGroup && t.group == groupIndex);
        };
        auto bound = [&](const char* parameter, instui::Target::Scope scope) {
            for (const auto& t : targets)
                if (t.parameter == parameter && t.scope == scope && (scope != instui::Target::inGroup || t.group == groupIndex))
                    return true;
            return false;
        };
        if (group->getStringAttribute("enabled", "true").equalsIgnoreCase("false") && !bound("ENABLED", instui::Target::inGroup))
            continue;
        // The group's first filter, as sfizz's filter on each of its regions
        juce::String filter;
        int filterIndex = -1;
        if (const auto* fxs = group->getChildByName("effects"))
        {
            int index = 0;
            for (const auto* e : fxs->getChildWithTagNameIterator("effect"))
            {
                const auto type = e->getStringAttribute("type").toLowerCase();
                const char* sfzType = type == "lowpass" || type == "lowpass_4pl" ? "lpf_4p" : type == "lowpass_1pl" ? "lpf_1p"
                                    : type == "highpass" ? "hpf_2p" : type == "bandpass" ? "bpf_2p" : nullptr;
                if (sfzType != nullptr && filterIndex < 0)
                {
                    filterIndex = index;
                    const double q = e->getDoubleAttribute("resonance", e->getDoubleAttribute("q", 0.7));
                    filter << " fil_type=" << sfzType << " cutoff=" << num(e->getDoubleAttribute("frequency", 22000.0))
                           << " resonance=" << num(std::max(0.0, juce::Decibels::gainToDecibels(q / 0.7)));
                }
                ++index;
            }
        }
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
            const auto path = guard::oneLine(s->getStringAttribute("path")).replaceCharacter('\\', '/');
            const auto root = attr("rootNote");
            if (path.isEmpty() || guard::elsewhere(path) || root.isEmpty())
                continue;
            const auto tags = juce::StringArray::fromTokens(attr("tags"), ",", "");
            std::vector<const instui::Target*> mine;   // the controllers that move this region's settings
            for (const auto& t : targets)
                if (boundHere(t) || (t.scope == instui::Target::inTag && tags.contains(t.tag)))
                    mine.push_back(&t);
            sfz << "<region> sample=" << path << " pitch_keycenter=" << root.getIntValue();
            auto whole = [&](const char* name, int fallback) { const auto v = attr(name); return v.isEmpty() ? fallback : v.getIntValue(); };
            sfz << " lokey=" << whole("loNote", 0) << " hikey=" << whole("hiNote", 127);
            sfz << " lovel=" << whole("loVel", 0) << " hivel=" << whole("hiVel", 127);
            if (s->hasAttribute("start"))
                sfz << " offset=" << s->getIntAttribute("start");
            if (s->hasAttribute("end"))
                sfz << " end=" << s->getIntAttribute("end");

            // A level's setting that a control moves is left out here: the controller carries it instead,
            // from the bottom of its range (-90 dB, hard left, 36 semitones down)
            const bool globalTune = bound("GLOBAL_TUNING", instui::Target::inInstrument), groupTune = bound("GROUP_TUNING", instui::Target::inGroup);
            const bool globalVol = bound("AMP_VOLUME", instui::Target::inInstrument), groupVol = bound("AMP_VOLUME", instui::Target::inGroup);
            const bool globalPan = bound("PAN", instui::Target::inInstrument), groupPan = bound("PAN", instui::Target::inGroup);
            double volumeShift = 0.0, panShift = 0.0, tuneShift = 0.0;
            for (const auto* t : mine)
            {
                if (t->parameter.endsWith("_VOLUME")) volumeShift -= 90.0;
                else if (t->parameter == "PAN") panShift -= 100.0;
                else if (t->parameter.endsWith("_TUNING")) tuneShift -= 3600.0;
            }
            const double tune = (globalTune ? 0.0 : groups->getDoubleAttribute("globalTuning"))
                                + (groupTune ? 0.0 : group->getDoubleAttribute("groupTuning")) + s->getDoubleAttribute("tuning");
            if (tune != 0.0 || tuneShift != 0.0)
                sfz << " tune=" << juce::roundToInt(juce::jlimit(-1.0e6, 1.0e6, guard::finite(tune * 100.0 + tuneShift)));
            // Volume: one setting per level, multiplied (globalVolume and groupVolume name the same ones)
            const double gain = (globalVol ? 1.0 : gainOf(groups->getStringAttribute(groups->hasAttribute("globalVolume") ? "globalVolume" : "volume")))
                                * (groupVol ? 1.0 : gainOf(group->getStringAttribute(group->hasAttribute("groupVolume") ? "groupVolume" : "volume")))
                                * gainOf(s->getStringAttribute("volume"));
            if (gain != 1.0 || volumeShift != 0.0)
                sfz << " volume=" << num(juce::Decibels::gainToDecibels(guard::finite(gain), -144.0) + volumeShift);
            const double pan = juce::jlimit(-100.0, 100.0, attr("pan").getDoubleValue() + (globalPan ? 0.0 : groups->getDoubleAttribute("globalPan"))
                                                                + (groupPan ? 0.0 : group->getDoubleAttribute("groupPan")));
            if (pan != 0.0 || panShift != 0.0)
                sfz << " pan=" << num(pan + panShift);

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
                        sfz << " " << opcode << name.substring((int) strlen(prefix)) << "=" << s->getAttributeValue(i).getIntValue();
            }
            // Tags: the first one is the region's group; the first silencing tag stops it
            const auto silencedBy = juce::StringArray::fromTokens(attr("silencedByTags"), ",", "");
            if (!tags.isEmpty() && tags[0].trim().isNotEmpty())
                sfz << " group=" << tagNumber(tags[0].trim());
            if (!silencedBy.isEmpty() && silencedBy[0].trim().isNotEmpty())
                sfz << " off_by=" << tagNumber(silencedBy[0].trim())
                    << " off_mode=" << (attr("silencingMode").equalsIgnoreCase("normal") ? "normal" : "fast");
            sfz << filter;
            // What the controls move; these come last, so they replace a setting written above
            for (const auto* t : mine)
            {
                const auto cc = juce::String(t->cc);
                const auto& p = t->parameter;
                if (p.endsWith("_VOLUME")) sfz << " volume_oncc" << cc << "=114";
                else if (p == "PAN") sfz << " pan_oncc" << cc << "=200";
                else if (p.endsWith("_TUNING")) sfz << " pitch_oncc" << cc << "=7200";
                else if (p == "ENV_SUSTAIN") sfz << " ampeg_sustain=0 ampeg_sustain_oncc" << cc << "=100";
                else if (p == "AMP_VEL_TRACK") sfz << " amp_veltrack=0 amp_veltrack_oncc" << cc << "=100";
                else if (p.startsWith("ENV_"))
                {
                    const auto stage = p.substring(4).toLowerCase();
                    sfz << " ampeg_" << stage << "=0 ampeg_" << stage << "_oncc" << cc << "="
                        << (stage == "decay" || stage == "release" ? "25" : "10");
                }
                else if (p.endsWith("ENABLED")) sfz << " locc" << cc << "=64 hicc" << cc << "=127";
                else if (p == "FX_FILTER_FREQUENCY" && filterIndex >= 0 && t->effect == filterIndex)
                    sfz << " cutoff=20 cutoff_oncc" << cc << "=12000";
            }
            sfz << "\n";
            ++regions;
        }
    }
    if (modelOut != nullptr)
        *modelOut = std::move(model);
    return regions > 0 ? writeSfz(file, cacheDir, sfz) : juce::File();
}

} // namespace formats
