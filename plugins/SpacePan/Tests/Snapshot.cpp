// Renders the editor offscreen and writes the VST3 snapshot images.
// Usage: SpacePanShot <outDir> <ClassID> [path]   -> <ClassID>_snapshot.png and <ClassID>_snapshot_2.0x.png
// path: 0 Free, 1 Circle (default), 2 Line, to look at each shape
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"

int main (int argc, char** argv)
{
    if (argc < 3) { std::puts ("usage: SpacePanShot <outDir> <ClassID>"); return 1; }
    juce::ScopedJuceInitialiser_GUI init;
    const juce::File dir { juce::String (argv[1]) };
    const juce::String cid (argv[2]);
    dir.createDirectory();

    SpacePanProcessor proc;
    if (auto* p = proc.state.getParameter ("position")) p->setValueNotifyingHost (0.3f);
    if (argc > 3)
        if (auto* p = proc.state.getParameter ("path")) p->setValueNotifyingHost (p->convertTo0to1 ((float) std::atoi (argv[3])));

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
