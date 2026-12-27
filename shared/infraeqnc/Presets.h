// Presets for any plugin of the family: the factory ones it brings, the user's own as one XML file each in
// Documents\<plugin>\Presets, and the list that shows both.
#pragma once

#include "InfraeqncLookAndFeel.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <functional>
#include <vector>

struct PartMapAccess;

namespace ix
{
struct FactoryPreset
{
    const char* name;
    std::vector<std::pair<const char*, float>> settings; // plain values; everything else stays at its default
};

class PresetManager
{
public:
    // leaveAlone: parameters that belong to the place the plugin sits in rather than to its sound (Mix on a send
    // track); presets neither load nor change them
    PresetManager (juce::AudioProcessorValueTreeState& s, juce::String plugin, std::vector<FactoryPreset> presets,
                   juce::StringArray leaveAlone = {})
        : state (s), pluginName (std::move (plugin)), factory (std::move (presets)), kept (std::move (leaveAlone)) {}

    juce::File folder() const
    {
        return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile (pluginName).getChildFile ("Presets");
    }

    int numFactory() const { return (int) factory.size(); }
    juce::String factoryName (int i) const { return juce::isPositiveAndBelow (i, numFactory()) ? juce::String (factory[(size_t) i].name) : juce::String(); }
    bool isFactoryName (const juce::String& name) const
    {
        for (const auto& f : factory)
            if (name.equalsIgnoreCase (f.name)) return true;
        return false;
    }

    // User presets on disk, sorted by name. Rescans the folder.
    juce::StringArray userNames() const
    {
        juce::StringArray names;
        for (const auto& f : folder().findChildFiles (juce::File::findFiles, false, "*.xml"))
            names.add (f.getFileNameWithoutExtension());
        names.sortNatural();
        return names;
    }
    bool userExists (const juce::String& name) const { return fileFor (name).existsAsFile(); }

    void loadFactory (int i)
    {
        if (! juce::isPositiveAndBelow (i, numFactory())) return;
        const auto& f = factory[(size_t) i];
        apply ([&f] (const juce::String& id, float standard)
        {
            for (const auto& s : f.settings)
                if (id == s.first) return s.second;
            return standard;
        });
        setCurrentName (f.name);
    }

    bool loadUser (const juce::String& name)
    {
        const auto xml = juce::XmlDocument::parse (fileFor (name));
        if (xml == nullptr || ! xml->hasTagName (state.state.getType())) return false;
        const auto tree = juce::ValueTree::fromXml (*xml);
        // Parameters missing from an older preset go back to their defaults
        apply ([&tree] (const juce::String& id, float standard)
        {
            const auto child = tree.getChildWithProperty ("id", id);
            return child.isValid() && child.hasProperty ("value") ? (float) child.getProperty ("value") : standard;
        });
        setCurrentName (fileFor (name).getFileNameWithoutExtension());
        return true;
    }

    bool saveUser (const juce::String& name)
    {
        const auto file = fileFor (name);
        if (! folder().createDirectory()) return false;
        auto tree = state.copyState();
        tree.setProperty ("presetName", file.getFileNameWithoutExtension(), nullptr);
        const auto xml = tree.createXml();
        if (xml == nullptr || ! xml->writeTo (file)) return false;
        setCurrentName (file.getFileNameWithoutExtension());
        return true;
    }

    bool deleteUser (const juce::String& name)
    {
        const bool ok = fileFor (name).deleteFile();
        if (ok && currentName() == name) setCurrentName ({});
        return ok;
    }

    // Name of the preset loaded last; stored with the plugin state
    // (through copyState, which waits for a host that is restoring the state on another thread)
    juce::String currentName() const { return state.copyState().getProperty ("presetName").toString(); }
    void setCurrentName (const juce::String& name) { state.state.setProperty ("presetName", name, nullptr); }

private:
    juce::File fileFor (const juce::String& name) const
    {
        // Windows keeps these names for devices, with any extension
        static const juce::StringArray devices { "CON", "PRN", "AUX", "NUL", "COM1", "COM2", "COM3", "COM4", "COM5", "COM6", "COM7", "COM8", "COM9",
                                                 "LPT1", "LPT2", "LPT3", "LPT4", "LPT5", "LPT6", "LPT7", "LPT8", "LPT9" };
        auto legal = juce::File::createLegalFileName (name.trim());
        if (devices.contains (legal.upToFirstOccurrenceOf (".", false, false).trim(), true)) legal << "_";
        return folder().getChildFile (legal + ".xml");
    }

    void apply (const std::function<float (const juce::String&, float)>& valueOf)
    {
        for (auto* p : state.processor.getParameters())
            if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (p))
            {
                if (kept.contains (rp->getParameterID())) continue;
                const float standard = rp->convertFrom0to1 (rp->getDefaultValue());
                const float read = valueOf (rp->getParameterID(), standard);
                const auto& range = rp->getNormalisableRange();
                const float v = std::isfinite (read) ? juce::jlimit (range.start, range.end, read) : standard; // files can be damaged
                rp->beginChangeGesture();
                rp->setValueNotifyingHost (rp->convertTo0to1 (v));
                rp->endChangeGesture();
            }
    }

    juce::AudioProcessorValueTreeState& state;
    juce::String pluginName;
    std::vector<FactoryPreset> factory;
    juce::StringArray kept;
};

// Both kinds in one list, a click loads one; Save, Delete and a button that opens the folder sit under it
class PresetPanel : public juce::Component, private juce::ListBoxModel
{
public:
    // loadFactory goes through the processor, so that the host's program number follows
    PresetPanel (PresetManager& m, std::function<void (int)> loadFactory) : presets (m), load (std::move (loadFactory))
    {
        list.setRowHeight (22);
        list.setColour (juce::ListBox::backgroundColourId, colour::display);
        list.setColour (juce::ListBox::outlineColourId, juce::Colours::transparentBlack);
        list.getViewport()->setScrollBarThickness (8);
        saveButton.onClick = [this] { save(); };
        deleteButton.onClick = [this] { remove(); };
        folderButton.onClick = [this] { presets.folder().createDirectory(); presets.folder().startAsProcess(); };
        list.setTooltip (tip());
        saveButton.setTooltip (utf8 (u8"今の設定をプリセットとして保存します"));
        deleteButton.setTooltip (utf8 (u8"選んでいる自作のプリセットを消します"));
        folderButton.setTooltip (utf8 (u8"プリセットの保存先のフォルダーを開きます"));
        for (juce::Component* c : { (juce::Component*) &list, (juce::Component*) &saveButton, (juce::Component*) &deleteButton,
                                    (juce::Component*) &folderButton })
            addAndMakeVisible (c);
        refresh();
    }

    // A window left open would outlive the plugin's own
    ~PresetPanel() override { delete open.getComponent(); }

    void resized() override
    {
        auto r = getLocalBounds();
        auto buttons = r.removeFromBottom (26);
        r.removeFromBottom (6);
        list.setBounds (r);
        const int w = (buttons.getWidth() - 8) / 3;
        saveButton.setBounds (buttons.removeFromLeft (w));
        buttons.removeFromLeft (4);
        deleteButton.setBounds (buttons.removeFromLeft (w));
        buttons.removeFromLeft (4);
        folderButton.setBounds (buttons);
    }

    void refresh()
    {
        rows.clear();
        rows.push_back ({ "Factory", true });
        for (int i = 0; i < presets.numFactory(); ++i) rows.push_back ({ presets.factoryName (i), false, i });
        const auto users = presets.userNames();
        if (! users.isEmpty()) rows.push_back ({ "User", true });
        for (const auto& n : users) rows.push_back ({ n });
        list.updateContent();

        shownName = presets.currentName();
        int selected = -1;
        for (int i = 0; i < (int) rows.size(); ++i)
            if (! rows[(size_t) i].heading && rows[(size_t) i].name == shownName && selected < 0) selected = i;
        if (selected >= 0) list.selectRow (selected, true, true);
        else list.deselectAllRows();
        deleteButton.setEnabled (selected >= 0 && rows[(size_t) selected].factory < 0);
        list.repaint();
    }

    // For the editor's timer: the host can change the program or the whole state
    void follow() { if (presets.currentName() != shownName) refresh(); }

private:
    friend struct ::PartMapAccess; // the snapshot tools' part maps read the layout
    struct Row { juce::String name; bool heading = false; int factory = -1; };

    static juce::String utf8 (const char* s) { return juce::String (juce::CharPointer_UTF8 (s)); }
    static juce::String tip() { return utf8 (u8"最初から入っているプリセットと、自分で保存したプリセットです"); }

    int getNumRows() override { return (int) rows.size(); }
    juce::String getTooltipForRow (int) override { return tip(); }

    void paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool selected) override
    {
        if (! juce::isPositiveAndBelow (row, (int) rows.size())) return;
        const auto& r = rows[(size_t) row];
        if (r.heading)
        {
            g.setColour (juce::Colour (0xff6f7276));
            g.setFont (juce::FontOptions (11.0f));
            g.drawText (r.name, 10, 0, width - 14, height, juce::Justification::bottomLeft);
            return;
        }
        if (selected) { g.setColour (colour::text); g.fillRect (0, 0, width, height); }
        g.setColour (selected ? colour::display : colour::text);
        g.setFont (juce::FontOptions (13.0f));
        g.drawText (r.name, 10, 0, width - 14, height, juce::Justification::centredLeft, true);
    }

    void listBoxItemClicked (int row, const juce::MouseEvent&) override
    {
        if (juce::isPositiveAndBelow (row, (int) rows.size()) && ! rows[(size_t) row].heading)
        {
            const auto r = rows[(size_t) row];
            if (r.factory >= 0) load (r.factory);
            else presets.loadUser (r.name);
        }
        refresh(); // a heading is not a preset: the selection stays on the loaded one
    }

    // One window at a time, closed together with the panel. The answer is the number of the button, 0 for Cancel.
    // `more` can add to the window before it opens; `answer` gets it back while it still exists.
    void ask (const juce::String& title, const juce::String& text, const juce::StringArray& buttons,
              std::function<void (int, juce::AlertWindow&)> answer = {}, const std::function<void (juce::AlertWindow&)>& more = {})
    {
        delete open.getComponent();
        auto* w = new juce::AlertWindow (title, text, juce::MessageBoxIconType::NoIcon, this);
        open = w;
        if (more) more (*w);
        for (int i = 0; i < buttons.size(); ++i)
            w->addButton (buttons[i], buttons[i] == "Cancel" ? 0 : i + 1,
                          i == 0 ? juce::KeyPress (juce::KeyPress::returnKey) : juce::KeyPress (juce::KeyPress::escapeKey));
        juce::Component::SafePointer<juce::AlertWindow> safe (w);
        juce::Component::SafePointer<PresetPanel> panel (this);
        w->enterModalState (true, juce::ModalCallbackFunction::create ([safe, panel, answer] (int result)
        {
            if (safe != nullptr && panel != nullptr && answer) answer (result, *safe);
        }), true);
    }

    // Once the window that is answering has gone
    void afterwards (std::function<void (PresetPanel&)> f)
    {
        juce::Component::SafePointer<PresetPanel> panel (this);
        juce::MessageManager::callAsync ([panel, f] { if (panel != nullptr) f (*panel); });
    }

    void save()
    {
        const auto current = presets.currentName();
        ask ("Save preset", "Preset name", { "Save", "Cancel" }, [this] (int result, juce::AlertWindow& w)
        {
            const auto name = juce::File::createLegalFileName (w.getTextEditorContents ("name").trim());
            if (result == 1 && name.isNotEmpty())
                afterwards ([name] (PresetPanel& p) { p.saveAs (name); });
        }, [&] (juce::AlertWindow& w) { w.addTextEditor ("name", presets.isFactoryName (current) ? juce::String() : current); });
    }

    void saveAs (const juce::String& name)
    {
        if (presets.isFactoryName (name))
            ask ("Save preset", "\"" + name + "\" is a factory preset name. Choose another name.", { "OK" });
        else if (presets.userExists (name))
            ask ("Save preset", "\"" + name + "\" already exists. Overwrite it?", { "Overwrite", "Cancel" }, [this, name] (int result, juce::AlertWindow&)
            {
                if (result == 1)
                    afterwards ([name] (PresetPanel& p) { p.write (name); });
            });
        else
            write (name);
    }

    void write (const juce::String& name)
    {
        if (! presets.saveUser (name))
            ask ("Save preset", "Could not write to " + presets.folder().getFullPathName(), { "OK" });
        refresh();
    }

    void remove()
    {
        const auto name = presets.currentName();
        if (name.isEmpty() || presets.isFactoryName (name) || ! presets.userExists (name)) return;
        ask ("Delete preset", "Delete \"" + name + "\"? The file is removed from " + presets.folder().getFullPathName() + ".", { "Delete", "Cancel" },
             [this, name] (int result, juce::AlertWindow&)
             {
                 if (result != 1) return;
                 presets.deleteUser (name);
                 refresh();
             });
    }

    juce::Component::SafePointer<juce::AlertWindow> open;
    PresetManager& presets;
    std::function<void (int)> load;
    juce::ListBox list { "Presets", this };
    juce::TextButton saveButton { "Save" }, deleteButton { "Delete" }, folderButton { "Folder" };
    std::vector<Row> rows;
    juce::String shownName;
};
} // namespace ix
