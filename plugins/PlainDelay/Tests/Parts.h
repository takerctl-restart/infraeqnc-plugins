#pragma once
// PlainDelay's parts for the part map (shared/Tests/PartMap.h). Reads the editor's layout through
// `friend struct PartMapAccess`; the boxes follow the same geometry the editor paints with.
#include "../Source/PluginEditor.h"
#include "../../../shared/Tests/PartMap.h"

struct PartMapAccess
{
    static std::vector<ix::partmap::Part> collect (DelayEditor& ed)
    {
        using ix::partmap::Part;
        using ix::partmap::textBox;
        using Box = juce::Rectangle<float>;
        auto U = [] (const char* s) { return juce::String::fromUTF8 (s); };
        std::vector<Part> parts;
        auto comp = [&] (juce::Component& c, const juce::String& key, const char* name, const juce::String& code, bool area = false)
        {
            parts.push_back ({ key, ix::partmap::boxOf (c, ed), area, &c, U (name), code });
        };
        auto drawn = [&] (const juce::String& key, Box box, const char* name, const juce::String& code, bool area = false)
        {
            parts.push_back ({ key, box, area, nullptr, U (name), code });
        };
        ix::partmap::addHeader (parts, ed.header, kName, "DelayEditor::header");

        // ---- the picture
        auto& v = ed.view;
        const auto o = v.getPosition().toFloat();
        const auto r = v.plot();
        const float middle = r.getCentreY(), half = v.half();
        comp (v, "view", u8"図全体", "DelayEditor::view (DelayView)", true);
        drawn ("view:sideL", Box (r.getX() + 6.0f, middle - half, r.getWidth() - 6.0f, half - 3.0f) + o, u8"左の繰り返し（上半分）", "DelayView::drawRepeats", true);
        drawn ("view:sideR", Box (r.getX() + 6.0f, middle + 3.0f, r.getWidth() - 6.0f, half - 3.0f) + o, u8"右の繰り返し（下半分）", "DelayView::drawRepeats", true);
        drawn ("view:timeScale", Box (r.getX() - 10.0f, r.getBottom() + 18.0f, r.getWidth() + 40.0f, 16.0f) + o, u8"時間の目盛り（Sync を入れると拍）", "DelayView::drawGrid");
        drawn ("view:input", Box (r.getX() - 5.0f, middle - half - 2.0f, 10.0f, 2.0f * half + 4.0f) + o, u8"今入っている音（左端の縦の帯）", "DelayView::drawRepeats \"What goes in now\"");
        using Item = DelayView::Item;
        const std::pair<Item, std::array<const char*, 3>> points[] = {
            { Item::TimeL,    { "view:TimeL",    u8"Time L の丸",    "DelayView::Item::TimeL (timeL, noteL)" } },
            { Item::TimeR,    { "view:TimeR",    u8"Time R の丸（Link を切ると出る）", "DelayView::Item::TimeR (timeR, noteR)" } },
            { Item::Feedback, { "view:Feedback", u8"Feedback の丸", "DelayView::Item::Feedback (feedback)" } },
        };
        for (const auto& [item, t] : points)
        {
            if (! v.shows (item)) continue;
            const auto at = v.pointOf (item);
            const bool up = v.repeatOf (item).side == 0;
            drawn (t[0], Box (at.x - 11.0f, up ? at.y - 21.0f : at.y - 10.0f, 130.0f, 31.0f) + o, t[1], t[2]);
        }
        for (const auto& rep : v.repeats)
            if (rep.side == 0 && rep.count >= 2 && rep.at > v.repeatOf (Item::Feedback).at * 1.01)
            {
                const float y = v.yOf (rep);
                drawn ("view:repeat", Box (v.xOf (rep.at) - 12.0f, y - 3.0f, 24.0f, middle - y + 3.0f) + o, u8"繰り返し一つ（鳴っているほど明るい）", "DelayView::repeats, glow");
                break;
            }

        // ---- switches and knobs
        comp (ed.routing.buttons[0], "route:Stereo", u8"Stereo のスイッチ（左右それぞれで繰り返す）", "DelayEditor::routing.buttons[0]");
        comp (ed.routing.buttons[1], "route:PingPong", u8"Ping-Pong のスイッチ（左右交互に繰り返す）", "DelayEditor::routing.buttons[1]");
        comp (ed.first.buttons[0], "first:Left", u8"L→R のスイッチ（Ping-Pong を左から始める）", "DelayEditor::first.buttons[0]");
        comp (ed.first.buttons[1], "first:Right", u8"R→L のスイッチ（Ping-Pong を右から始める）", "DelayEditor::first.buttons[1]");
        comp (ed.character.buttons[0], "char:Clean", u8"Clean のスイッチ", "DelayEditor::character.buttons[0]");
        comp (ed.character.buttons[1], "char:Tape", u8"Tape のスイッチ", "DelayEditor::character.buttons[1]");
        for (auto& k : ed.knobs)
        {
            if (! k->slider.isVisible()) continue;
            // The knob in milliseconds and the one in notes share a place, and so a number
            const auto id = k->slider.param->getParameterID();
            const auto place = id.replace ("note", "time");
            parts.push_back ({ "knob:" + place, ix::partmap::boxOf (k->label, ed).getUnion (ix::partmap::boxOf (k->slider, ed)), false, &k->slider,
                               k->label.getText() + U (u8" のつまみ"), "DelayEditor::knobs (" + id + "): slider, label" });
        }
        comp (ed.linkButton, "link", u8"Link のスイッチ（左右の時間をそろえる）", "DelayEditor::linkButton");
        comp (ed.syncButton, "sync", u8"Sync のスイッチ（曲のテンポに合わせる）", "DelayEditor::syncButton");

        // ---- the range
        const auto b = ed.range.bar() + ed.range.getPosition().toFloat();
        parts.push_back ({ "range", b.expanded (6.0f, 4.0f), false, &ed.range, U (u8"Range の帯（繰り返しに残す音の範囲）"), "DelayEditor::range (RangeBar)" });
        drawn ("range:scale", Box (b.getX() + 50.0f, b.getBottom() + 7.0f, b.getWidth() - 76.0f, 14.0f), u8"Range の目盛り", "RangeBar::paint");

        // ---- presets
        drawn ("presetTitle", textBox (ed.presetTitle.toFloat(), "Presets", juce::FontOptions (12.0f, juce::Font::bold)), u8"「Presets」の見出し", "DelayEditor::presetTitle");
        comp (ed.presets.list, "presets:list", u8"プリセットの一覧（Factory と User）", "ix::PresetPanel::list");
        comp (ed.presets.saveButton, "presets:save", u8"Save ボタン", "ix::PresetPanel::saveButton");
        comp (ed.presets.deleteButton, "presets:delete", u8"Delete ボタン", "ix::PresetPanel::deleteButton");
        comp (ed.presets.folderButton, "presets:folder", u8"Folder ボタン", "ix::PresetPanel::folderButton");
        comp (ed.presets, "presets", u8"プリセットの欄", "DelayEditor::presets (ix::PresetPanel)", true);

        ix::partmap::addUnlisted (ed, parts);
        return parts;
    }
};
