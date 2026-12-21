// Renders the editor offscreen and writes the VST3 snapshot images.
// Usage: SpacePanShot <outDir> <ClassID> [path]   -> <ClassID>_snapshot.png and <ClassID>_snapshot_2.0x.png
// path: 0 Free, 1 Circle (default), 2 Line, to look at each shape; then earX earY (0.05..0.95) and Follow Ear (1 on, 0 off)
//        SpacePanShot --parts <tools/parts/spacepan.json> <outDir> [path [earX earY follow]]
//                     -> spacepan-parts.png and spacepan-parts.md, the numbered parts (Tests/Parts.h)
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"
#include "Parts.h"

int main (int argc, char** argv)
{
    if (argc < 3) { std::puts ("usage: SpacePanShot <outDir> <ClassID> [path] | --parts <registry.json> <outDir> [path]"); return 1; }
    juce::ScopedJuceInitialiser_GUI init;
    const bool partsMode = juce::String (argv[1]) == "--parts";
    if (partsMode && argc < 4) { std::puts ("usage: SpacePanShot --parts <registry.json> <outDir> [path]"); return 1; }
    if (partsMode) // drop the registry from the list, so the rest reads as usual: <outDir> <registry> [path [earX earY follow]]
    {
        argv[1] = argv[3];
        for (int i = 3; i + 1 < argc; ++i)
            argv[i] = argv[i + 1];
        --argc;
    }
    const juce::File registry { partsMode ? juce::File (juce::String (argv[2])) : juce::File() };
    const juce::File dir { juce::String (argv[1]) };
    const juce::String cid (argv[2]);
    dir.createDirectory();

    SpacePanProcessor proc;
    if (auto* p = proc.state.getParameter ("position")) p->setValueNotifyingHost (0.3f);
    if (argc > 3)
        if (auto* p = proc.state.getParameter ("path")) p->setValueNotifyingHost (p->convertTo0to1 ((float) std::atoi (argv[3])));
    if (argc > 6) // ... [path] [earX earY follow]: the ear somewhere else, to look at it
        for (int i = 0; i < 3; ++i)
            if (auto* p = proc.state.getParameter (i == 0 ? "earX" : i == 1 ? "earY" : "earFollow"))
                p->setValueNotifyingHost (p->convertTo0to1 ((float) std::atof (argv[4 + i])));

    const double fs = 48000.0;
    const int block = 512;
    proc.prepareToPlay (fs, block);

    // A plucked-ish mono line so the processing has run on something real
    juce::AudioBuffer<float> buf (2, block);
    juce::MidiBuffer midi;
    double t = 0;
    for (int b = 0; b < (int) (2.0 * fs) / block; ++b)
    {
        for (int i = 0; i < block; ++i, t += 1.0 / fs)
        {
            const double ph = std::fmod (t, 0.4);
            const double v = 0.3 * std::exp (-ph * 6) * (std::sin (2 * juce::MathConstants<double>::pi * 330 * t)
                                                         + 0.4 * std::sin (2 * juce::MathConstants<double>::pi * 660 * t));
            buf.setSample (0, i, (float) v);
            buf.setSample (1, i, (float) v);
        }
        proc.processBlock (buf, midi);
    }
    std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditor()); // after the audio, so the scope has a trace

    if (partsMode)
    {
        auto& editor = dynamic_cast<SpacePanEditor&> (*ed);
        const auto pathName = juce::String (proc.state.getParameter ("path")->getCurrentValueAsText());
        auto shot = ix::partmap::shoot (editor, PartMapAccess::collect (editor),
                                        "Path " + pathName + juce::String::fromUTF8 (u8"、Position 30 %、ほかは初期の設定で、試しの音（330 Hz と 660 Hz）を通したところ"));
        const int added = ix::partmap::write ({ shot }, "SpacePan", registry, dir);
        std::printf ("%d new part(s)\n", added);
        ed.reset();
        return 0;
    }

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
