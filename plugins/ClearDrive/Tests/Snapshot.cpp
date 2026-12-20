// Renders the editor offscreen and writes the VST3 snapshot images.
// Usage: ClearDriveShot <outDir> <ClassID>   -> <ClassID>_snapshot.png and <ClassID>_snapshot_2.0x.png
//        ClearDriveShot --parts <tools/parts/cleardrive.json> <outDir>
//                       -> cleardrive-parts.png and cleardrive-parts.md, the numbered parts (Tests/Parts.h)
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"
#include "Parts.h"

int main (int argc, char** argv)
{
    if (argc < 3) { std::puts ("usage: ClearDriveShot <outDir> <ClassID> | --parts <registry.json> <outDir>"); return 1; }
    juce::ScopedJuceInitialiser_GUI init;
    const bool partsMode = juce::String (argv[1]) == "--parts";
    if (partsMode && argc < 4) { std::puts ("usage: ClearDriveShot --parts <registry.json> <outDir>"); return 1; }
    const juce::File dir { juce::String (argv[partsMode ? 3 : 1]) };
    const juce::String cid (argv[2]);
    dir.createDirectory();

    ClearDriveProcessor proc;
    if (partsMode) // the cabinet line shows only while Cab is on
        if (auto* p = proc.state.getParameter (ParamId::cab)) p->setValueNotifyingHost (1.0f);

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
        auto& editor = dynamic_cast<ClearDriveEditor&> (*ed);
        const int added = ix::partmap::write (editor, PartMapAccess::collect (editor), "ClearDrive",
                                              juce::File (juce::String (argv[2])), dir,
                                              juce::String::fromUTF8 (u8"初期の設定で Cab を入れ、試しの音（330 Hz と 660 Hz）を通したところ"));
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
