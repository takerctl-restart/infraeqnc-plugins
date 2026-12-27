#pragma once
// PlainReverb's parts for the part map (shared/Tests/PartMap.h). Reads the editor's layout through
// `friend struct PartMapAccess`; the boxes follow the same geometry the editor paints with.
#include "../Source/PluginEditor.h"
#include "../../../shared/Tests/PartMap.h"

struct PartMapAccess
{
    static std::vector<ix::partmap::Part> collect (ReverbEditor& ed)
    {
        using ix::partmap::Part;
        using ix::partmap::textBox;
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
        ix::partmap::addHeader (parts, ed.header, kName, "ReverbEditor::header");

        // ---- the picture
        auto& v = ed.view;
        const auto o = v.getPosition().toFloat();
        const auto r = v.plot();
        auto in = [&] (juce::Rectangle<float> b) { return b + o; };
        const float yHigh = v.yOf (v.shown.rangeHighHz), yLow = v.yOf (v.shown.rangeLowHz);
        comp (v, "view", u8"図全体", "ReverbEditor::view (ReverbView)", true);
        drawn ("view:flow", in (juce::Rectangle<float>::leftTopRightBottom (r.getX() + 24.0f, yHigh + 4.0f, v.xOf (v.shown.decay), yLow - 4.0f)),
               u8"響きの流れ（右へ薄れていく濃淡）", "ReverbView::drawFlow", true);
        drawn ("view:hzScale", in ({ 14.0f, r.getY() - 5.0f, r.getX() - 22.0f, r.getHeight() + 5.0f }), u8"周波数の目盛り", "ReverbView::drawAxes, yOf");
        drawn ("view:timeScale", in ({ r.getX() - 14.0f, r.getBottom() + 9.0f, r.getWidth() + 14.0f, 14.0f }), u8"時間の目盛り", "ReverbView::drawAxes, xOf");
        const float curveY = r.getY() + 6.0f;
        drawn ("view:curve", in (juce::Rectangle<float> (16.0f, 26.0f).withCentre ({ v.xOf (v.life.front()), curveY + 8.0f })),
               u8"響きの長さの曲線（白い太線）", "ReverbView::life, paint \"How long each pitch lasts\"");
        const int bin = 60; // about 270 Hz: where the drums' line stands clear of everything else
        const float reach = juce::jlimit (0.0f, 1.0f, (v.outputDb[(size_t) bin] + 72.0f) / 66.0f) * 230.0f;
        drawn ("view:output", in (juce::Rectangle<float> (44.0f, 30.0f).withCentre ({ r.getX() + reach, r.getBottom() - r.getHeight() * ((float) bin + 0.5f) / (float) v.outputDb.size() })), u8"今出ている音の輪郭（細い線）", "ReverbView::outputDb, paint \"What comes out now\"");
        using Item = ReverbView::Item;
        const std::pair<Item, std::array<const char*, 3>> points[] = {
            { Item::Decay, { "view:Decay", u8"Decay の丸（響きの長さ）", "ReverbView::Item::Decay (decay)" } },
            { Item::Low,   { "view:Low",   u8"Low の丸（低い音の長さと境目）", "ReverbView::Item::Low (lowDecay, lowFreq)" } },
            { Item::High,  { "view:High",  u8"High の丸（高い音の長さと境目）", "ReverbView::Item::High (highDecay, highFreq)" } },
        };
        for (const auto& [item, t] : points)
            drawn (t[0], in (juce::Rectangle<float> (item == Item::Decay ? 116.0f : 84.0f, 20.0f).withCentre (v.pointOf (item)).translated (item == Item::Decay ? 48.0f : 32.0f, 0.0f)), t[1], t[2]);
        drawn ("view:Range", in ({ r.getX() - 2.0f, yHigh + 6.0f, 9.0f, yLow - yHigh - 12.0f }), u8"Range の縦の帯（範囲ごと動かす）", "ReverbView::Item::Range (rangeLow, rangeHigh)");
        drawn ("view:RangeHigh", in ({ r.getRight() - 118.0f, yHigh - 2.0f, 118.0f, 23.0f }), u8"High Range の線と値", "ReverbView::Item::RangeHigh (rangeHigh)");
        drawn ("view:RangeLow", in ({ r.getRight() - 118.0f, yLow - 2.0f, 118.0f, 23.0f }), u8"Low Range の線と値", "ReverbView::Item::RangeLow (rangeLow)");

        // ---- switches and knobs
        for (int i = 0; i < reverb::kNumTypes; ++i)
            parts.push_back ({ "type:" + ed.types[i].getButtonText(), ix::partmap::boxOf (ed.types[i], ed), false, &ed.types[i],
                               ed.types[i].getButtonText() + U (u8" のスイッチ（響きの種類）"), "ReverbEditor::types[" + juce::String (i) + "]" });
        for (auto& k : ed.knobs)
        {
            if (! k->slider.isVisible()) continue; // the pre-delay's other knob sits in the same place
            const auto id = k->slider.param->getParameterID();
            parts.push_back ({ "knob:" + id, ix::partmap::boxOf (k->label, ed).getUnion (ix::partmap::boxOf (k->slider, ed)), false, &k->slider,
                               k->label.getText() + U (id == ParamId::preDelay ? u8" のつまみ（Sync を入れると音符の長さになる）" : u8" のつまみ"),
                               "ReverbEditor::knobs (" + id + "): slider, label" });
        }
        comp (ed.syncButton, "sync", u8"Sync のスイッチ", "ReverbEditor::syncButton");
        comp (ed.freezeButton, "freeze", u8"Freeze ボタン", "ReverbEditor::freezeButton");

        // ---- presets
        drawn ("presetTitle", textBox (ed.presetTitle.toFloat(), "Presets", juce::FontOptions (12.0f, juce::Font::bold)), u8"「Presets」の見出し", "ReverbEditor::presetTitle");
        comp (ed.presets, "presets", u8"プリセットの欄", "ReverbEditor::presets (ix::PresetPanel)", true);
        comp (ed.presets.list, "presets:list", u8"プリセットの一覧（Factory と User）", "ix::PresetPanel::list");
        comp (ed.presets.saveButton, "presets:save", u8"Save ボタン", "ix::PresetPanel::saveButton");
        comp (ed.presets.deleteButton, "presets:delete", u8"Delete ボタン", "ix::PresetPanel::deleteButton");
        comp (ed.presets.folderButton, "presets:folder", u8"Folder ボタン", "ix::PresetPanel::folderButton");

        ix::partmap::addUnlisted (ed, parts);
        return parts;
    }
};
