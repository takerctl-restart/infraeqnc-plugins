#pragma once

#include <juce_core/juce_core.h>

// The instruments one person keeps at hand: favorites, the ones used lately, and folders to look in.
// Kept per person (not in the project) as library.json in <APPDATA>/infraeqnc/Sampler. Every change reads
// the file again first, so two open windows of the plugin do not undo each other's changes.
class Library
{
public:
    Library() : Library(defaultDir()) {}
    explicit Library(juce::File dir) : file(dir.getChildFile("library.json")) { load(); }

    // APPDATA as the environment gives it (tests get their own); elsewhere the system's application data folder
    static juce::File defaultDir();
    // Where SoundFont presets are written as SFZ: LOCALAPPDATA as the environment gives it, like defaultDir
    static juce::File cacheDir();
    // The files this sampler can open, for file choosers and folder scans
    static juce::String wildcard() { return "*.sfz;*.sf2;*.sf3"; }
    static bool canOpen(const juce::File& f) { return f.hasFileExtension("sfz;sf2;sf3"); }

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

    // The instruments in a folder and the folders inside it, sorted by path
    static juce::Array<juce::File> instrumentsIn(const juce::File& dir);
    // The instrument before (step -1) or after (+1) this one in its own folder; wraps around
    static juce::File neighbour(const juce::File& f, int step);

private:
    void save() const;
    juce::File file;
    juce::Array<juce::File> favs, recents, dirs;
};
