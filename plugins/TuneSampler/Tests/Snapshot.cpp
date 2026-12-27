// Renders the editor offscreen and writes the VST3 snapshot images.
// Usage: TuneSamplerShot <outDir> <ClassID> [instrument.sfz] [tab] [factory tuning number, or "list" for an instrument's controls in rows [root, 0 = C]]   -> <ClassID>_snapshot.png and <ClassID>_snapshot_2.0x.png
//        TuneSamplerShot <outDir> --parts <tools/parts/tunesampler.json> <SFZ with an ARIA screen> <SoundFont> <folder of instruments>
//            -> tunesampler-parts-*.png and tunesampler-parts.md (Tests/Parts.h). The folder goes into the library under
//               APPDATA, so point that somewhere else first.
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"
#include "Parts.h"

static int writeParts (const juce::File& dir, char** argv)
{
    std::vector<ix::partmap::Shot> shots;
    SamplerProcessor proc;
    proc.prepareToPlay (48000.0, 512);
    // Each picture from a window of its own, as it opens in that state
    auto take = [&] (const char* label, const char* suffix, int tab, bool list, int tuning, bool library = false)
    {
        proc.state.state.setProperty ("controlList", list, nullptr);
        proc.setTuning (tuning::factory()[(size_t) tuning]);
        std::unique_ptr<SamplerEditor> ed (dynamic_cast<SamplerEditor*> (proc.createEditor()));
        PartMapAccess::showTab (*ed, tab);
        if (library) PartMapAccess::showLibraryFolder (*ed, juce::File (juce::String (argv[6])));
        shots.push_back (ix::partmap::shoot (*ed, PartMapAccess::collect (*ed), juce::String::fromUTF8 (label), suffix));
    };
    proc.loadInstrument (juce::File (juce::String (argv[4])));
    take (u8"Instrument、作者の画面のある音源、Screen", "screen", 0, false, 0);
    take (u8"Instrument、同じ音源、List", "list", 0, true, 0);
    take (u8"Tuning、Scale", "scale", 1, false, 3);
    take (u8"Tuning、EDO", "edo", 1, false, 7);
    take (u8"Tuning、Chord", "chord", 1, false, 10);
    {
        // No factory preset is a Scala file: Meantone as one
        auto s = tuning::factory()[3];
        s.scl = s.sclText();
        s.mode = tuning::scala;
        proc.setTuning (s);
        std::unique_ptr<SamplerEditor> ed (dynamic_cast<SamplerEditor*> (proc.createEditor()));
        PartMapAccess::showTab (*ed, 1);
        shots.push_back (ix::partmap::shoot (*ed, PartMapAccess::collect (*ed), juce::String::fromUTF8 (u8"Tuning、Scala"), "scala"));
    }
    take (u8"Library、フォルダーを選んだところ", "library", 2, false, 0, true);
    proc.loadInstrument (juce::File (juce::String (argv[5])));
    take (u8"Instrument、SoundFont", "soundfont", 0, false, 0);
    std::printf ("%d new part(s)\n", ix::partmap::write (shots, "TuneSampler", juce::File (juce::String (argv[3])), dir));
    return 0;
}

int main (int argc, char** argv)
{
    if (argc < 3) { std::puts ("usage: TuneSamplerShot <outDir> <ClassID> [instrument.sfz] [tab] [tuning]"); return 1; }
    juce::ScopedJuceInitialiser_GUI init;
    const juce::File dir { juce::String (argv[1]) };
    const juce::String cid (argv[2]);
    dir.createDirectory();
    if (argc > 6 && cid == "--parts") return writeParts (dir, argv);

    SamplerProcessor proc;
    proc.prepareToPlay (48000.0, 512);
    if (argc > 3) proc.loadInstrument (juce::File (juce::String (argv[3])));
    if (argc > 4) proc.state.state.setProperty ("tab", juce::String (argv[4]).getIntValue(), nullptr);
    if (argc > 5 && juce::String (argv[5]) == "list") proc.state.state.setProperty ("controlList", true, nullptr);
    else if (argc > 5) proc.setTuning (tuning::factory()[(size_t) juce::jlimit (0, (int) tuning::factory().size() - 1, juce::String (argv[5]).getIntValue())]);
    std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditor());
    if (argc > 6) // the root, moved by the host while the window is open
        if (auto* p = proc.state.getParameter (ParamId::root)) p->setValueNotifyingHost (p->convertTo0to1 ((float) juce::String (argv[6]).getIntValue()));

    juce::PNGImageFormat png;
    auto save = [&] (float scale, const juce::String& file)
    {
        juce::FileOutputStream os (dir.getChildFile (file));
        os.setPosition (0); os.truncate();
        png.writeImageToStream (ed->createComponentSnapshot (ed->getLocalBounds(), true, scale), os);
    };
    save (1.0f, cid + "_snapshot.png");
    save (2.0f, cid + "_snapshot_2.0x.png");
    ed.reset();
    return 0;
}
