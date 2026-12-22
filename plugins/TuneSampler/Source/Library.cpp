#include "Library.h"
#include "AriaBank.h"

namespace {
juce::Array<juce::File> readList(const juce::var& v)
{
    juce::Array<juce::File> out;
    if (auto* a = v.getArray())
        for (const auto& s : *a)
            if (juce::File::isAbsolutePath(s.toString()))
                out.addIfNotAlreadyThere(juce::File(s.toString()));
    return out;
}

juce::var writeList(const juce::Array<juce::File>& files)
{
    juce::Array<juce::var> a;
    for (const auto& f : files)
        a.add(f.getFullPathName());
    return a;
}

int byPath(const juce::File& a, const juce::File& b)
{
    return a.getFullPathName().compareNatural(b.getFullPathName());
}

struct PathOrder { static int compareElements(const juce::File& a, const juce::File& b) { return byPath(a, b); } };
} // namespace

juce::File Library::defaultDir()
{
    const auto appData = juce::SystemStats::getEnvironmentVariable("APPDATA", {});
    const auto base = juce::File::isAbsolutePath(appData)
                          ? juce::File(appData)
                          : juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory);
    return base.getChildFile("infraeqnc").getChildFile("TuneSampler");
}

juce::File Library::cacheDir()
{
    const auto local = juce::SystemStats::getEnvironmentVariable("LOCALAPPDATA", {});
    const auto base = juce::File::isAbsolutePath(local) ? juce::File(local)
                                                        : juce::File::getSpecialLocation(juce::File::tempDirectory);
    return base.getChildFile("infraeqnc").getChildFile("TuneSampler").getChildFile("Cache");
}

void Library::load()
{
    favs.clear();
    recents.clear();
    dirs.clear();
    const auto v = juce::JSON::parse(file);
    favs = readList(v["favorites"]);
    recents = readList(v["recent"]);
    dirs = readList(v["folders"]);
    while (recents.size() > maxRecent)
        recents.removeLast();
}

void Library::save() const
{
    auto* o = new juce::DynamicObject();
    o->setProperty("favorites", writeList(favs));
    o->setProperty("recent", writeList(recents));
    o->setProperty("folders", writeList(dirs));
    file.getParentDirectory().createDirectory();
    file.replaceWithText(juce::JSON::toString(juce::var(o)));
}

void Library::setFavorite(const juce::File& f, bool on)
{
    load();
    if (on)
        favs.addIfNotAlreadyThere(f);
    else
        favs.removeFirstMatchingValue(f);
    save();
}

void Library::addRecent(const juce::File& f)
{
    load();
    recents.removeFirstMatchingValue(f);
    recents.insert(0, f);
    while (recents.size() > maxRecent)
        recents.removeLast();
    save();
}

void Library::addFolder(const juce::File& dir)
{
    load();
    dirs.addIfNotAlreadyThere(dir);
    PathOrder order;
    dirs.sort(order);
    save();
}

void Library::removeFolder(const juce::File& dir)
{
    load();
    dirs.removeFirstMatchingValue(dir);
    save();
}

juce::Array<juce::File> Library::instrumentsIn(const juce::File& dir)
{
    auto files = dir.findChildFiles(juce::File::findFiles | juce::File::ignoreHiddenFiles, true, wildcard());
    std::vector<aria::Program> listed;
    for (const auto& bank : dir.findChildFiles(juce::File::findFiles, true, "*.bank.xml"))
        for (auto& p : aria::programs(bank))
            listed.push_back(std::move(p));
    // The folder may lie inside a bank's own
    auto above = dir;
    for (int up = 0; up < 3 && above.getParentDirectory() != above; ++up)
    {
        above = above.getParentDirectory();
        for (const auto& bank : above.findChildFiles(juce::File::findFiles, false, "*.bank.xml"))
            for (auto& p : aria::programs(bank))
                listed.push_back(std::move(p));
    }
    if (!listed.empty())
    {
        juce::StringArray whole, places;   // the listed files, and the folders they lie in
        for (const auto& p : listed)
        {
            whole.add(p.sfz.getFullPathName());
            places.addIfNotAlreadyThere(p.sfz.getParentDirectory().getFullPathName() + juce::File::getSeparatorString(), true);
            titles[p.sfz.getFullPathName()] = { p.name, p.bank, true };
        }
        files.removeIf([&](const juce::File& f) {
            const auto path = f.getFullPathName();
            if (!f.hasFileExtension("sfz") || whole.contains(path, true))
                return false;
            return std::any_of(places.begin(), places.end(), [&](const juce::String& p) { return path.startsWithIgnoreCase(p); });
        });
    }
    PathOrder order;
    files.sort(order);
    return files;
}

const Library::Title& Library::title(const juce::File& f)
{
    const auto it = titles.find(f.getFullPathName());
    if (it != titles.end())
        return it->second;
    Title t;
    if (f.hasFileExtension("sfz"))
    {
        const auto p = aria::find(f);
        t = { p.name, p.bank, p.name.isNotEmpty() };
    }
    if (t.name.isEmpty())
        t = { f.getFileNameWithoutExtension(), f.getParentDirectory().getFileName() };
    return titles[f.getFullPathName()] = t;
}

juce::File Library::neighbour(const juce::File& f, int step)
{
    if (f.hasFileExtension("sfz"))
    {
        std::vector<aria::Program> all;
        aria::find(f, &all);
        for (int i = 0, n = (int) all.size(); i < n; ++i)
            if (all[(size_t) i].sfz == f)
                return all[(size_t) (((i + step) % n + n) % n)].sfz;
    }
    // Instruments step through instruments, audio files through audio files
    const bool audio = f.hasFileExtension(audioWildcard().removeCharacters("*"));
    auto files = f.getParentDirectory().findChildFiles(juce::File::findFiles | juce::File::ignoreHiddenFiles, false,
                                                       audio ? audioWildcard() : wildcard());
    if (files.isEmpty())
        return {};
    PathOrder order;
    files.sort(order);
    const int i = files.indexOf(f);
    if (i < 0)
        return files[step > 0 ? 0 : files.size() - 1];
    return files[((i + step) % files.size() + files.size()) % files.size()];
}
