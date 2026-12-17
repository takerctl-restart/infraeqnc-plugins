#include "PresetManager.h"
#include "PluginProcessor.h"

namespace {

const juce::Identifier kPresetProperty { "presetName" };
constexpr const char* kExtension = ".xml";

struct Setting
{
    const char* id;
    float value;
};

struct Factory
{
    const char* name;
    std::vector<Setting> settings; // everything else stays at its default
};

const std::vector<Factory>& factories()
{
    static const std::vector<Factory> list {
        { "Default", {} },
        { "Backing", { { ParamId::width, 0.6f } } },
        { "Lead",
          { { ParamId::gain, 42.0f }, { ParamId::lead, 8.0f }, { ParamId::leadFreq, 2000.0f },
            { ParamId::width, 0.2f }, { ParamId::output, -6.0f } } },
    };
    return list;
}

} // namespace

PresetManager::PresetManager(juce::AudioProcessorValueTreeState& s) : state(s) {}

juce::File PresetManager::folder()
{
    return juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("ClearDrive").getChildFile("Presets");
}

int PresetManager::numFactory() const { return (int) factories().size(); }

juce::String PresetManager::factoryName(int index) const
{
    return juce::isPositiveAndBelow(index, numFactory()) ? juce::String(factories()[(size_t) index].name) : juce::String();
}

bool PresetManager::isFactoryName(const juce::String& name) const
{
    for (const auto& f : factories())
        if (name.equalsIgnoreCase(f.name))
            return true;
    return false;
}

juce::StringArray PresetManager::userNames() const
{
    juce::StringArray names;
    for (const auto& f : folder().findChildFiles(juce::File::findFiles, false, juce::String("*") + kExtension))
        names.add(f.getFileNameWithoutExtension());
    names.sortNatural();
    return names;
}

juce::File PresetManager::fileFor(const juce::String& name) const
{
    return folder().getChildFile(juce::File::createLegalFileName(name.trim()) + kExtension);
}

bool PresetManager::userExists(const juce::String& name) const { return fileFor(name).existsAsFile(); }

void PresetManager::setParam(const juce::String& id, float value)
{
    if (auto* p = state.getParameter(id))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost(p->convertTo0to1(value));
        p->endChangeGesture();
    }
}

void PresetManager::loadFactory(int index)
{
    if (!juce::isPositiveAndBelow(index, numFactory()))
        return;
    const auto& f = factories()[(size_t) index];
    for (auto* p : state.processor.getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*>(p))
        {
            float value = rp->convertFrom0to1(rp->getDefaultValue());
            for (const auto& s : f.settings)
                if (rp->getParameterID() == s.id)
                    value = s.value;
            setParam(rp->getParameterID(), value);
        }
    setCurrentName(f.name);
}

bool PresetManager::loadUser(const juce::String& name)
{
    const auto xml = juce::XmlDocument::parse(fileFor(name));
    if (xml == nullptr || !xml->hasTagName(state.state.getType()))
        return false;
    const auto tree = juce::ValueTree::fromXml(*xml);
    // Parameters missing from an older preset go back to their defaults.
    for (auto* p : state.processor.getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*>(p))
        {
            float value = rp->convertFrom0to1(rp->getDefaultValue());
            const auto child = tree.getChildWithProperty("id", rp->getParameterID());
            if (child.isValid() && child.hasProperty("value"))
                value = (float) child.getProperty("value");
            setParam(rp->getParameterID(), value);
        }
    setCurrentName(fileFor(name).getFileNameWithoutExtension());
    return true;
}

bool PresetManager::saveUser(const juce::String& name)
{
    const auto file = fileFor(name);
    if (!folder().createDirectory())
        return false;
    setCurrentName(file.getFileNameWithoutExtension());
    const auto xml = state.copyState().createXml();
    return xml != nullptr && xml->writeTo(file);
}

bool PresetManager::deleteUser(const juce::String& name)
{
    const bool ok = fileFor(name).deleteFile();
    if (ok && currentName() == name)
        setCurrentName({});
    return ok;
}

juce::String PresetManager::currentName() const { return state.state.getProperty(kPresetProperty).toString(); }

void PresetManager::setCurrentName(const juce::String& name) { state.state.setProperty(kPresetProperty, name, nullptr); }
