// Renders the editor offscreen with a synthetic signal, saving a sharp and a blurred PNG per state.
// Usage: RelativeCompShot <outDir>
//        RelativeCompShot <outDir> --parts <tools/parts/relativecomp.json>
//            -> relativecomp-parts-full.png, -3band.png, -link.png and relativecomp-parts.md (Tests/Parts.h)
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"
#include "Parts.h"

namespace
{
void setParam (RelativeCompProcessor& p, const juce::String& id, float value)
{
    auto* prm = p.apvts.getParameter (id);
    prm->setValueNotifyingHost (prm->convertTo0to1 (value));
}

void shoot (const juce::File& dir, const juce::String& name, std::function<void (RelativeCompProcessor&)> setup,
            const juce::String& vst3Cid = {},   // non-empty: write VST3 snapshot images <cid>_snapshot(_2.0x).png
            std::function<void (RelativeCompEditor&)> withEditor = {})   // set: hand the editor over instead of saving
{
    RelativeCompProcessor proc;
    setup (proc);
    const double fs = 48000.0;
    const int block = 512;
    proc.prepareToPlay (fs, block);
    std::unique_ptr<RelativeCompEditor> ed (dynamic_cast<RelativeCompEditor*> (proc.createEditor()));

    juce::AudioBuffer<float> buf (4, block);
    juce::MidiBuffer midi;
    juce::Random rnd (1);
    double t = 0;
    int sinceTick = 0;
    float lp = 0;
    for (int b = 0; b < (int) (5.0 * fs) / block; ++b)
    {
        for (int i = 0; i < block; ++i, t += 1.0 / fs)
        {
            // Self: bass line (80 Hz + harmonics) and a mid "voice"
            const double bass = 0.25 * std::sin (2 * juce::MathConstants<double>::pi * 82 * t)
                              + 0.08 * std::sin (2 * juce::MathConstants<double>::pi * 164 * t);
            lp += 0.15f * ((rnd.nextFloat() * 2 - 1) - lp);
            const double voice = 0.12 * std::sin (2 * juce::MathConstants<double>::pi * 440 * t) * (0.6 + 0.4 * std::sin (t * 3)) + 0.03 * lp;
            // Key: kick every 0.5 s (60 Hz, decaying) plus hats
            const double ph = std::fmod (t, 0.5);
            const double kick = 0.8 * std::exp (-ph * 18) * std::sin (2 * juce::MathConstants<double>::pi * 58 * ph);
            const double hat = std::fmod (t, 0.25) < 0.03 ? 0.05 * (rnd.nextFloat() * 2 - 1) : 0.0;
            buf.setSample (0, i, (float) (bass + voice));
            buf.setSample (1, i, (float) (bass + voice));
            buf.setSample (2, i, (float) (kick + hat));
            buf.setSample (3, i, (float) (kick + hat));
        }
        proc.processBlock (buf, midi);
        if ((sinceTick += block) >= 1600) { sinceTick = 0; ed->tick(); }
    }
    ed->tick();
    if (withEditor) { withEditor (*ed); ed.reset(); return; }

    juce::PNGImageFormat png;
    auto save = [&] (const juce::Image& im, const juce::String& file)
    {
        juce::FileOutputStream os (dir.getChildFile (file));
        os.setPosition (0); os.truncate();
        png.writeImageToStream (im, os);
    };
    if (vst3Cid.isNotEmpty())
    {
        save (ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f), vst3Cid + "_snapshot.png");
        save (ed->createComponentSnapshot (ed->getLocalBounds(), true, 2.0f), vst3Cid + "_snapshot_2.0x.png");
        return;
    }

    auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
    {
        juce::FileOutputStream os (dir.getChildFile (name + ".png"));
        os.setPosition (0); os.truncate();
        png.writeImageToStream (img, os);
    }
    juce::Image blurred (juce::Image::ARGB, img.getWidth(), img.getHeight(), true);
    juce::ImageConvolutionKernel k (25);
    k.createGaussianBlur (7.0f);
    k.applyToImage (blurred, img.convertedToFormat (juce::Image::ARGB), img.getBounds());
    {
        juce::FileOutputStream os (dir.getChildFile (name + "_blur.png"));
        os.setPosition (0); os.truncate();
        png.writeImageToStream (blurred, os);
    }
    ed.reset();
}
} // namespace

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    const juce::File dir (argc > 1 ? juce::String (argv[1]) : juce::File::getCurrentWorkingDirectory().getFullPathName());
    dir.createDirectory();

    if (argc > 3 && juce::String (argv[2]) == "--vst3")   // RelativeCompShot <dir> --vst3 <ClassID>
    {
        shoot (dir, {}, [] (RelativeCompProcessor& p)
        {
            setParam (p, "bandMode", 1);
            setParam (p, "low_mode", 1);
            setParam (p, "mid_mode", 2);
            setParam (p, "hpf", 30.0f);
        }, juce::String (argv[3]));
        return 0;
    }

    if (argc > 3 && juce::String (argv[2]) == "--parts")   // RelativeCompShot <dir> --parts <registry.json>
    {
        std::vector<ix::partmap::Shot> shots;
        auto take = [&] (const char* label, const char* suffix, std::function<void (RelativeCompProcessor&)> setup)
        {
            shoot (dir, {}, setup, {}, [&] (RelativeCompEditor& ed)
                   { shots.push_back (ix::partmap::shoot (ed, PartMapAccess::collect (ed), juce::String::fromUTF8 (label), suffix)); });
        };
        take (u8"3 Band、Low は Duck、Mid は Ride、High は Comp、Sidechain あり", "3band", [] (RelativeCompProcessor& p)
              { setParam (p, "bandMode", 1); setParam (p, "low_mode", 1); setParam (p, "mid_mode", 2); setParam (p, "high_mode", 0); setParam (p, "hpf", 30.0f); });
        take (u8"Full、Ride、Sidechain あり", "full", [] (RelativeCompProcessor& p)
              { setParam (p, "bandMode", 0); setParam (p, "full_mode", 2); setParam (p, "hpf", 30.0f); });
        take (u8"3 Band で Link、Low は Duck、Mid は Ride、High は Comp、Sidechain あり", "link", [] (RelativeCompProcessor& p)
              { setParam (p, "bandMode", 1); setParam (p, "link", 1); setParam (p, "low_mode", 1); setParam (p, "mid_mode", 2); setParam (p, "high_mode", 0); setParam (p, "hpf", 30.0f); });
        std::printf ("%d new part(s)\n", ix::partmap::write (shots, "RelativeComp", juce::File (juce::String (argv[3])), dir));
        return 0;
    }

    shoot (dir, "full_comp", [] (RelativeCompProcessor& p) { setParam (p, "bandMode", 0); setParam (p, "full_thresh", -30.0f); setParam (p, "output", 12.0f); setParam (p, "lpfSlope", 0); setParam (p, "lpf", 8000.0f); });
    shoot (dir, "band3_duck", [] (RelativeCompProcessor& p)
    {
        setParam (p, "bandMode", 1);
        setParam (p, "low_mode", 1);
        setParam (p, "mid_mode", 2);
        setParam (p, "high_on", 0);
        setParam (p, "hpf", 45.0f);
        setParam (p, "hpfSlope", 5);
        setParam (p, "lpf", 9000.0f);
        setParam (p, "lpfSlope", 2);
    });
    shoot (dir, "full_ride", [] (RelativeCompProcessor& p) { setParam (p, "bandMode", 0); setParam (p, "full_mode", 2); });
    shoot (dir, "band3_linked", [] (RelativeCompProcessor& p)
    {
        setParam (p, "bandMode", 1);
        setParam (p, "link", 1);
        setParam (p, "low_mode", 1);
        setParam (p, "mid_mode", 1);
        setParam (p, "high_mode", 2);
    });
    return 0;
}
