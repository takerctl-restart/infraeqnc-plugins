#include "Player.h"
#include "Formats.h"
#include "Guard.h"
#include "SoundFont.h"
#include <cmath>

namespace sfz { std::string& trustedFolder(); }   // cmake/PatchSfizz.cmake

namespace sampler {

bool isSoundFont(const juce::File& f) { return f.hasFileExtension("sf2;sf3"); }

std::shared_ptr<Instrument> read(const Source& source, const juce::File& cacheDir, double rate, int maxBlock, int voices)
{
    const auto& file = source.file;
    auto play = file;
    std::unique_ptr<instui::Model> screen;
    aria::Program ariaProgram;
    if (isSoundFont(file))
        play = file.existsAsFile() ? sf2::toSfz(file, source.bank, source.program, cacheDir) : juce::File();
    else if (formats::isDecentSampler(file))
        play = formats::decentSampler(file, cacheDir, &screen);
    else if (formats::isAudio(file))
        play = formats::audioFiles(file, cacheDir);
    else if (play.existsAsFile())
    {
        // An SFZ written by its maker, not one written here
        ariaProgram = aria::find(play);
        screen = instui::fromSfz(keymap::controls(play, ariaProgram.defines), aria::controls(ariaProgram.gui),
                                 aria::screen(ariaProgram.gui));
    }
    auto next = std::make_shared<Instrument>();
    auto& synth = next->synth;
    synth.setSampleRate((float) rate);
    synth.setSamplesPerBlock(maxBlock);
    synth.setNumVoices(voices);
    for (const auto& [name, text] : ariaProgram.defines)
        synth.addExternalDefinition(name.substring(1).toStdString(), text.toStdString());   // sfizz's names have no $
    // An SFZ written here names its files by whole paths, on a server too if the instrument lies on one; one from
    // elsewhere may not reach for a server (cmake/PatchSfizz.cmake)
    const auto home = file.getParentDirectory().getFullPathName().replaceCharacter('\\', '/') + "/";
    sfz::trustedFolder() = play != file && guard::elsewhere(home) ? home.toStdString() : std::string();
    if (play.existsAsFile() && !keymap::reasonable(play, ariaProgram.defines))
        play = juce::File();
    try
    {
        next->ok = play.existsAsFile() && synth.loadSfzFile(play.getFullPathName().toStdString());
    }
    catch (const std::exception&)   // no memory for it, or a name that is no text
    {
        next->ok = false;
    }
    if (next->ok)
    {
        next->regions = synth.getNumRegions();
        next->keys = keymap::scan(play, ariaProgram.defines);
        next->model = std::move(screen);
    }
    if (auto* m = next->model.get())
    {
        m->chain->prepare(rate, maxBlock);
        // A project's saved values for this instrument's controls
        const auto saved = juce::StringArray::fromTokens(source.controls, " ", "");
        if ((size_t) saved.size() == m->elements.size() * 2)
            for (int i = 0; i < (int) m->elements.size(); ++i)
                if (m->elements[(size_t) i].interactive())
                    for (int axis = 0; axis < (m->elements[(size_t) i].kind == instui::Kind::xypad ? 2 : 1); ++axis)
                        m->set(i, axis, guard::number(saved[i * 2 + axis]));
        next->sent.assign(m->targets.size(), -1.0f);
    }
    return next;
}

juce::String controlValues(const instui::Model& model)
{
    juce::StringArray values;
    for (int i = 0; i < (int) model.elements.size(); ++i)
        for (int axis = 0; axis < 2; ++axis)
            values.add(juce::String(model.get(i, axis), 6));
    return values.joinIntoString(" ");
}

// ---------------------------------------------------------------- Player

Player::Player()
{
    key69.fill(440.0f); // until the first setTuning: equal temperament
    forgetNotes();
}

void Player::forgetNotes()
{
    sounding.fill(-1);
    heldCents.fill(-1.0);
    freewheeling = false;
}

void Player::silence(Instrument& in)
{
    in.synth.allSoundOff();
    sounding.fill(-1);
    heldCents.fill(-1.0);
    if (in.model != nullptr)
        in.model->chain->reset();
}

void Player::prepare(Instrument& in, double rate, int block, const Common& common)
{
    maxBlock = block;
    in.synth.setSampleRate((float) rate);
    in.synth.setSamplesPerBlock(maxBlock);
    for (auto* s : { &panSm, &widthSm, &gainSm })
        s->reset(rate, 0.02);
    panSm.setCurrentAndTargetValue(common.pan);
    widthSm.setCurrentAndTargetValue(common.width);
    gainSm.setCurrentAndTargetValue(juce::Decibels::decibelsToGain(common.outputDb, -48.0f));
    if (in.model != nullptr)
        in.model->chain->prepare(rate, maxBlock);
}

void Player::setTuning(Instrument& in, const tuning::Settings& t)
{
    in.synth.loadScalaString(t.sclText().toStdString());
    // The steps are the same from every root, so moving it later needs no new scale, only another key to start from
    auto from = t;
    for (int r = 0; r < 12; ++r)
    {
        from.root = r;
        key69[(size_t) r] = (float) from.key69Frequency();
    }
    rootNow = -1;
    a4Shift = 1200.0 * std::log2(t.a4 / 440.0);
    chordSeventh = t.harmonicSeventh;
    chordMode = t.mode == tuning::chord;
}

void Player::setFreewheeling(Instrument& in, bool on)
{
    if (on == freewheeling)
        return;
    freewheeling = on;
    on ? in.synth.enableFreeWheeling() : in.synth.disableFreeWheeling();
}

void Player::process(Instrument& in, juce::AudioBuffer<float>& buffer, const juce::MidiBuffer& midi, const Common& common)
{
    // sfizz and the effects take up to the block size they were told; a longer block goes through in parts
    const int n = buffer.getNumSamples();
    for (int pos = 0; pos < n; pos += maxBlock)
    {
        juce::AudioBuffer<float> part(buffer.getArrayOfWritePointers(), buffer.getNumChannels(), pos, std::min(maxBlock, n - pos));
        render(in, part, midi, pos, pos + maxBlock >= n, common);
    }
}

void Player::render(Instrument& in, juce::AudioBuffer<float>& buffer, const juce::MidiBuffer& midi, int from, bool last, const Common& common)
{
    const int n = buffer.getNumSamples();
    auto& synth = in.synth;
    auto& sent = in.sent;
    auto* model = in.model.get();

    // What the controls move inside the sound reaches sfizz as controllers, before this block's notes
    for (size_t t = 0; t < sent.size(); ++t)
        if (const float v = model->ccValue((int) t); v != sent[t])
        {
            synth.hdcc(0, model->targets[t].cc, v);
            sent[t] = v;
        }

    // The tuning's root, for the notes that start from now on; sfizz fixes a note's pitch when it starts
    if (const int root = chordMode ? 0 : juce::jlimit(0, 11, common.root); root != rootNow)
    {
        rootNow = root;
        synth.setScalaRootKey(60 + root);
        synth.setTuningFrequency(key69[(size_t) root]);
    }

    const int transpose = common.transpose;
    const float sense = common.velocity;
    for (const auto m : midi)
    {
        // The part's own messages; what lies outside the block goes to its ends
        if ((m.samplePosition < from && from > 0) || (m.samplePosition >= from + n && !last))
            continue;
        const auto& msg = m.getMessage();
        const int at = juce::jlimit(0, n - 1, m.samplePosition - from);
        if (msg.isNoteOn())
        {
            // A note keeps the key it started on, so it stops even if Transpose moved meanwhile
            const int note = msg.getNoteNumber(), key = juce::jlimit(0, 127, note + transpose);
            if (sounding[(size_t) note] >= 0)
            {
                synth.hdNoteOff(at, sounding[(size_t) note], 0.0f);
                heldCents[(size_t) sounding[(size_t) note]] = -1.0;
            }
            sounding[(size_t) note] = key;
            if (chordMode)
            {
                // Tuned justly against the lowest note held, as that note sounds; alone, equal temperament.
                // sfizz fixes a note's pitch when it starts, so moving the reference here leaves the others alone.
                int low = -1;
                for (int k = 0; k < 128 && low < 0; ++k)
                    if (heldCents[(size_t) k] >= 0.0)
                        low = k;
                const double target = low < 0 ? 100.0 * key + a4Shift
                                              : heldCents[(size_t) low] + tuning::justInterval(key - low, chordSeventh);
                heldCents[(size_t) key] = target;
                synth.setTuningFrequency((float) (440.0 * std::pow(2.0, (target - 100.0 * key) / 1200.0)));
            }
            synth.hdNoteOn(at, key, 1.0f - sense * (1.0f - msg.getFloatVelocity()));
        }
        else if (msg.isNoteOff())
        {
            const int note = msg.getNoteNumber();
            if (sounding[(size_t) note] >= 0)
            {
                synth.hdNoteOff(at, sounding[(size_t) note], msg.getFloatVelocity());
                heldCents[(size_t) sounding[(size_t) note]] = -1.0;
            }
            sounding[(size_t) note] = -1;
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
            program = bankSelect * 128 + msg.getProgramChangeNumber();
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

    float* out[2] = { buffer.getWritePointer(0), buffer.getWritePointer(1) };
    synth.renderBlock(out, (size_t) n, 1);
    if (model != nullptr)
        model->chain->process(buffer, n);
    // Width narrows the two sides towards their middle; Pan then turns one side down (a balance)
    panSm.setTargetValue(common.pan);
    widthSm.setTargetValue(common.width);
    gainSm.setTargetValue(juce::Decibels::decibelsToGain(common.outputDb, -48.0f));
    for (int i = 0; i < n; ++i)
    {
        const float w = widthSm.getNextValue(), p = panSm.getNextValue(), g = gainSm.getNextValue();
        const float mid = 0.5f * (out[0][i] + out[1][i]), side = 0.5f * (out[0][i] - out[1][i]) * w;
        out[0][i] = (mid + side) * g * std::min(1.0f, 1.0f - p);
        out[1][i] = (mid - side) * g * std::min(1.0f, 1.0f + p);
    }
}

} // namespace sampler
