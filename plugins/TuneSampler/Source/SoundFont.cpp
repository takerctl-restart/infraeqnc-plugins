#include "SoundFont.h"
#include "Guard.h"
#include <array>
#include <bitset>
#include <cmath>

namespace sf2 {
namespace {

using juce::int64;
using juce::uint16;
using juce::uint32;

uint16 u16(const char* p) { return (uint16) ((juce::uint8) p[0] | ((juce::uint8) p[1] << 8)); }
uint32 u32(const char* p) { return (uint32) u16(p) | ((uint32) u16(p + 2) << 16); }

// SoundFont names are 20 bytes, often Latin-1, sometimes UTF-8
juce::String name20(const char* p)
{
    size_t len = 0;
    while (len < 20 && p[len] != 0)
        ++len;
    if (juce::CharPointer_UTF8::isValidString(p, (int) len))
        return juce::String(juce::CharPointer_UTF8(p), len).trim();
    juce::String s;
    for (size_t i = 0; i < len; ++i)
        s += (juce::juce_wchar) (juce::uint8) p[i];
    return s.trim();
}

struct Gen { uint16 oper = 0, amount = 0; };
struct PresetHeader { juce::String name; int program = 0, bank = 0, bag = 0; };
struct Sample { uint32 start = 0, end = 0, loopStart = 0, loopEnd = 0, rate = 0; int pitch = 60, correction = 0; uint16 type = 0; };

// The generators used here (SoundFont 2.04, section 8.1.2)
enum : int {
    startOffset = 0, endOffset = 1, loopStartOffset = 2, loopEndOffset = 3, startCoarse = 4, filterFc = 8, filterQ = 9,
    endCoarse = 12, pan = 17, delayVol = 33, attackVol = 34, holdVol = 35, decayVol = 36, sustainVol = 37, releaseVol = 38,
    instrument = 41, keyRange = 43, velRange = 44, loopStartCoarse = 45, attenuation = 48, loopEndCoarse = 50,
    coarseTune = 51, fineTune = 52, sampleId = 53, sampleModes = 54, scaleTuning = 56, exclusiveClass = 57, rootKey = 58,
    numGens = 61
};

struct Zone
{
    std::array<int, numGens> v {};
    std::bitset<numGens> set;
    int value(int g) const { return v[(size_t) g]; }
};

struct SoundFontFile
{
    std::vector<PresetHeader> phdr;
    std::vector<int> pbag, ibag, instBag;
    std::vector<Gen> pgen, igen;
    std::vector<Sample> shdr;
    int64 smplOffset = -1, smplSize = 0;

    bool read(const juce::File& f)
    {
        juce::FileInputStream in(f);
        if (!in.openedOk())
            return false;
        char head[12];
        if (in.read(head, 12) != 12 || memcmp(head, "RIFF", 4) != 0 || memcmp(head + 8, "sfbk", 4) != 0)
            return false;
        const int64 riffEnd = std::min<int64>(8 + (int64) u32(head + 4), in.getTotalLength());
        while (in.getPosition() + 8 <= riffEnd)
        {
            char ch[8];
            if (in.read(ch, 8) != 8)
                return false;
            const int64 size = u32(ch + 4), next = in.getPosition() + size + (size & 1);
            if (memcmp(ch, "LIST", 4) == 0 && size >= 4)
            {
                char type[4];
                if (in.read(type, 4) != 4)
                    return false;
                const int64 listEnd = std::min(in.getPosition() - 4 + size, riffEnd);
                while (in.getPosition() + 8 <= listEnd)
                {
                    char sub[8];
                    if (in.read(sub, 8) != 8)
                        break;
                    const int64 subSize = u32(sub + 4), subNext = in.getPosition() + subSize + (subSize & 1);
                    if (memcmp(type, "sdta", 4) == 0 && memcmp(sub, "smpl", 4) == 0)
                    {
                        smplOffset = in.getPosition();
                        smplSize = std::min(subSize, listEnd - smplOffset);
                    }
                    else if (memcmp(type, "pdta", 4) == 0 && subSize < (64 << 20))
                    {
                        juce::MemoryBlock data;
                        if (in.readIntoMemoryBlock(data, (juce::int64) subSize) != (size_t) subSize)
                            return false;
                        readPdta(juce::String(sub, 4), static_cast<const char*>(data.getData()), (size_t) subSize);
                    }
                    in.setPosition(subNext);
                }
            }
            in.setPosition(next);
        }
        // A SoundFont ends each list with a terminal record; the lists must point inside each other
        if (phdr.size() < 2 || pbag.size() < 2 || ibag.size() < 2 || instBag.size() < 2 || shdr.empty() || smplOffset < 0)
            return false;
        return true;
    }

    void readPdta(const juce::String& id, const char* p, size_t size)
    {
        auto each = [&](size_t recordSize, auto fn) {
            for (size_t at = 0; at + recordSize <= size; at += recordSize)
                fn(p + at);
        };
        if (id == "phdr")
            each(38, [&](const char* r) { phdr.push_back({ name20(r), u16(r + 20), u16(r + 22), u16(r + 24) }); });
        else if (id == "pbag")
            each(4, [&](const char* r) { pbag.push_back(u16(r)); });
        else if (id == "pgen")
            each(4, [&](const char* r) { pgen.push_back({ u16(r), u16(r + 2) }); });
        else if (id == "inst")
            each(22, [&](const char* r) { instBag.push_back(u16(r + 20)); });
        else if (id == "ibag")
            each(4, [&](const char* r) { ibag.push_back(u16(r)); });
        else if (id == "igen")
            each(4, [&](const char* r) { igen.push_back({ u16(r), u16(r + 2) }); });
        else if (id == "shdr")
            each(46, [&](const char* r) {
                Sample s;
                s.start = u32(r + 20); s.end = u32(r + 24); s.loopStart = u32(r + 28); s.loopEnd = u32(r + 32);
                s.rate = u32(r + 36); s.pitch = (juce::uint8) r[40]; s.correction = (signed char) r[41]; s.type = u16(r + 44);
                shdr.push_back(s);
            });
    }

    // The zones of bags [first, last): the global zone (if there is one) and the others.
    // A zone ends at its terminal generator (instrument for presets, sampleID for instruments).
    void zones(const std::vector<int>& bags, const std::vector<Gen>& gens, int first, int last, int terminal,
               Zone& global, std::vector<Zone>& out) const
    {
        for (int b = first; b < last && b + 1 < (int) bags.size(); ++b)
        {
            Zone z;
            bool ended = false;
            for (int g = bags[(size_t) b]; g < bags[(size_t) b + 1] && g < (int) gens.size(); ++g)
            {
                const auto& gen = gens[(size_t) g];
                if (gen.oper >= numGens)
                    continue;
                z.v[gen.oper] = gen.oper == keyRange || gen.oper == velRange || gen.oper == instrument || gen.oper == sampleId
                                    ? (int) gen.amount : (int) (juce::int16) gen.amount;
                z.set.set(gen.oper);
                if (gen.oper == terminal)
                {
                    ended = true;
                    break;
                }
            }
            if (ended)
                out.push_back(z);
            else if (b == first)
                global = z;
        }
    }
};

Zone defaults()
{
    Zone d;
    d.v[filterFc] = 13500;
    for (int g : { delayVol, attackVol, holdVol, decayVol, releaseVol })
        d.v[(size_t) g] = -12000;
    d.v[scaleTuning] = 100;
    d.v[rootKey] = -1;
    d.v[keyRange] = d.v[velRange] = 127 << 8;
    return d;
}

// Generators a preset may not change (sample offsets, loop mode, exclusive class, root key) or that it
// handles apart (ranges, the instrument itself)
bool presetAdds(int g)
{
    switch (g)
    {
        case startOffset: case endOffset: case loopStartOffset: case loopEndOffset: case startCoarse: case endCoarse:
        case loopStartCoarse: case loopEndCoarse: case sampleModes: case exclusiveClass: case rootKey: case 46: case 47:
        case instrument: case sampleId: case keyRange: case velRange:
            return false;
        default:
            return true;
    }
}

juce::String seconds(int timecents) { return timecents <= -12000 ? juce::String("0") : juce::String(std::pow(2.0, timecents / 1200.0), 4); }

bool writeWav(const juce::File& out, const void* pcm16, size_t bytes, uint32 rate)
{
    juce::TemporaryFile whole(out);   // takes its place only once it is written to the end
    {
        juce::FileOutputStream s(whole.getFile());
        if (!s.openedOk())
            return false;
        auto u32le = [&](uint32 x) { s.writeInt((int) x); };
        auto u16le = [&](uint16 x) { s.writeShort((short) x); };
        s.write("RIFF", 4); u32le((uint32) (36 + bytes)); s.write("WAVE", 4);
        s.write("fmt ", 4); u32le(16); u16le(1); u16le(1); u32le(rate); u32le(rate * 2); u16le(2); u16le(16);
        s.write("data", 4); u32le((uint32) bytes);
        s.write(pcm16, bytes);
        s.flush();
        if (s.getStatus().failed())
            return false;
    }
    return whole.overwriteTargetFileWithTemporary();
}

} // namespace

std::vector<Preset> presets(const juce::File& f)
{
    SoundFontFile sf;
    std::vector<Preset> out;
    if (!sf.read(f))
        return out;
    for (size_t i = 0; i + 1 < sf.phdr.size(); ++i) // the last header is the terminal one
        out.push_back({ sf.phdr[i].name, sf.phdr[i].bank, sf.phdr[i].program });
    std::stable_sort(out.begin(), out.end(), [](const Preset& a, const Preset& b) {
        return a.bank != b.bank ? a.bank < b.bank : a.program < b.program;
    });
    return out;
}

juce::File toSfz(const juce::File& f, int bank, int program, const juce::File& cacheDir)
{
    SoundFontFile sf;
    if (!sf.read(f))
        return {};
    int index = -1;
    for (size_t i = 0; i + 1 < sf.phdr.size() && index < 0; ++i)
        if (sf.phdr[i].bank == bank && sf.phdr[i].program == program)
            index = (int) i;
    if (index < 0)
        return {};

    // One folder per SoundFont file as it is now (path, size, time); a changed file gets a new folder
    const auto key = juce::String::toHexString((f.getFullPathName() + "|" + juce::String(f.getSize()) + "|"
                                                + juce::String(f.getLastModificationTime().toMilliseconds()) + "|v1").hashCode64());
    const auto dir = cacheDir.getChildFile(f.getFileNameWithoutExtension().retainCharacters(
                                               "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_ ").trim() + "-" + key);
    const auto sampleDir = dir.getChildFile("samples");
    if (!sampleDir.createDirectory())
        return {};
    juce::FileInputStream in(f);
    if (!in.openedOk())
        return {};

    // The parts of a SoundFont may lie over each other, but samples that come to much more than the file holds are
    // not an instrument's: they would fill the disk
    int64 written = 0;
    const int64 mostWritten = 2 * sf.smplSize + (64 << 20);
    // The file a sample is written to (once)
    auto sampleFile = [&](int id) -> juce::String {
        const auto& s = sf.shdr[(size_t) id];
        const bool ogg = (s.type & 0x10) != 0;
        const auto name = juce::String(id) + (ogg ? ".ogg" : ".wav");
        const auto file = sampleDir.getChildFile(name);
        if (file.existsAsFile() && file.getSize() > 0)
            return "samples/" + name;
        const int64 from = ogg ? (int64) s.start : (int64) s.start * 2, to = ogg ? (int64) s.end : (int64) s.end * 2;
        if (to <= from || to > sf.smplSize || to - from > 0x7fffffff || written + to - from > mostWritten)
            return {};
        written += to - from;
        juce::MemoryBlock data;
        in.setPosition(sf.smplOffset + from);
        if (in.readIntoMemoryBlock(data, (juce::int64) (to - from)) != (size_t) (to - from))
            return {};
        const bool ok = ogg ? file.replaceWithData(data.getData(), data.getSize())
                            : writeWav(file, data.getData(), data.getSize(), s.rate > 0 ? s.rate : 44100);
        return ok ? "samples/" + name : juce::String();
    };

    const auto& ph = sf.phdr[(size_t) index];
    juce::String sfz;
    sfz << "// " << guard::oneLine(ph.name) << " (bank " << bank << ", program " << program << ") from " << f.getFileName() << "\n";

    Zone pGlobal;
    std::vector<Zone> pZones;
    sf.zones(sf.pbag, sf.pgen, ph.bag, sf.phdr[(size_t) index + 1].bag, instrument, pGlobal, pZones);
    int regions = 0;
    constexpr int maxRegions = 100000;
    for (const auto& pz : pZones)
    {
        if (regions >= maxRegions)
            break;
        const int inst = pz.value(instrument);
        if (inst + 1 >= (int) sf.instBag.size())
            continue;
        auto presetValue = [&](int g) { return pz.set[(size_t) g] ? pz.value(g) : pGlobal.set[(size_t) g] ? pGlobal.value(g) : 0; };
        const int pKeys = pz.set[keyRange] ? pz.value(keyRange) : pGlobal.set[keyRange] ? pGlobal.value(keyRange) : 127 << 8;
        const int pVels = pz.set[velRange] ? pz.value(velRange) : pGlobal.set[velRange] ? pGlobal.value(velRange) : 127 << 8;

        Zone iGlobal;
        std::vector<Zone> iZones;
        sf.zones(sf.ibag, sf.igen, sf.instBag[(size_t) inst], sf.instBag[(size_t) inst + 1], sampleId, iGlobal, iZones);
        for (const auto& iz : iZones)
        {
            if (regions >= maxRegions)
                break;
            // The instrument's values: its zone, else its global zone, else the default; the preset's are added
            Zone z = defaults();
            for (int g = 0; g < numGens; ++g)
            {
                if (iz.set[(size_t) g])
                    z.v[(size_t) g] = iz.value(g);
                else if (iGlobal.set[(size_t) g])
                    z.v[(size_t) g] = iGlobal.value(g);
                if (presetAdds(g))
                    z.v[(size_t) g] += presetValue(g);
            }
            const int id = iz.value(sampleId);
            if (id >= (int) sf.shdr.size() || (sf.shdr[(size_t) id].type & 0x8000) != 0) // ROM samples are not in the file
                continue;
            const auto& s = sf.shdr[(size_t) id];
            const int lokey = std::max(z.value(keyRange) & 0xff, pKeys & 0xff), hikey = std::min(z.value(keyRange) >> 8, pKeys >> 8);
            const int lovel = std::max(z.value(velRange) & 0xff, pVels & 0xff), hivel = std::min(z.value(velRange) >> 8, pVels >> 8);
            if (lokey > hikey || lovel > hivel)
                continue;
            const auto sample = sampleFile(id);
            if (sample.isEmpty())
                continue;

            const bool ogg = (s.type & 0x10) != 0;
            const int64 frames = ogg ? 0 : (int64) s.end - s.start;
            const int start = z.value(startOffset) + 32768 * z.value(startCoarse);
            const int end = z.value(endOffset) + 32768 * z.value(endCoarse);
            // SF2 loop points count from the start of all sample data; SF3's from the start of the sample
            const int64 base = ogg ? 0 : (int64) s.start;
            const int64 loopStart = (int64) s.loopStart - base + z.value(loopStartOffset) + 32768 * z.value(loopStartCoarse);
            const int64 loopEnd = (int64) s.loopEnd - base + z.value(loopEndOffset) + 32768 * z.value(loopEndCoarse);
            const int root = z.value(rootKey) >= 0 ? z.value(rootKey) : (s.pitch <= 127 ? s.pitch : 60);
            const int mode = z.value(sampleModes) & 3;
            const bool loops = (mode == 1 || mode == 3) && loopEnd > loopStart && loopStart >= 0;

            sfz << "<region> sample=" << sample << " lokey=" << lokey << " hikey=" << hikey << " lovel=" << lovel
                << " hivel=" << hivel << " pitch_keycenter=" << root;
            if (start > 0)
                sfz << " offset=" << start;
            if (end != 0 && !ogg)
                sfz << " end=" << (frames + end - 1);
            sfz << " loop_mode=" << (loops ? (mode == 1 ? "loop_continuous" : "loop_sustain") : "no_loop");
            if (loops)
                sfz << " loop_start=" << loopStart << " loop_end=" << (loopEnd - 1);
            if (z.value(coarseTune) != 0)
                sfz << " transpose=" << z.value(coarseTune);
            if (z.value(fineTune) + s.correction != 0)
                sfz << " tune=" << (z.value(fineTune) + s.correction);
            if (z.value(scaleTuning) != 100)
                sfz << " pitch_keytrack=" << z.value(scaleTuning);
            // Attenuation in centibels, scaled by 0.4 as most players do (SoundFonts are made by ear on them)
            if (z.value(attenuation) > 0)
                sfz << " volume=" << juce::String(-0.04 * z.value(attenuation), 2);
            if (z.value(pan) != 0)
                sfz << " pan=" << juce::String(juce::jlimit(-500, 500, z.value(pan)) / 5.0, 1);
            sfz << " ampeg_delay=" << seconds(z.value(delayVol)) << " ampeg_attack=" << seconds(z.value(attackVol))
                << " ampeg_hold=" << seconds(z.value(holdVol)) << " ampeg_decay=" << seconds(z.value(decayVol))
                << " ampeg_sustain=" << juce::String(100.0 * std::pow(10.0, -juce::jlimit(0, 1440, z.value(sustainVol)) / 200.0), 2)
                << " ampeg_release=" << seconds(z.value(releaseVol));
            if (z.value(filterFc) < 13500)
                sfz << " fil_type=lpf_2p cutoff=" << juce::String(8.176 * std::pow(2.0, z.value(filterFc) / 1200.0), 1)
                    << " resonance=" << juce::String(juce::jlimit(0, 960, z.value(filterQ)) / 10.0, 1);
            if (z.value(exclusiveClass) > 0)
                sfz << " group=" << z.value(exclusiveClass) << " off_by=" << z.value(exclusiveClass);
            sfz << "\n";
            ++regions;
        }
    }
    if (regions == 0)
        return {};
    const auto out = dir.getChildFile("bank" + juce::String(bank) + "-program" + juce::String(program) + ".sfz");
    return out.replaceWithText(sfz) ? out : juce::File();
}

} // namespace sf2
