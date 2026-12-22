// Renders the editor offscreen and writes the VST3 snapshot images.
// Usage: TuneSamplerShot <outDir> <ClassID> [instrument.sfz] [tab] [factory tuning number, or "list" for an instrument's controls in rows]   -> <ClassID>_snapshot.png and <ClassID>_snapshot_2.0x.png
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"

int main (int argc, char** argv)
{
    if (argc < 3) { std::puts ("usage: TuneSamplerShot <outDir> <ClassID> [instrument.sfz] [tab] [tuning]"); return 1; }
    juce::ScopedJuceInitialiser_GUI init;
    const juce::File dir { juce::String (argv[1]) };
    const juce::String cid (argv[2]);
    dir.createDirectory();

    SamplerProcessor proc;
    proc.prepareToPlay (48000.0, 512);
    if (argc > 3) proc.loadInstrument (juce::File (juce::String (argv[3])));
    if (argc > 4) proc.state.state.setProperty ("tab", juce::String (argv[4]).getIntValue(), nullptr);
    if (argc > 5 && juce::String (argv[5]) == "list") proc.state.state.setProperty ("controlList", true, nullptr);
    else if (argc > 5) proc.setTuning (tuning::factory()[(size_t) juce::jlimit (0, (int) tuning::factory().size() - 1, juce::String (argv[5]).getIntValue())]);
    std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditor());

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
