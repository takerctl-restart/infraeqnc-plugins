// Renders the editor offscreen, saving a sharp and a blurred PNG per state.
// Usage: FineTuneShot <outDir>              (layout check)
//        FineTuneShot <outDir> --vst3 <CID> (VST3 snapshot images)
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"

namespace
{
void setParam (FineTuneProcessor& p, const juce::String& id, float value)
{
    auto* prm = p.apvts.getParameter (id);
    prm->setValueNotifyingHost (prm->convertTo0to1 (value));
}

void save (const juce::Image& im, const juce::File& file)
{
    juce::PNGImageFormat png;
    juce::FileOutputStream os (file);
    os.setPosition (0);
    os.truncate();
    png.writeImageToStream (im, os);
}

void shoot (const juce::File& dir, const juce::String& name, std::function<void (FineTuneProcessor&)> setup, const juce::String& cid = {})
{
    FineTuneProcessor proc;
    proc.prepareToPlay (48000.0, 512);
    setup (proc);
    std::unique_ptr<FineTuneEditor> ed (dynamic_cast<FineTuneEditor*> (proc.createEditor()));
    ed->tick();
    if (cid.isNotEmpty())
    {
        save (ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f), dir.getChildFile (cid + "_snapshot.png"));
        save (ed->createComponentSnapshot (ed->getLocalBounds(), true, 2.0f), dir.getChildFile (cid + "_snapshot_2.0x.png"));
        return;
    }
    auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
    save (img, dir.getChildFile (name + ".png"));
    juce::Image blurred (juce::Image::ARGB, img.getWidth(), img.getHeight(), true);
    juce::ImageConvolutionKernel k (25);
    k.createGaussianBlur (7.0f);
    k.applyToImage (blurred, img.convertedToFormat (juce::Image::ARGB), img.getBounds());
    save (blurred, dir.getChildFile (name + "_blur.png"));
}
} // namespace

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    if (argc < 2) { std::printf ("usage: FineTuneShot <outDir> [--vst3 <CID>]\n"); return 1; }
    juce::File dir { juce::File::getCurrentWorkingDirectory().getChildFile (argv[1]) };
    dir.createDirectory();

    auto quarter = [] (FineTuneProcessor& p)   // A4 = 442, 24-EDO, +3 steps (+150 c)
    {
        setParam (p, "ref", 442.0f);
        setParam (p, "division", 24.0f);
        setParam (p, "steps", 3.0f);
    };
    if (argc >= 4 && juce::String (argv[2]) == "--vst3")
    {
        shoot (dir, {}, quarter, argv[3]);
        return 0;
    }
    shoot (dir, "default", [] (FineTuneProcessor&) {});
    shoot (dir, "a442", [] (FineTuneProcessor& p) { setParam (p, "ref", 442.0f); });
    shoot (dir, "edo24", quarter);
    shoot (dir, "down_oct", [] (FineTuneProcessor& p) { setParam (p, "division", 41.0f); setParam (p, "steps", -40.0f); setParam (p, "fine", -12.5f); });
    std::printf ("Saved to %s\n", dir.getFullPathName().toRawUTF8());
    return 0;
}
