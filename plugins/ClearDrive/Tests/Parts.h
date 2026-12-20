#pragma once
// ClearDrive's parts for the part map (shared/Tests/PartMap.h). Reads the editor's layout through
// `friend struct PartMapAccess`; the boxes follow the same geometry the editor paints with.
#include "../Source/PluginEditor.h"
#include "../../../shared/Tests/PartMap.h"

struct PartMapAccess
{
    static std::vector<ix::partmap::Part> collect (ClearDriveEditor& ed)
    {
        using ix::partmap::Part;
        auto U = [] (const char* s) { return juce::String::fromUTF8 (s); };
        std::vector<Part> parts;
        auto comp = [&] (juce::Component& c, const juce::String& key, const char* name, const juce::String& code, bool area = false)
        {
            parts.push_back ({ key, ix::partmap::boxOf (c, ed), area, &c, U (name), code });
        };
        auto drawn = [&] (const juce::String& key, juce::Rectangle<float> box, const char* name, const juce::String& code, bool area = false)
        {
            parts.push_back ({ key, box, area, nullptr, U (name), code });
        };

        ix::partmap::addHeader (parts, ed.header, "ClearDrive", "ClearDriveEditor::header");

        // ---- the graph
        auto& tv = ed.toneView;
        const auto o = tv.getPosition().toFloat();
        const auto G = tv.geo();
        auto in = [&] (juce::Rectangle<float> r) { return r + o; };
        comp (tv, "tone", u8"グラフ全体（灰色は出てくる音のスペクトル）", "ClearDriveEditor::toneView (ToneView)", true);
        drawn ("tone:toneArea", in ({ G.left, G.toneTop, G.right - G.left, G.toneBottom - G.toneTop }),
               u8"音色のグラフ（白い線）", "ToneView::paint, Geo::toneTop..toneBottom, curve", true);
        drawn ("tone:driveArea", in ({ G.left, G.driveTop, G.right - G.left, G.driveBottom - G.driveTop }),
               u8"歪みのグラフ（桃色の帯）", "ToneView::paint, Geo::driveTop..driveBottom", true);
        const juce::FontOptions axisFont (11.0f), titleFont (12.0f, juce::Font::bold);
        using ix::partmap::textBox;
        drawn ("tone:toneTitle", in (textBox ({ G.left + 4.0f, G.toneTop - 2.0f, 100.0f, 14.0f }, "Tone (dB)", axisFont)), u8"「Tone (dB)」の文字", "ToneView::paint \"Tone (dB)\"");
        drawn ("tone:driveTitle", in (textBox ({ G.left + 4.0f, G.driveTop - 20.0f, 100.0f, 14.0f }, "Drive (dB)", axisFont)), u8"「Drive (dB)」の文字", "ToneView::paint \"Drive (dB)\"");
        drawn ("tone:dbScale", in ({ 4.0f, G.yTone (12) - 7.0f, G.left - 10.0f, G.yTone (-12) - G.yTone (12) + 14.0f }),
               u8"音色の dB の目盛り（+12〜−12）", "ToneView::paint, Geo::yTone");
        drawn ("tone:freqScale", in ({ G.left, G.driveBottom + 6.0f, G.right - G.left, 14.0f }),
               u8"周波数の目盛り（50〜10k）", "ToneView::paint, Geo::x");

        using Item = ToneView::Item;
        const std::pair<Item, std::array<const char*, 3>> points[] = {
            { Item::Tight,    { "tone:Tight",    u8"Tight の点（低音を削るハイパス）", "ToneView::Item::Tight (tight)" } },
            { Item::Mud,      { "tone:Mud",      u8"Mud の点（300 Hz）", "ToneView::Item::Mud (mud)" } },
            { Item::Lead,     { "tone:Lead",     u8"Lead の点（持ち上げる中心と量）", "ToneView::Item::Lead (lead, leadFreq)" } },
            { Item::Presence, { "tone:Presence", u8"Presence の点（4 kHz）", "ToneView::Item::Presence (presence)" } },
            { Item::HiCut,    { "tone:HiCut",    u8"Hi-Cut の点（高音を削る）", "ToneView::Item::HiCut (hiCut)" } },
            { Item::Air,      { "tone:Air",      u8"Air の点（12 kHz より上）", "ToneView::Item::Air (air)" } },
        };
        for (const auto& [item, t] : points)
            drawn (t[0], in (juce::Rectangle<float> (18.0f, 18.0f).withCentre (tv.pointOf (item, G))), t[1], t[2]);

        const float gy = G.yDrive (tv.shown.gainDb);
        drawn ("tone:gainLine", in ({ G.left, gy - 18.0f, G.right - G.left, 23.0f }), u8"Gain の線（歪ませる量の基準）",
               "ToneView::Item::Gain (gain), paint: dashed line and \"Gain\"");
        drawn ("tone:gainValue", in ({ G.left - 36.0f, gy - 8.0f, 32.0f, 16.0f }), u8"Gain の値の札", "ToneView::paint, the box left of the Gain line");
        const char* bandKeys[3] = { "tone:Low", "tone:Mid", "tone:High" };
        const char* bandNames[3] = { u8"Low の帯（低音の歪み）", u8"Mid の帯（中音の歪み）", u8"High の帯（高音の歪み）" };
        const char* bandCodes[3] = { "ToneView::Item::Low (low), bandRect(0)", "ToneView::Item::Mid (mid), bandRect(1)", "ToneView::Item::High (high), bandRect(2)" };
        for (int b = 0; b < 3; ++b)
            drawn (bandKeys[b], in (tv.bandRect (b, G)), bandNames[b], bandCodes[b]);
        if (tv.shown.cab && ! tv.cabCurve.empty())
            drawn ("tone:cabLine", in ({ G.right - 40.0f, G.yTone (tv.cabCurve.back()) - 16.0f, 36.0f, 14.0f }),
                   u8"Cab の線（橙色、キャビネットの分）", "ToneView::cabCurve, paint \"Cab\"");

        // ---- drive knobs, then the right column
        for (auto& k : ed.knobs)
        {
            const auto id = k->slider.param != nullptr ? k->slider.param->getParameterID() : juce::String();
            auto box = ix::partmap::boxOf (k->label, ed).getUnion (ix::partmap::boxOf (k->slider, ed));
            parts.push_back ({ "knob:" + id, box, false, &k->slider, k->label.getText() + U (u8" のつまみ"),
                               "ClearDriveEditor::knobs (" + id + "): slider, label" });
        }
        drawn ("presetTitle", textBox (ed.presetTitle.toFloat(), "Presets", titleFont), u8"「Presets」の見出し", "ClearDriveEditor::presetTitle");
        comp (ed.presets, "presets", u8"プリセットの欄", "ClearDriveEditor::presets (PresetPanel)", true);
        comp (ed.presets.list, "presets:list", u8"プリセットの一覧（Factory と User）", "PresetPanel::list");
        comp (ed.presets.saveButton, "presets:save", u8"Save ボタン", "PresetPanel::saveButton");
        comp (ed.presets.deleteButton, "presets:delete", u8"Delete ボタン", "PresetPanel::deleteButton");
        comp (ed.presets.folderButton, "presets:folder", u8"Folder ボタン", "PresetPanel::folderButton");
        drawn ("outputTitle", textBox (ed.outputTitle.toFloat(), "Output", titleFont), u8"「Output」の見出し", "ClearDriveEditor::outputTitle");
        comp (ed.cabButton, "cab", u8"Cab のスイッチ", "ClearDriveEditor::cabButton");

        ix::partmap::addUnlisted (ed, parts);
        return parts;
    }
};
