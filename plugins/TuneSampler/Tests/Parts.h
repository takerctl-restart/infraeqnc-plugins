#pragma once
// TuneSampler's parts for the part map (shared/Tests/PartMap.h). Reads the editor's layout through
// `friend struct PartMapAccess`. What an instrument brings itself (its screen's controls) differs with each
// instrument, so its screen is one part, and one control stands for all in the list.
#include "../Source/PluginEditor.h"
#include "../../../shared/Tests/PartMap.h"

struct PartMapAccess
{
    static void showTab (SamplerEditor& ed, int tab) { ed.tabs.choose (tab); ed.timerCallback(); }
    static void showLibraryFolder (SamplerEditor& ed, const juce::File& dir)
    {
        ed.libraryPanel.library.addFolder (dir);
        ed.libraryPanel.source = 2;
        ed.libraryPanel.refresh (ed.proc.instrumentFile());
    }

    static std::vector<ix::partmap::Part> collect (SamplerEditor& ed)
    {
        using ix::partmap::Part;
        using ix::partmap::boxOf;
        using ix::partmap::textBox;
        auto U = [] (const char* s) { return juce::String::fromUTF8 (s); };
        std::vector<Part> parts;
        auto comp = [&] (juce::Component& c, const juce::String& key, const juce::String& name, const juce::String& code, bool area = false)
        {
            bool shown = true;   // visible all the way up to the editor (the editor itself is not on screen)
            for (auto* x = &c; x != nullptr && x != &ed; x = x->getParentComponent()) shown = shown && x->isVisible();
            if (shown) parts.push_back ({ key, boxOf (c, ed), area, &c, name, code });
        };
        auto drawn = [&] (const juce::String& key, juce::Rectangle<float> box, const juce::String& name, const juce::String& code, bool area = false)
        {
            parts.push_back ({ key, box, area, nullptr, name, code });
        };
        const juce::FontOptions title (12.0f, juce::Font::bold);

        ix::partmap::addHeader (parts, ed.header, "TuneSampler", "SamplerEditor::header");

        // ---- instrument bar
        const juce::String e = "SamplerEditor::";
        const auto bar = ed.instrumentBar.toFloat();
        drawn ("bar", bar, U (u8"音源の欄"), e + "instrumentBar", true);
        drawn ("bar:name", textBox (bar.reduced (12.0f, 3.0f).withHeight (18.0f), ed.shownName, juce::FontOptions (15.0f, juce::Font::bold)),
               U (u8"音源の名前"), e + "shownName");
        drawn ("bar:info", textBox (bar.reduced (12.0f, 3.0f).withTrimmedTop (18.0f), ed.shownInfo, juce::FontOptions ("Yu Gothic UI", 11.5f, juce::Font::plain)),
               U (u8"音源の形式と音の数（読み込み中もここに出る）"), e + "shownInfo");
        comp (ed.presetButton, "bar:preset", U (u8"音色の選択（SoundFont だけ）"), e + "presetButton");
        comp (ed.starButton, "bar:star", U (u8"お気に入りの星"), e + "starButton");
        comp (ed.prevButton, "bar:previous", U (u8"前の音源"), e + "prevButton");
        comp (ed.nextButton, "bar:next", U (u8"次の音源"), e + "nextButton");
        comp (ed.openButton, "bar:open", U (u8"音源を開く（Open...）"), e + "openButton");

        // ---- tabs
        comp (ed.tabs, "tabs", U (u8"タブの段"), e + "tabs (TabBar)", true);
        const juce::String tabKey[] = { "tab:instrument", "tab:tuning", "tab:library" };
        for (int i = 0; i < 3; ++i)
            drawn (tabKey[i], (ed.tabs.tabArea (i) + ed.tabs.getPosition()).toFloat(), ed.tabs.names[i] + U (u8" のタブ"), e + "tabs (" + ed.tabs.names[i] + ")");
        comp (ed.ownButton, "screen:own", U (u8"作者の画面に切り替える（Screen）"), e + "ownButton");
        comp (ed.listButton, "screen:list", U (u8"つまみの一覧に切り替える（List）"), e + "listButton");

        // ---- Instrument
        if (ed.tabs.current() == 0)
        {
            auto& sv = ed.screenView;
            if (ed.hasScreen && sv.rows != nullptr)
            {
                comp (sv, "list", U (u8"音源のつまみの一覧"), "InstrumentScreen::rows", true);
                if (auto* rows = sv.scroller.getViewedComponent(); rows != nullptr && rows->getNumChildComponents() > 0)
                    comp (*rows->getChildComponent (0), "list:control", U (u8"音源のつまみ（名前、つまみ、値。ほかのつまみも同じ番号）"), "InstrumentScreen::widgets");
                if (auto& side = sv.scroller.getVerticalScrollBar(); side.isVisible())
                    comp (side, "list:scroll", U (u8"一覧のスクロールバー"), "InstrumentScreen::scroller");
            }
            else if (ed.hasScreen)
                comp (sv, "screen", U (u8"作者の画面（中の部品は音源ごとに違う）"), "InstrumentScreen::aria, canvas");
            else
                drawn ("card", ed.instrumentCard.toFloat(), U (u8"音源の名前の札（画面もつまみもない音源）"), e + "instrumentCard");
            drawn ("common", ed.commonArea.toFloat(), U (u8"どの音源にも共通のつまみの欄"), e + "commonArea", true);
            drawn ("common:voice", textBox (ed.voiceTitle.toFloat(), "Voice", title, juce::Justification::centred), U (u8"見出し Voice"), e + "voiceTitle");
            drawn ("common:output", textBox (ed.outputTitle.toFloat(), "Output", title, juce::Justification::centred), U (u8"見出し Output"), e + "outputTitle");
            for (auto& k : ed.knobs)
            {
                const auto name = k->label.getText();
                parts.push_back ({ "knob:" + name.toLowerCase(), boxOf (k->label, ed).getUnion (boxOf (k->slider, ed)), false, &k->slider,
                                   name + U (u8" のつまみ"), e + "knobs (" + name.toLowerCase() + ")" });
            }
        }

        // ---- Tuning
        if (ed.tabs.current() == 1)
        {
            auto& t = ed.tuningPanel;
            const juce::String c = "TuningPanel::";
            const auto o = t.getPosition().toFloat();
            comp (t, "tuning", U (u8"Tuning タブの中身"), e + "tuningPanel (TuningPanel)", true);
            drawn ("tuning:listTitle", textBox (t.listTitle.toFloat() + o, "Tunings", title), U (u8"見出し Tunings"), c + "listTitle");
            comp (t.list, "tuning:list", U (u8"音律の一覧（Factory と自作の User）"), c + "list");
            comp (t.saveButton, "tuning:save", U (u8"音律の保存（Save）"), c + "saveButton");
            comp (t.deleteButton, "tuning:delete", U (u8"音律の削除（Delete）"), c + "deleteButton");
            comp (t.folderButton, "tuning:folder", U (u8"保存先のフォルダー（Folder）"), c + "folderButton");
            const char* mode[] = { "Scale", "EDO", "Scala", "Chord" };
            for (int i = 0; i < 4; ++i)
                comp (t.modeButtons[i], "tuning:mode:" + juce::String (mode[i]).toLowerCase(), juce::String (mode[i]) + U (u8" のボタン"), c + "modeButtons[" + juce::String (i) + "]");
            parts.push_back ({ "tuning:root", boxOf (t.rootBox, ed).getUnion (textBox (boxOf (t.rootLabel, ed), "Root", title, juce::Justification::centredRight)), false, &t.rootBox, U (u8"Root の選択"), c + "rootBox" });
            parts.push_back ({ "tuning:a4", boxOf (t.a4Slider, ed).getUnion (textBox (boxOf (t.a4Label, ed), "A4", title, juce::Justification::centredRight)), false, &t.a4Slider, U (u8"A4 の高さ"), c + "a4Slider" });
            comp (t.bars, "tuning:cents", U (u8"12 音の上げ下げ（Scale）"), c + "bars (CentsBars)");
            if (t.stepsSlider.isVisible())
                parts.push_back ({ "tuning:steps", boxOf (t.stepsSlider, ed).getUnion (textBox (boxOf (t.stepsLabel, ed), "Steps", title, juce::Justification::centredRight)), false, &t.stepsSlider, U (u8"分割の数 Steps（EDO）"), c + "stepsSlider" });
            comp (t.sclButton, "tuning:openScl", U (u8".scl ファイルを開く（Scala）"), c + "sclButton");
            comp (t.seventhButton, "tuning:seventh", U (u8"7th as 7/4 のスイッチ（Chord）"), c + "seventhButton");
            if (t.shown.mode != tuning::scale)
                drawn ("tuning:words", (t.note.toFloat() + o).withHeight (44.0f).withWidth (560.0f), U (u8"選んだ方式の説明や数値"), c + "paint, note");
            drawn ("tuning:ruler", t.ruler.toFloat() + o, U (u8"1 オクターブの音の並び（灰色は平均律、橙色は今の音律）"), c + "ruler");
        }

        // ---- Library
        if (ed.tabs.current() == 2)
        {
            auto& l = ed.libraryPanel;
            const juce::String c = "LibraryPanel::";
            const auto o = l.getPosition().toFloat();
            comp (l, "library", U (u8"Library タブの中身"), e + "libraryPanel (LibraryPanel)", true);
            drawn ("library:sourceTitle", textBox (l.sourceTitle.toFloat() + o, "Library", title), U (u8"見出し Library"), c + "sourceTitle");
            comp (l.sourceList, "library:sources", U (u8"お気に入り、最近使った音源、登録したフォルダー"), c + "sourceList");
            comp (l.addButton, "library:add", U (u8"フォルダーの登録（Add Folder）"), c + "addButton");
            comp (l.removeButton, "library:remove", U (u8"フォルダーの登録を外す（Remove）"), c + "removeButton");
            drawn ("library:fileTitle", (l.fileTitle.toFloat() + o).withWidth (360.0f), U (u8"選んだフォルダーの場所"), c + "fileTitle");
            comp (l.fileList, "library:files", U (u8"音源の一覧（星、名前、バンクかフォルダー）"), c + "fileList");
        }

        // ---- keyboard
        drawn ("keys:band", ed.keyBand.toFloat(), U (u8"鍵の種類の帯（橙色は鳴る鍵、青は奏法を切り替える鍵）"), e + "keyBand");
        comp (ed.keyboard, "keys", U (u8"鍵盤"), e + "keyboard");

        ix::partmap::addUnlisted (ed, parts);
        return parts;
    }
};
