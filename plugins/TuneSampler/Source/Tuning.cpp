#include "Tuning.h"
#include <cmath>

namespace tuning {
namespace {
const juce::Identifier kTree { "Tuning" }, kMode { "mode" }, kCents { "cents" }, kSteps { "steps" }, kScl { "scl" },
    kRoot { "root" }, kA4 { "a4" }, kSeventh { "seventh" }, kName { "name" };

double centsOf(double ratio) { return 1200.0 * std::log2(ratio); }
double a4Shift(double a4) { return centsOf(std::max(1.0, a4) / 440.0); }
} // namespace

juce::String noteName(int pc)
{
    static const char* names[] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
    return names[((pc % 12) + 12) % 12];
}

// ---------------------------------------------------------------- Scala

double Scl::stepCents(int step) const
{
    const int n = (int) degrees.size();
    if (n == 0)
        return 100.0 * step;
    const int periods = step >= 0 ? step / n : -((-step + n - 1) / n);
    const int rem = step - periods * n;
    return periods * degrees.back() + (rem == 0 ? 0.0 : degrees[(size_t) rem - 1]);
}

Scl parseScl(const juce::String& text)
{
    Scl s;
    int count = -1;
    bool described = false;
    for (auto line : juce::StringArray::fromLines(text))
    {
        if (line.startsWithChar('!'))
            continue;
        if (!described)
        {
            s.description = line.trim();
            described = true;
            continue;
        }
        const auto token = line.trim().upToFirstOccurrenceOf(" ", false, false).upToFirstOccurrenceOf("\t", false, false);
        if (token.isEmpty())
            continue;
        if (count < 0)
        {
            if (!token.containsOnly("0123456789"))
                return {};
            count = token.getIntValue();
            if (count > 4096)
                return {};
            continue;
        }
        if ((int) s.degrees.size() >= count)
            break;
        double cents = 0.0;
        if (token.containsChar('.'))
            cents = token.getDoubleValue();
        else
        {
            const double num = token.upToFirstOccurrenceOf("/", false, false).getDoubleValue();
            const double den = token.containsChar('/') ? token.fromFirstOccurrenceOf("/", false, false).getDoubleValue() : 1.0;
            if (num <= 0.0 || den <= 0.0)
                return {};
            cents = centsOf(num / den);
        }
        if (!(std::abs(cents) <= 120000.0))   // a hundred octaves; not a number is not either
            return {};
        s.degrees.push_back(cents);
    }
    if (count <= 0 || (int) s.degrees.size() != count)
        return {};
    return s;
}

juce::String loadScl(const juce::File& file) { return file.getSize() > 1024 * 1024 ? juce::String() : file.loadFileAsString(); }

juce::String writeScl(const juce::String& description, const std::vector<double>& degrees)
{
    juce::String t;
    t << "! " << description << "\n!\n" << description << "\n " << (int) degrees.size() << "\n!\n";
    for (double c : degrees)
        t << " " << juce::String(c, 5) << "\n";
    return t;
}

// ---------------------------------------------------------------- Settings

juce::ValueTree Settings::toTree() const
{
    juce::StringArray c;
    for (double v : cents)
        c.add(juce::String(v, 3));
    juce::ValueTree t(kTree);
    t.setProperty(kMode, (int) mode, nullptr);
    t.setProperty(kCents, c.joinIntoString(" "), nullptr);
    t.setProperty(kSteps, steps, nullptr);
    t.setProperty(kScl, scl, nullptr);
    t.setProperty(kRoot, root, nullptr);
    t.setProperty(kA4, a4, nullptr);
    t.setProperty(kSeventh, harmonicSeventh, nullptr);
    t.setProperty(kName, name, nullptr);
    return t;
}

Settings Settings::fromTree(const juce::ValueTree& t)
{
    Settings s;
    if (!t.hasType(kTree))
        return s;
    s.mode = (Mode) juce::jlimit(0, 3, (int) t.getProperty(kMode, 0));
    const auto c = juce::StringArray::fromTokens(t.getProperty(kCents).toString(), " ", "");
    for (int i = 0; i < 12 && i < c.size(); ++i)
        s.cents[(size_t) i] = juce::jlimit(-100.0, 100.0, c[i].getDoubleValue());
    s.steps = juce::jlimit(1, 96, (int) t.getProperty(kSteps, 19));
    s.scl = t.getProperty(kScl).toString();
    s.root = juce::jlimit(0, 11, (int) t.getProperty(kRoot, 0));
    s.a4 = juce::jlimit(400.0, 480.0, (double) t.getProperty(kA4, 440.0));
    s.harmonicSeventh = t.getProperty(kSeventh, false);
    s.name = t.getProperty(kName, "Equal").toString();
    if (s.name == "Just (C)")
        s.name = "Just"; // its name while it could start only from C (0.1.0)
    return s;
}

bool Settings::operator==(const Settings& o) const
{
    return mode == o.mode && cents == o.cents && steps == o.steps && scl == o.scl && root == o.root && a4 == o.a4
           && harmonicSeventh == o.harmonicSeventh && name == o.name;
}

// The scale as degrees above the root (the last is the period), for the modes that have one
static Scl scaleOf(const Settings& s)
{
    Scl out;
    switch (s.mode)
    {
        case scale:
            for (int i = 1; i <= 12; ++i)
                out.degrees.push_back(100.0 * i + s.cents[(size_t) (i % 12)] - s.cents[0]);
            break;
        case edo:
            for (int i = 1; i <= s.steps; ++i)
                out.degrees.push_back(1200.0 * i / s.steps);
            break;
        case scala:
            out = parseScl(s.scl);
            if (out.ok())
                break;
            [[fallthrough]];
        case chord:
            out.degrees.clear();
            for (int i = 1; i <= 12; ++i)
                out.degrees.push_back(100.0 * i);
            break;
    }
    return out;
}

juce::String Settings::sclText() const { return writeScl(name.isEmpty() ? juce::String("Tuning") : name, scaleOf(*this).degrees); }

double Settings::keyCents(int key) const
{
    const double shift = a4Shift(a4);
    switch (mode)
    {
        case scale: return 100.0 * key + cents[(size_t) ((key + 12 - root) % 12)] + shift;
        case edo:
        case scala: return 100.0 * rootKey() + scaleOf(*this).stepCents(key - rootKey()) + shift;
        case chord: break;
    }
    return 100.0 * key + shift;
}

double Settings::key69Frequency() const { return 440.0 * std::pow(2.0, (keyCents(69) - 6900.0) / 1200.0); }

double justInterval(int semitones, bool harmonicSeventh)
{
    static const double ratios[12][2] = { { 1, 1 }, { 16, 15 }, { 9, 8 }, { 6, 5 }, { 5, 4 }, { 4, 3 },
                                          { 45, 32 }, { 3, 2 }, { 8, 5 }, { 5, 3 }, { 9, 5 }, { 15, 8 } };
    const int octaves = semitones >= 0 ? semitones / 12 : -((-semitones + 11) / 12);
    const int pc = semitones - octaves * 12;
    const double c = pc == 10 && harmonicSeventh ? centsOf(7.0 / 4.0) : centsOf(ratios[pc][0] / ratios[pc][1]);
    return 1200.0 * octaves + c;
}

std::vector<double> octaveMarks(const Settings& s)
{
    std::vector<double> marks;
    if (s.mode == chord)
    {
        for (int i = 0; i <= 12; ++i)
            marks.push_back(justInterval(i, s.harmonicSeventh));
        return marks;
    }
    const int k0 = s.rootKey();
    for (int i = 0; i <= 96; ++i)
    {
        const double c = s.keyCents(k0 + i) - s.keyCents(k0);
        if (c > 1200.5)
            break;
        marks.push_back(c);
    }
    return marks;
}

std::vector<Settings> factory()
{
    std::vector<Settings> out;
    auto temperament = [&](const char* name, std::array<double, 12> c) {
        Settings s;
        s.name = name;
        s.cents = c;
        out.push_back(s);
    };
    temperament("Equal", {});
    temperament("Just", { 0, 11.73, 3.91, 15.64, -13.69, -1.96, -9.78, 1.96, 13.69, -15.64, 17.60, -11.73 });
    temperament("Pythagorean", { 0, 13.69, 3.91, -5.87, 7.82, -1.96, 11.73, 1.96, 15.64, 5.87, -3.91, 9.78 });
    temperament("Meantone 1/4", { 0, -23.95, -6.84, 10.26, -13.69, 3.42, -20.53, -3.42, -27.37, -10.26, 6.84, -17.11 });
    temperament("Werckmeister III", { 0, -9.78, -7.82, -5.87, -9.78, -1.96, -11.73, -3.91, -7.82, -11.73, -3.91, -7.82 });
    temperament("Kirnberger III", { 0, -9.78, -6.84, -5.87, -13.69, -1.96, -9.78, -3.42, -7.82, -10.26, -3.91, -11.73 });
    temperament("Vallotti", { 0, -5.87, -3.91, -1.96, -7.82, 1.96, -7.82, -1.96, -3.91, -5.87, 0, -9.78 });
    for (int n : { 19, 24, 31 })
    {
        Settings s;
        s.mode = edo;
        s.steps = n;
        s.name = juce::String(n) + "-EDO";
        out.push_back(s);
    }
    for (bool seventh : { false, true })
    {
        Settings s;
        s.mode = chord;
        s.harmonicSeventh = seventh;
        s.name = seventh ? "Chord (7/4)" : "Chord";
        out.push_back(s);
    }
    return out;
}

} // namespace tuning
