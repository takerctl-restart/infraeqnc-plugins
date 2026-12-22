#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "infraeqnc/State.h"
#include "Library.h"
#include "Formats.h"

const juce::Identifier SamplerProcessor::kFileProperty { "instrument" }, SamplerProcessor::kBankProperty { "bank" },
    SamplerProcessor::kProgramProperty { "program" };

juce::AudioProcessorValueTreeState::ParameterLayout SamplerProcessor::createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;
    auto percent = [] { return AudioParameterFloatAttributes().withLabel("%").withStringFromValueFunction(
                            [](float v, int) { return String(roundToInt(v * 100.0f)) + " %"; }); };
    layout.add(std::make_unique<AudioParameterInt>(ParameterID { ParamId::voices, 1 }, "Voices", 1, 256, 64));
    layout.add(std::make_unique<AudioParameterInt>(ParameterID { ParamId::transpose, 1 }, "Transpose", -24, 24, 0,
        AudioParameterIntAttributes().withStringFromValueFunction([](int v, int) { return (v > 0 ? "+" : "") + String(v); })));
    layout.add(std::make_unique<AudioParameterFloat>(ParameterID { ParamId::velocity, 1 }, "Velocity",
                                                     NormalisableRange<float>(0.0f, 1.0f, 0.01f), 1.0f, percent()));
    layout.add(std::make_unique<AudioParameterFloat>(ParameterID { ParamId::pan, 1 }, "Pan",
        NormalisableRange<float>(-1.0f, 1.0f, 0.01f), 0.0f, AudioParameterFloatAttributes().withStringFromValueFunction(
            [](float v, int) { const int p = roundToInt(v * 100.0f); return p == 0 ? String("C") : p < 0 ? "L" + String(-p) : "R" + String(p); })));
    layout.add(std::make_unique<AudioParameterFloat>(ParameterID { ParamId::width, 1 }, "Width",
                                                     NormalisableRange<float>(0.0f, 1.0f, 0.01f), 1.0f, percent()));
    layout.add(std::make_unique<AudioParameterFloat>(
        ParameterID { ParamId::output, 1 }, "Output", NormalisableRange<float>(-48.0f, 12.0f, 0.1f), 0.0f,
        AudioParameterFloatAttributes().withLabel("dB").withStringFromValueFunction(
            [](float v, int) { return String(v, 1) + " dB"; })));
    for (int i = 0; i < instui::numSlots; ++i)
        layout.add(std::make_unique<AudioParameterFloat>(ParameterID { ParamId::slot(i), 1 }, "Instrument " + String(i + 1),
                                                         NormalisableRange<float>(0.0f, 1.0f), 0.0f));
    return layout;
}

SamplerProcessor::SamplerProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      state(*this, nullptr, "Sampler", createLayout())
{
    sounding.fill(-1);
    heldCents.fill(-1.0);
    state.addParameterListener(ParamId::voices, this);
    for (int i = 0; i < instui::numSlots; ++i)
        state.addParameterListener(ParamId::slot(i), this);
    synth.setNumVoices((int) value(ParamId::voices));
}

void SamplerProcessor::parameterChanged(const juce::String& id, float)
{
    if (!id.startsWith("inst"))
    {
        triggerAsyncUpdate();
        return;
    }
    // A control's host parameter: on the message thread it moves the control now, else with the next block
    const int slot = id.substring(4).getIntValue() - 1;
    if (!juce::isPositiveAndBelow(slot, instui::numSlots))
        return;
    if (juce::MessageManager::existsAndIsCurrentThread())
        applySlot(slot);
    else
        dirtySlots.fetch_or(1u << slot);
}

void SamplerProcessor::applySlot(int slot)
{
    if (model == nullptr)
        return;
    int axis = 0;
    const int element = model->elementForSlot(slot, &axis);
    if (element < 0)
        return;
    // The parameter following its control is no move: a menu or button would send its choice's value over the
    // instrument's own first one
    const float v = value(ParamId::slot(slot).toRawUTF8());
    if (std::abs(v - model->toSlot(element, axis)) > 1.0e-6f)
        model->set(element, axis, model->fromSlot(element, axis, v));
}

juce::RangedAudioParameter* SamplerProcessor::slotParameter(int element, int axis) const
{
    if (model == nullptr || !juce::isPositiveAndBelow(element, (int) model->elements.size()))
        return nullptr;
    const auto& e = model->elements[(size_t) element];
    const int slot = axis == 1 ? e.slotY : e.slot;
    return slot >= 0 ? state.getParameter(ParamId::slot(slot)) : nullptr;
}

void SamplerProcessor::setControl(int element, int axis, double v)
{
    if (model == nullptr)
        return;
    if (auto* p = slotParameter(element, axis))
    {
        // The control takes the value first, so a parameter that rounds it does not move it back
        model->set(element, axis, v);
        p->setValueNotifyingHost(model->toSlot(element, axis));
    }
    else
        model->set(element, axis, v);
}

void SamplerProcessor::beginControl(int element, int axis)
{
    if (auto* p = slotParameter(element, axis))
        p->beginChangeGesture();
}

void SamplerProcessor::endControl(int element, int axis)
{
    if (auto* p = slotParameter(element, axis))
        p->endChangeGesture();
}

void SamplerProcessor::syncSlots()
{
    for (int slot = 0; slot < instui::numSlots; ++slot)
    {
        int axis = 0;
        const int element = model != nullptr ? model->elementForSlot(slot, &axis) : -1;
        // A parameter no control uses keeps its value, as the host saved it
        if (auto* p = state.getParameter(ParamId::slot(slot)); p != nullptr && element >= 0)
            p->setValueNotifyingHost(model->toSlot(element, axis));
    }
}

void SamplerProcessor::handleAsyncUpdate()
{
    {
        std::lock_guard<std::mutex> lock(synthLock);
        synth.setNumVoices((int) value(ParamId::voices));
    }
    applyPendingProgram();
}

void SamplerProcessor::applyPendingProgram()
{
    const int pending = pendingProgram.exchange(-1);
    if (pending < 0 || presets.empty())
        return;
    const int bank = pending / 128, program = pending % 128;
    for (const auto& p : presets)
        if (p.bank == bank && p.program == program)
        {
            loadInstrument(instrumentFile(), bank, program);
            return;
        }
}

int SamplerProcessor::currentPresetIndex() const
{
    const int bank = state.state.getProperty(kBankProperty, -1), program = state.state.getProperty(kProgramProperty, -1);
    for (size_t i = 0; i < presets.size(); ++i)
        if (presets[i].bank == bank && presets[i].program == program)
            return (int) i;
    return -1;
}

int SamplerProcessor::getCurrentProgram() { return std::max(0, currentPresetIndex()); }

const juce::String SamplerProcessor::getProgramName(int index)
{
    return juce::isPositiveAndBelow(index, (int) presets.size()) ? presets[(size_t) index].name : juce::String();
}

void SamplerProcessor::setCurrentProgram(int index)
{
    if (!juce::isPositiveAndBelow(index, (int) presets.size()) || index == currentPresetIndex())
        return;
    const auto& p = presets[(size_t) index];
    if (juce::MessageManager::existsAndIsCurrentThread())
        loadInstrument(instrumentFile(), p.bank, p.program);
    else
    {
        pendingProgram = p.bank * 128 + p.program;
        triggerAsyncUpdate();
    }
}

bool SamplerProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void SamplerProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    std::lock_guard<std::mutex> lock(synthLock);
    rate = sampleRate;
    maxBlock = std::max(1, samplesPerBlock);
    synth.setSampleRate((float) sampleRate);
    synth.setSamplesPerBlock(maxBlock);
    keyboardState.reset();
    for (auto* s : { &panSm, &widthSm, &gainSm })
        s->reset(sampleRate, 0.02);
    panSm.setCurrentAndTargetValue(value(ParamId::pan));
    widthSm.setCurrentAndTargetValue(value(ParamId::width));
    gainSm.setCurrentAndTargetValue(juce::Decibels::decibelsToGain(value(ParamId::output), -48.0f));
    if (model != nullptr)
        model->chain->prepare(sampleRate, maxBlock);
}

void SamplerProcessor::reset()
{
    std::lock_guard<std::mutex> lock(synthLock);
    synth.allSoundOff();
    sounding.fill(-1);
    heldCents.fill(-1.0);
    if (model != nullptr)
        model->chain->reset();
}

void SamplerProcessor::setTuning(const tuning::Settings& t)
{
    tuningSettings = t;
    auto old = state.state.getChildWithName(t.toTree().getType());
    if (old.isValid())
        state.state.removeChild(old, nullptr);
    state.state.appendChild(t.toTree(), nullptr);
    applyTuning();
}

void SamplerProcessor::applyTuning()
{
    const auto& t = tuningSettings;
    std::lock_guard<std::mutex> lock(synthLock);
    synth.loadScalaString(t.sclText().toStdString());
    synth.setScalaRootKey(t.rootKey());
    synth.setTuningFrequency((float) t.key69Frequency());
    a4Shift = 1200.0 * std::log2(t.a4 / 440.0);
    chordSeventh = t.harmonicSeventh;
    chordMode = t.mode == tuning::chord;
}

bool SamplerProcessor::loadInstrument(const juce::File& file, int bank, int program)
{
    // A SoundFont plays through an SFZ file written for the chosen preset
    auto play = file;
    presets.clear();
    if (isSoundFont(file))
    {
        presets = sf2::presets(file);
        const sf2::Preset* chosen = presets.empty() ? nullptr : &presets.front();
        for (const auto& p : presets)
            if (p.bank == bank && p.program == program)
                chosen = &p;
        play = {};
        if (chosen != nullptr)
        {
            bank = chosen->bank;
            program = chosen->program;
            play = sf2::toSfz(file, bank, program, Library::cacheDir());
        }
    }
    std::unique_ptr<instui::Model> screen;
    aria::Program ariaProgram;
    if (formats::isDecentSampler(file))
        play = formats::decentSampler(file, Library::cacheDir(), &screen);
    else if (formats::isAudio(file))
        play = formats::audioFiles(file, Library::cacheDir());
    else if (play == file && play.existsAsFile())
    {
        // An SFZ written by its maker, not one written here
        ariaProgram = aria::find(play);
        screen = instui::fromSfz(keymap::controls(play, ariaProgram.defines), aria::controls(ariaProgram.gui));
    }
    if (screen != nullptr)
    {
        screen->chain->prepare(rate, maxBlock);
        // A project's saved values for this instrument's controls
        const auto saved = juce::StringArray::fromTokens(pendingControls, " ", "");
        if ((size_t) saved.size() == screen->elements.size() * 2)
            for (int i = 0; i < (int) screen->elements.size(); ++i)
                if (screen->elements[(size_t) i].interactive())
                    for (int axis = 0; axis < 2; ++axis)
                        screen->set(i, axis, saved[i * 2 + axis].getDoubleValue());
    }
    pendingControls.clear();
    bool ok = false;
    auto old = std::move(model);
    {
        std::lock_guard<std::mutex> lock(synthLock);
        synth.clearExternalDefinitions();
        for (const auto& [name, value] : ariaProgram.defines)
            synth.addExternalDefinition(name.substring(1).toStdString(), value.toStdString());   // sfizz's names have no $
        ok = play.existsAsFile() && synth.loadSfzFile(play.getFullPathName().toStdString());
        regions.store(ok ? synth.getNumRegions() : 0);
        sounding.fill(-1);
        heldCents.fill(-1.0);
        model = ok ? std::move(screen) : nullptr;
        sent.assign(model != nullptr ? model->targets.size() : 0, -1.0f);
    }
    old.reset();
    ++loads;
    syncSlots();
    keys = ok ? keymap::scan(play, ariaProgram.defines) : keymap::Keys {};
    applyTuning(); // a new instrument starts from sfizz's own tuning
    // A file that is missing now keeps its path (and preset), so the project finds it again once the file is back
    state.state.setProperty(kFileProperty, file.getFullPathName(), nullptr);
    if (!presets.empty())
    {
        state.state.setProperty(kBankProperty, bank, nullptr);
        state.state.setProperty(kProgramProperty, program, nullptr);
    }
    else if (file.existsAsFile())
    {
        state.state.removeProperty(kBankProperty, nullptr);
        state.state.removeProperty(kProgramProperty, nullptr);
    }
    updateHostDisplay(ChangeDetails().withProgramChanged(true));
    return ok;
}

void SamplerProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    buffer.clear();
    if (buffer.getNumChannels() < 2 || n <= 0)
        return;
    keyboardState.processNextMidiBuffer(midi, 0, n, true);

    // While an instrument loads, the block stays silent rather than waiting for it
    std::unique_lock<std::mutex> lock(synthLock, std::try_to_lock);
    if (!lock.owns_lock())
        return;

    // Rendering offline (a bounce), sfizz waits for the parts of the samples it reads from disk in the background
    // instead of leaving gaps; playing live it must not wait
    if (isNonRealtime() != freewheeling)
    {
        freewheeling = isNonRealtime();
        freewheeling ? synth.enableFreeWheeling() : synth.disableFreeWheeling();
    }

    // The instrument's controls: host parameters moved meanwhile
    if (const auto dirty = dirtySlots.exchange(0); dirty != 0)
        for (int slot = 0; slot < instui::numSlots; ++slot)
            if ((dirty >> slot) & 1u)
                applySlot(slot);
    // What the controls move inside the sound reaches sfizz as controllers, before this block's notes
    for (size_t t = 0; t < sent.size(); ++t)
        if (const float v = model->ccValue((int) t); v != sent[t])
        {
            synth.hdcc(0, model->targets[t].cc, v);
            sent[t] = v;
        }

    const int transpose = (int) value(ParamId::transpose);
    const float sense = value(ParamId::velocity);
    for (const auto m : midi)
    {
        const auto& msg = m.getMessage();
        const int at = juce::jlimit(0, n - 1, m.samplePosition);
        if (msg.isNoteOn())
        {
            // A note keeps the key it started on, so it stops even if Transpose moved meanwhile
            const int in = msg.getNoteNumber(), key = juce::jlimit(0, 127, in + transpose);
            if (sounding[(size_t) in] >= 0)
            {
                synth.hdNoteOff(at, sounding[(size_t) in], 0.0f);
                heldCents[(size_t) sounding[(size_t) in]] = -1.0;
            }
            sounding[(size_t) in] = key;
            if (chordMode)
            {
                // Tuned justly against the lowest note held, as that note sounds; alone, equal temperament.
                // sfizz fixes a note's pitch when it starts, so moving the reference here leaves the others alone.
                int low = -1;
                for (int k = 0; k < 128 && low < 0; ++k)
                    if (heldCents[(size_t) k] >= 0.0)
                        low = k;
                const double target = low < 0 ? 100.0 * key + a4Shift.load()
                                              : heldCents[(size_t) low] + tuning::justInterval(key - low, chordSeventh);
                heldCents[(size_t) key] = target;
                synth.setTuningFrequency((float) (440.0 * std::pow(2.0, (target - 100.0 * key) / 1200.0)));
            }
            synth.hdNoteOn(at, key, 1.0f - sense * (1.0f - msg.getFloatVelocity()));
        }
        else if (msg.isNoteOff())
        {
            const int in = msg.getNoteNumber();
            if (sounding[(size_t) in] >= 0)
            {
                synth.hdNoteOff(at, sounding[(size_t) in], msg.getFloatVelocity());
                heldCents[(size_t) sounding[(size_t) in]] = -1.0;
            }
            sounding[(size_t) in] = -1;
        }
        else if (msg.isController())
        {
            // Bank select: the high byte names the bank (as SoundFont players read it), else the low one
            if (msg.getControllerNumber() == 0)
                bankSelect = msg.getControllerValue();
            else if (msg.getControllerNumber() == 32 && bankSelect == 0)
                bankSelect = msg.getControllerValue();
            synth.cc(at, msg.getControllerNumber(), msg.getControllerValue());
            if (model != nullptr && model->listensTo(msg.getControllerNumber()))
                model->midiController(msg.getControllerNumber(), msg.getControllerValue());
        }
        else if (msg.isProgramChange())
        {
            pendingProgram = bankSelect * 128 + msg.getProgramChangeNumber();
            triggerAsyncUpdate();
        }
        else if (msg.isPitchWheel())
            synth.pitchWheel(at, msg.getPitchWheelValue() - 8192);
        else if (msg.isChannelPressure())
            synth.channelAftertouch(at, msg.getChannelPressureValue());
        else if (msg.isAllNotesOff() || msg.isAllSoundOff())
        {
            synth.allSoundOff();
            sounding.fill(-1);
            heldCents.fill(-1.0);
        }
    }

    // sfizz renders up to its block size at a time
    float* out[2] = { buffer.getWritePointer(0), buffer.getWritePointer(1) };
    for (int pos = 0; pos < n; pos += maxBlock)
    {
        const int len = std::min(maxBlock, n - pos);
        float* part[2] = { out[0] + pos, out[1] + pos };
        synth.renderBlock(part, (size_t) len, 1);
    }
    if (model != nullptr)
        model->chain->process(buffer, n);
    // Width narrows the two sides towards their middle; Pan then turns one side down (a balance)
    panSm.setTargetValue(value(ParamId::pan));
    widthSm.setTargetValue(value(ParamId::width));
    gainSm.setTargetValue(juce::Decibels::decibelsToGain(value(ParamId::output), -48.0f));
    for (int i = 0; i < n; ++i)
    {
        const float w = widthSm.getNextValue(), p = panSm.getNextValue(), g = gainSm.getNextValue();
        const float mid = 0.5f * (out[0][i] + out[1][i]), side = 0.5f * (out[0][i] - out[1][i]) * w;
        out[0][i] = (mid + side) * g * std::min(1.0f, 1.0f - p);
        out[1][i] = (mid - side) * g * std::min(1.0f, 1.0f + p);
    }
}

const juce::Identifier kControls { "Controls" }, kValues { "values" };

void SamplerProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    auto copy = state.copyState();
    {
        // Every control's value (the host parameters hold only the first sixteen)
        std::lock_guard<std::mutex> lock(synthLock);
        if (model != nullptr)
        {
            juce::StringArray values;
            for (int i = 0; i < (int) model->elements.size(); ++i)
                for (int axis = 0; axis < 2; ++axis)
                    values.add(juce::String(model->get(i, axis), 6));
            juce::ValueTree controls(kControls);
            controls.setProperty(kValues, values.joinIntoString(" "), nullptr);
            copy.appendChild(controls, nullptr);
        }
    }
    if (auto xml = copy.createXml())
        copyXmlToBinary(*xml, destData);
}

void SamplerProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    ix::restoreState(state, data, sizeInBytes);
    if (auto controls = state.state.getChildWithName(kControls); controls.isValid())
    {
        pendingControls = controls[kValues].toString();
        state.state.removeChild(controls, nullptr);
    }
    setTuning(tuning::Settings::fromTree(state.state.getChildWithName("Tuning")));
    const auto file = instrumentFile();
    if (file != juce::File())
        loadInstrument(file, state.state.getProperty(kBankProperty, -1), state.state.getProperty(kProgramProperty, -1));
}

juce::AudioProcessorEditor* SamplerProcessor::createEditor() { return new SamplerEditor(*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new SamplerProcessor(); }
