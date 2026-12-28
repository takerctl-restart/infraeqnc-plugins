#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "infraeqnc/ParamText.h"
#include "infraeqnc/State.h"
#include "Library.h"

const juce::Identifier SamplerProcessor::kFileProperty { "instrument" }, SamplerProcessor::kBankProperty { "bank" },
    SamplerProcessor::kProgramProperty { "program" };

juce::AudioProcessorValueTreeState::ParameterLayout SamplerProcessor::createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;
    auto percent = [] { return AudioParameterFloatAttributes().withLabel("%").withStringFromValueFunction(
                            [](float v, int) { return String(roundToInt(v * 100.0f)) + " %"; }).withValueFromStringFunction(ix::typedPercent); };
    layout.add(std::make_unique<AudioParameterInt>(ParameterID { ParamId::voices, 1 }, "Voices", 1, 256, 64));
    layout.add(std::make_unique<AudioParameterInt>(ParameterID { ParamId::transpose, 1 }, "Transpose", -24, 24, 0,
        AudioParameterIntAttributes().withStringFromValueFunction([](int v, int) { return (v > 0 ? "+" : "") + String(v); })));
    layout.add(std::make_unique<AudioParameterFloat>(ParameterID { ParamId::velocity, 1 }, "Velocity",
                                                     NormalisableRange<float>(0.0f, 1.0f, 0.01f), 1.0f, percent()));
    layout.add(std::make_unique<AudioParameterFloat>(ParameterID { ParamId::pan, 1 }, "Pan",
        NormalisableRange<float>(-1.0f, 1.0f, 0.01f), 0.0f, AudioParameterFloatAttributes().withStringFromValueFunction(
            [](float v, int) { const int p = roundToInt(v * 100.0f); return p == 0 ? String("C") : p < 0 ? "L" + String(-p) : "R" + String(p); })
            .withValueFromStringFunction(ix::typedPan)));
    layout.add(std::make_unique<AudioParameterFloat>(ParameterID { ParamId::width, 1 }, "Width",
                                                     NormalisableRange<float>(0.0f, 1.0f, 0.01f), 1.0f, percent()));
    layout.add(std::make_unique<AudioParameterFloat>(
        ParameterID { ParamId::output, 1 }, "Output", NormalisableRange<float>(-48.0f, 12.0f, 0.1f), 0.0f,
        AudioParameterFloatAttributes().withLabel("dB").withStringFromValueFunction(
            [](float v, int) { return String(v, 1) + " dB"; })));
    StringArray notes;
    for (int i = 0; i < 12; ++i)
        notes.add(tuning::noteName(i));
    layout.add(std::make_unique<AudioParameterChoice>(ParameterID { ParamId::root, 1 }, "Tuning Root", notes, 0));
    for (int i = 0; i < instui::numSlots; ++i)
        layout.add(std::make_unique<AudioParameterFloat>(ParameterID { ParamId::slot(i), 1 }, "Instrument " + String(i + 1),
                                                         NormalisableRange<float>(0.0f, 1.0f), 0.0f));
    return layout;
}

SamplerProcessor::SamplerProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      state(*this, nullptr, "Sampler", createLayout())
{
    state.addParameterListener(ParamId::voices, this);
    for (int i = 0; i < instui::numSlots; ++i)
        state.addParameterListener(ParamId::slot(i), this);
    live->synth.setNumVoices((int) value(ParamId::voices));
}

SamplerProcessor::~SamplerProcessor()
{
    {
        std::lock_guard<std::mutex> lock(jobLock);
        quit = true;
        waiting.reset();
    }
    jobChanged.notify_all();
    if (loader.joinable())
        loader.join();
    cancelPendingUpdate();
}

sampler::Common SamplerProcessor::common() const
{
    return { (int) value(ParamId::transpose), value(ParamId::velocity), value(ParamId::pan), value(ParamId::width), value(ParamId::output),
             juce::roundToInt(value(ParamId::root)) };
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
        applySlot(shown->model.get(), slot);
    else
        dirtySlots.fetch_or(1u << slot);
}

void SamplerProcessor::applySlot(instui::Model* model, int slot)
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
    const auto* model = shown->model.get();
    if (model == nullptr || !juce::isPositiveAndBelow(element, (int) model->elements.size()))
        return nullptr;
    const auto& e = model->elements[(size_t) element];
    const int slot = axis == 1 ? e.slotY : e.slot;
    return slot >= 0 ? state.getParameter(ParamId::slot(slot)) : nullptr;
}

void SamplerProcessor::setControl(int element, int axis, double v)
{
    auto* model = shown->model.get();
    if (model == nullptr || !juce::isPositiveAndBelow(element, (int) model->elements.size()))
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
    const auto* model = shown->model.get();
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
        live->synth.setNumVoices((int) value(ParamId::voices));
    }
    showLoaded();
    applyPendingProgram();
}

void SamplerProcessor::applyPendingProgram()
{
    if (const int index = pendingIndex.exchange(-1); juce::isPositiveAndBelow(index, (int) presets.size()))
        setCurrentProgram(index);
    const int pending = pendingProgram.exchange(-1);
    if (pending < 0 || presets.empty())
        return;
    const int bank = pending / 128, program = pending % 128;
    for (const auto& p : presets)
        if (p.bank == bank && p.program == program)
        {
            openInstrument(instrumentFile(), bank, program);
            return;
        }
}

int SamplerProcessor::getCurrentProgram() { return std::max(0, currentPresetIndex()); }

const juce::String SamplerProcessor::getProgramName(int index)
{
    std::lock_guard<std::mutex> lock(presetLock);
    return juce::isPositiveAndBelow(index, (int) presets.size()) ? presets[(size_t) index].name : juce::String();
}

void SamplerProcessor::setCurrentProgram(int index)
{
    if (!juce::isPositiveAndBelow(index, numPresets.load()) || index == currentPresetIndex())
        return;
    if (juce::MessageManager::existsAndIsCurrentThread())
    {
        const auto p = presets[(size_t) index];
        openInstrument(instrumentFile(), p.bank, p.program);
    }
    else
    {
        pendingIndex = index;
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
    keyboardState.reset();
    player.prepare(*live, rate, maxBlock, common());
}

void SamplerProcessor::reset()
{
    std::lock_guard<std::mutex> lock(synthLock);
    player.silence(*live);
}

tuning::Settings SamplerProcessor::getTuning() const
{
    auto t = tuningSettings;
    t.root = juce::roundToInt(value(ParamId::root));
    return t;
}

void SamplerProcessor::setTuning(const tuning::Settings& t)
{
    if (auto* p = state.getParameter(ParamId::root); p != nullptr && t.root != juce::roundToInt(value(ParamId::root)))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost(p->convertTo0to1((float) t.root));
        p->endChangeGesture();
    }
    {
        std::lock_guard<std::mutex> lock(synthLock);
        tuningSettings = t;
        player.setTuning(*live, t);
    }
    auto old = state.state.getChildWithName(t.toTree().getType());
    if (old.isValid())
        state.state.removeChild(old, nullptr);
    state.state.appendChild(t.toTree(), nullptr);
}

void SamplerProcessor::request(const juce::File& file, int bank, int program, const juce::String& controls)
{
    auto found = isSoundFont(file) ? sf2::presets(file) : std::vector<sf2::Preset>();
    {
        std::lock_guard<std::mutex> lock(presetLock);
        std::swap(presets, found);
        numPresets = (int) presets.size();
    }
    presetIndex = -1;
    if (!presets.empty())
    {
        const sf2::Preset* chosen = presets.empty() ? nullptr : &presets.front();
        for (const auto& p : presets)
            if (p.bank == bank && p.program == program)
                chosen = &p;
        if (chosen != nullptr)
        {
            bank = chosen->bank;
            program = chosen->program;
            presetIndex = (int) (chosen - presets.data());
        }
    }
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
    {
        // Both, so that saving meanwhile sees the values that belong to the file asked for
        std::scoped_lock lock(synthLock, jobLock);
        savedControls = controls;
        waiting = Job { { file, bank, program, controls }, ++requested };
        if (!loader.joinable())
            loader = std::thread([this] { runLoader(); });
    }
    jobChanged.notify_all();
}

void SamplerProcessor::runLoader()
{
    for (;;)
    {
        Job job;
        {
            std::unique_lock<std::mutex> lock(jobLock);
            jobChanged.wait(lock, [this] { return quit || waiting.has_value(); });
            if (quit)
                return;
            job = std::move(*waiting);
            waiting.reset();
        }
        load(job);
        jobChanged.notify_all();
        triggerAsyncUpdate();
    }
}

void SamplerProcessor::waitForLoad()
{
    std::unique_lock<std::mutex> lock(jobLock);
    jobChanged.wait(lock, [this] { return quit || !isLoading(); });
}

bool SamplerProcessor::finishLoading()
{
    waitForLoad();
    showLoaded();
    return shown->ok;
}

void SamplerProcessor::load(const Job& job)
{
    // One at a time in the whole process: sfizz's parser and the files in the cache folder are shared by all
    // instances of the plugin
    static std::mutex oneAtATime;
    std::lock_guard<std::mutex> alone(oneAtATime);

    double toRate = 0.0;
    int toBlock = 0;
    {
        std::lock_guard<std::mutex> lock(synthLock);
        toRate = rate;
        toBlock = maxBlock;
    }
    auto next = sampler::read(job.source, Library::cacheDir(), toRate, toBlock, (int) value(ParamId::voices));

    // The one before goes with `next` at the end of this function, not on the audio thread (or with the editor's)
    std::scoped_lock lock(synthLock, jobLock);
    if (job.number != requested.load())
        return;   // another was asked for meanwhile
    if (rate != toRate || maxBlock != toBlock)
    {
        next->synth.setSampleRate((float) rate);
        next->synth.setSamplesPerBlock(maxBlock);
        if (next->model != nullptr)
            next->model->chain->prepare(rate, maxBlock);
    }
    next->synth.setNumVoices((int) value(ParamId::voices));
    player.setTuning(*next, tuningSettings); // a new instrument starts from sfizz's own tuning
    std::swap(live, next);
    player.forgetNotes();
    if (live->ok)
        savedControls.clear();
    installed.store(job.number);
}

void SamplerProcessor::showLoaded()
{
    std::shared_ptr<sampler::Instrument> now;
    {
        std::lock_guard<std::mutex> lock(synthLock);
        now = live;
        shownNumber = installed.load();
    }
    if (now == shown)
        return;
    shown = std::move(now);
    ++loads;
    syncSlots();
    updateHostDisplay(ChangeDetails().withProgramChanged(true));
}

void SamplerProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    buffer.clear();
    if (buffer.getNumChannels() < 2 || n <= 0)
        return;
    keyboardState.processNextMidiBuffer(midi, 0, n, true);

    // A bounce waits for the instrument, so it has every note from the start; playing live, what was there plays on
    if (isNonRealtime() && isLoading())
        waitForLoad();

    // The live instrument is held for a moment while it is replaced or set; the block then stays silent
    std::unique_lock<std::mutex> lock(synthLock, std::try_to_lock);
    if (!lock.owns_lock())
        return;

    // Rendering offline (a bounce), sfizz waits for the parts of the samples it reads from disk in the background
    // instead of leaving gaps; playing live it must not wait
    player.setFreewheeling(*live, isNonRealtime());

    // The instrument's controls: host parameters moved meanwhile
    if (const auto dirty = dirtySlots.exchange(0); dirty != 0)
        for (int slot = 0; slot < instui::numSlots; ++slot)
            if ((dirty >> slot) & 1u)
                applySlot(live->model.get(), slot);
    player.process(*live, buffer, midi, common());
    if (const int program = player.takeProgram(); program >= 0)
    {
        pendingProgram = program;
        triggerAsyncUpdate();
    }
}

const juce::Identifier kControls { "Controls" }, kValues { "values" };

void SamplerProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    auto copy = state.copyState();
    {
        // Every control's value (the host parameters hold only the first sixteen)
        std::lock_guard<std::mutex> lock(synthLock);
        juce::String text = savedControls;
        if (const auto* model = live->model.get(); model != nullptr && !isLoading())
            text = sampler::controlValues(*model);
        if (text.isNotEmpty())
        {
            juce::ValueTree controls(kControls);
            controls.setProperty(kValues, text, nullptr);
            copy.appendChild(controls, nullptr);
        }
    }
    if (auto xml = copy.createXml())
        copyXmlToBinary(*xml, destData);
}

void SamplerProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    ix::restoreState(state, data, sizeInBytes, [](juce::XmlElement& xml) {
        // Before 0.2.0 the root was no parameter, and Scale had none: it always started from C, whatever root was
        // still set from another way of tuning
        for (auto* e : xml.getChildIterator())
            if (e->getStringAttribute("id") == ParamId::root)
                return;
        int root = 0;
        if (const auto* t = xml.getChildByName("Tuning"); t != nullptr && t->getIntAttribute("mode") != (int) tuning::scale)
            root = t->getIntAttribute("root");
        auto* e = xml.createNewChildElement("PARAM");
        e->setAttribute("id", ParamId::root);
        e->setAttribute("value", juce::jlimit(0, 11, root));
    });
    juce::String saved;
    if (auto controls = state.state.getChildWithName(kControls); controls.isValid())
    {
        saved = controls[kValues].toString();
        state.state.removeChild(controls, nullptr);
    }
    auto tuned = tuning::Settings::fromTree(state.state.getChildWithName("Tuning"));
    tuned.root = juce::roundToInt(value(ParamId::root));
    setTuning(tuned);
    const auto file = instrumentFile();
    if (file != juce::File())
        request(file, state.state.getProperty(kBankProperty, -1), state.state.getProperty(kProgramProperty, -1), saved);
}

juce::AudioProcessorEditor* SamplerProcessor::createEditor() { return new SamplerEditor(*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new SamplerProcessor(); }
