#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "infraeqnc/ParamText.h"
#include "infraeqnc/State.h"

SpacePanProcessor::SpacePanProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      state(*this, nullptr, "SpacePan", createLayout())
{
    // Hosts may ask for the latency before prepareToPlay; report the value at 48 kHz until then
    engine.prepare(48000.0);
    engine.setParams(readParams());
    pendingLatency.store(engine.latencySamples());
    setLatencySamples(engine.latencySamples());
}

juce::AudioProcessorValueTreeState::ParameterLayout SpacePanProcessor::createLayout()
{
    using namespace juce;
    using P = AudioParameterFloat;
    AudioProcessorValueTreeState::ParameterLayout layout;

    auto unit = [](const char* suffix, int decimals) {
        return AudioParameterFloatAttributes().withLabel(suffix).withStringFromValueFunction(
            [suffix, decimals](float v, int) { return String(v, decimals) + " " + suffix; });
    };
    auto percent = [] {
        return AudioParameterFloatAttributes().withLabel("%").withStringFromValueFunction(
            [](float v, int) { return String(juce::roundToInt(v * 100.0f)) + " %"; }).withValueFromStringFunction(ix::typedPercent);
    };

    NormalisableRange<float> distance(0.3f, 20.0f, 0.01f);
    distance.setSkewForCentre(2.0f);
    NormalisableRange<float> room(3.0f, 40.0f, 0.1f);
    room.setSkewForCentre(10.0f);

    layout.add(std::make_unique<AudioParameterChoice>(ParameterID { ParamId::path, 1 }, "Path",
                                                      StringArray { "Free", "Circle", "Line" }, 1));
    layout.add(std::make_unique<P>(ParameterID { ParamId::azimuth, 1 }, "A Azimuth",
                                   NormalisableRange<float>(-90.0f, 90.0f, 0.1f), -60.0f, unit("deg", 1)));
    layout.add(std::make_unique<P>(ParameterID { ParamId::distance, 1 }, "A Distance", distance, 2.0f, unit("m", 2)));
    layout.add(std::make_unique<P>(ParameterID { ParamId::bAzimuth, 1 }, "B Azimuth",
                                   NormalisableRange<float>(-90.0f, 90.0f, 0.1f), 60.0f, unit("deg", 1)));
    layout.add(std::make_unique<P>(ParameterID { ParamId::bDistance, 1 }, "B Distance", distance, 2.0f, unit("m", 2)));
    layout.add(std::make_unique<P>(ParameterID { ParamId::position, 1 }, "Position",
                                   NormalisableRange<float>(0.0f, 1.0f), 0.5f, percent()));
    layout.add(std::make_unique<P>(ParameterID { ParamId::width, 1 }, "Width",
                                   NormalisableRange<float>(0.0f, 1.0f, 0.01f), 0.5f, percent()));
    layout.add(std::make_unique<P>(ParameterID { ParamId::depth, 1 }, "Spatial Depth",
                                   NormalisableRange<float>(0.0f, 1.0f, 0.01f), 0.6f, percent()));
    NormalisableRange<float> itd(kItdBandMinHz, kItdBandFullHz, 1.0f);
    itd.setSkewForCentre(1414.0f);
    layout.add(std::make_unique<P>(ParameterID { ParamId::itdBand, 1 }, "ITD Band", itd, kItdBandFullHz,
                                   AudioParameterFloatAttributes().withLabel("Hz").withStringFromValueFunction(
                                       [](float v, int) { return isItdFull(v) ? String("Full") : String(roundToInt(v)) + " Hz"; })
                                       .withValueFromStringFunction(ix::typedNumberOr("full", kItdBandFullHz))));
    layout.add(std::make_unique<P>(ParameterID { ParamId::roomSize, 1 }, "Room Size", room, 10.0f, unit("m", 1)));
    layout.add(std::make_unique<P>(ParameterID { ParamId::absorption, 1 }, "Absorption",
                                   NormalisableRange<float>(0.05f, 0.95f, 0.01f), 0.35f, percent()));
    layout.add(std::make_unique<P>(ParameterID { ParamId::decay, 1 }, "Decay",
                                   NormalisableRange<float>(0.5f, 2.0f, 0.01f), 1.0f, percent()));
    const space::Params defaults;
    layout.add(std::make_unique<P>(ParameterID { ParamId::roomPresence, 1 }, "Room 2.5k",
                                   NormalisableRange<float>(-12.0f, 0.0f, 0.1f), (float) defaults.roomPresenceDb, unit("dB", 1)));
    struct Level { const char* id; const char* name; double defaultDb; };
    for (const Level& lv : { Level { ParamId::direct, "Direct", defaults.directDb },
                             Level { ParamId::early, "Early", defaults.earlyDb },
                             Level { ParamId::late, "Late", defaults.lateDb } })
        layout.add(std::make_unique<P>(ParameterID { lv.id, 1 }, lv.name,
                                       NormalisableRange<float>(-48.0f, 6.0f, 0.1f), (float) lv.defaultDb, unit("dB", 1)));
    layout.add(std::make_unique<P>(ParameterID { ParamId::mix, 1 }, "Dry/Wet",
                                   NormalisableRange<float>(0.0f, 1.0f, 0.01f), 0.5f, percent()));
    layout.add(std::make_unique<AudioParameterBool>(ParameterID { ParamId::doppler, 1 }, "Doppler", false));
    layout.add(std::make_unique<P>(ParameterID { ParamId::dopplerAmount, 1 }, "Doppler Amount",
                                   NormalisableRange<float>(0.0f, (float) space::kDopplerMaxAmount, 0.01f), 0.5f, percent()));
    const NormalisableRange<float> ear((float) space::Room::kMinEar, (float) space::Room::kMaxEar, 0.001f);
    layout.add(std::make_unique<P>(ParameterID { ParamId::earX, 1 }, "Ear Left-Right", ear, (float) space::Room::kDefaultEarX, percent()));
    layout.add(std::make_unique<P>(ParameterID { ParamId::earY, 1 }, "Ear Front-Back", ear, (float) space::Room::kDefaultEarY, percent()));
    layout.add(std::make_unique<AudioParameterBool>(ParameterID { ParamId::earFollow, 1 }, "Follow Ear", true));
    return layout;
}

bool SpacePanProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto in = layouts.getMainInputChannelSet();
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo()
        && (in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo());
}

space::Params SpacePanProcessor::readParams() const
{
    space::Params p;
    const auto at = sourcePoint();
    p.azimuthDeg = at.azimuthDeg;
    p.distance = at.distance;
    p.width = value(ParamId::width);
    p.depth = value(ParamId::depth);
    p.roomSize = value(ParamId::roomSize);
    p.absorption = value(ParamId::absorption);
    p.decay = value(ParamId::decay);
    p.directDb = value(ParamId::direct);
    p.earlyDb = value(ParamId::early);
    p.lateDb = value(ParamId::late);
    p.mix = value(ParamId::mix);
    p.roomPresenceDb = value(ParamId::roomPresence);
    const float itd = value(ParamId::itdBand);
    p.itdFullBand = isItdFull(itd);
    if (!p.itdFullBand)
        p.itdCrossoverHz = itd;
    p.doppler = value(ParamId::doppler) > 0.5f;
    p.dopplerAmount = value(ParamId::dopplerAmount);
    p.listenerX = value(ParamId::earX);
    p.listenerY = value(ParamId::earY);
    p.pathInRoom = value(ParamId::earFollow) < 0.5f;
    // The bottom of the level range mutes the layer.
    for (double* db : { &p.directDb, &p.earlyDb, &p.lateDb })
        if (*db <= -47.95)
            *db = -200.0;
    return p;
}

space::PathPoint SpacePanProcessor::sourcePoint() const
{
    return space::pointOnPath((space::PathMode) juce::roundToInt(value(ParamId::path)),
                              { value(ParamId::azimuth), value(ParamId::distance) },
                              { value(ParamId::bAzimuth), value(ParamId::bDistance) },
                              value(ParamId::position));
}

void SpacePanProcessor::prepareToPlay(double sampleRate, int)
{
    engine.prepare(sampleRate);
    engine.setParams(readParams());
    pendingLatency.store(engine.latencySamples());
    setLatencySamples(engine.latencySamples());
}

void SpacePanProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    if (buffer.getNumChannels() < 2 || buffer.getNumSamples() <= 0)
        return; // the output is stereo in every layout this plugin accepts

    engine.setParams(readParams());
    if (engine.latencySamples() != pendingLatency.load())
    {
        pendingLatency.store(engine.latencySamples());
        triggerAsyncUpdate();
    }

    const bool monoIn = getTotalNumInputChannels() < 2;
    const float* inL = buffer.getReadPointer(0);
    const float* inR = monoIn ? nullptr : buffer.getReadPointer(1);
    engine.process(inL, inR, buffer.getWritePointer(0), buffer.getWritePointer(1), buffer.getNumSamples());
}

juce::AudioProcessorEditor* SpacePanProcessor::createEditor() { return new SpacePanEditor(*this); }

void SpacePanProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    if (auto xml = state.copyState().createXml())
        copyXmlToBinary(*xml, destData);
}

void SpacePanProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    ix::restoreState (state, data, sizeInBytes);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new SpacePanProcessor(); }
