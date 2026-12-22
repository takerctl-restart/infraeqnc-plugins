#pragma once

#include <juce_core/juce_core.h>
#include <map>

// The instruments one person keeps at hand: favorites, the ones used lately, and folders to look in.
// Kept per person (not in the project) as library.json in <APPDATA>/infraeqnc/TuneSampler. Every change reads
// the file again first, so two open windows of the plugin do not undo each other's changes.
class Library
{
public:
    Library() : Library(defaultDir()) {}
    explicit Library(juce::File dir) : file(dir.getChildFile("library.json")) { load(); }

    // APPDATA as the environment gives it (tests get their own); elsewhere the system's application data folder
    static juce::File defaultDir();
    // Where instruments in other formats are written as SFZ: LOCALAPPDATA as the environment gives it
    static juce::File cacheDir();
    // Instruments, for folder scans; the file chooser also takes plain audio files
    static juce::String wildcard() { return "*.sfz;*.sf2;*.sf3;*.dspreset"; }
    static juce::String audioWildcard() { return "*.wav;*.flac;*.ogg;*.aif;*.aiff"; }
    static juce::String openWildcard() { return wildcard() + ";" + audioWildcard(); }

    static constexpr int maxRecent = 30;

    void load();
    const juce::Array<juce::File>& favorites() const { return favs; }
    const juce::Array<juce::File>& recent() const { return recents; }
    const juce::Array<juce::File>& folders() const { return dirs; }
    bool isFavorite(const juce::File& f) const { return favs.contains(f); }

    void setFavorite(const juce::File& f, bool on);
    void addRecent(const juce::File& f);   // to the top; once only; the oldest drop off past maxRecent
    void addFolder(const juce::File& dir);
    void removeFolder(const juce::File& dir);

    // How an instrument is called: in the ARIA bank that lists it (with the bank's name), else after its file
    // (with its folder). Kept once it was looked up.
    struct Title { juce::String name, from; bool inBank = false; };
    const Title& title(const juce::File& f);

    // The instruments in a folder and the folders inside it, sorted by path. Beside the SFZ files an ARIA bank
    // lists lie the parts they are made of; those are left out.
    juce::Array<juce::File> instrumentsIn(const juce::File& dir);
    // The instrument before (step -1) or after (+1) this one: in its ARIA bank, else in its folder; wraps around
    static juce::File neighbour(const juce::File& f, int step);

private:
    void save() const;
    juce::File file;
    juce::Array<juce::File> favs, recents, dirs;
    std::map<juce::String, Title> titles;   // by path
};
