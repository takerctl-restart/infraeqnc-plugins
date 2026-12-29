#pragma once
// PlainEQ's parts for the part map (shared/Tests/PartMap.h). Reads the editor's layout through
// `friend struct PartMapAccess`; the boxes follow the same geometry the editor paints with.
#include "../Source/PluginEditor.h"
#include "../../../shared/Tests/PartMap.h"

struct PartMapAccess
{
    static std::vector<ix::partmap::Part> collect (EqEditor& ed)
    {
        using ix::partmap::Part;
        using Box = juce::Rectangle<float>;
        std::vector<Part> parts;
        auto comp = [&] (juce::Component& c, const juce::String& key, const juce::String& code, bool area = false)
        {
            parts.push_back ({ key, ix::partmap::boxOf (c, ed), area, &c, key, code });
        };
        auto& v = ed.view;
        const auto o = v.getPosition().toFloat();
        const auto r = v.plot();
        auto drawn = [&] (const juce::String& key, Box box, const juce::String& code) { parts.push_back ({ key, box + o, false, nullptr, key, code }); };
        ix::partmap::addHeader (parts, ed.header, kName, "EqEditor::header");
        comp (ed.presetButton, "presetButton", "EqEditor::presetButton, presets (ix::PresetPanel)");
        comp (v, "view", "EqEditor::view (EqView)", true);
        drawn ("view:dbScale", { r.getX() - 34.0f, v.yOf (18) - 9.0f, 28.0f, v.yOf (-18) - v.yOf (18) + 18.0f }, "EqView::paint \"Scales\"");
        drawn ("view:hzScale", { v.xOf (50) - 14.0f, r.getBottom() + 5.0f, r.getRight() - v.xOf (50) + 12.0f, 18.0f }, "EqView::paint \"Scales\"");

        const int me = v.selected();
        int other = -1, follower = -1;
        bool split = false;
        for (int i = 0; i < eq::kPoints; ++i)
        {
            const auto p = ed.proc.points[(size_t) i].get();
            if (! p.on) continue;
            split = split || p.place != eq::Place::all;
            if (p.follows()) follower = i;
            if (i != me && (other < 0 || p.type == eq::Type::bell)) other = i;
        }
        if (other >= 0) drawn ("view:point", Box (26.0f, 26.0f).withCentre (v.pointAt (other)), "EqView::paint drawPoint");
        if (ed.proc.points[(size_t) me].get().on)
        {
            if (v.hasBar()) drawn ("view:bar", Box (16.0f, 16.0f).withCentre (v.barEnd()), "EqView::barEnd");
            drawn ("view:value", v.valueBox (me), "EqView::valueBox");
            comp (v.hear, "hear", "EqView::hear (EqView::Hear)");
        }
        drawn ("view:curve", Box (28.0f, 16.0f).withCentre ({ v.xOf (1500), v.yOf (-0.3) }), "EqView::paint \"One curve for the centre\"");
        drawn ("view:spectrum", { v.xOf (70), r.getBottom() - 74.0f, 90.0f, 60.0f }, "EqView::before");
        if (! v.after.empty())
        {
            const auto line = v.spectrumPath (v.after);
            float y = r.getCentreY();
            for (juce::PathFlatteningIterator i (line); i.next();)
                if (i.x2 >= v.xOf (30)) { y = i.y2; break; }
            drawn ("view:after", Box (18.0f, 18.0f).withCentre ({ v.xOf (30), y }), "EqView::after");
        }
        if (split) drawn ("view:places", { r.getX() + 6.0f, r.getY() + 5.0f, 100.0f, 18.0f }, "EqView::paint \"Center\"");
        if (follower >= 0)
        {
            const auto p = ed.proc.points[(size_t) follower].get();
            std::array<eq::Coeffs, eq::kMaxSections> c;
            eq::design (p, p.gainDb, 96000.0, c);
            drawn ("view:goal", Box (20.0f, 16.0f).withCentre ({ v.xOf (p.hz / 1.6), v.yOf (eq::magnitudeDb (c[0], p.hz / 1.6, 96000.0)) }), "EqView::paint createDashedStroke");
        }

        comp (ed.tabs, "tabs", "EqEditor::tabs (PointTabs)");
        comp (ed.types, "types", "EqEditor::types (ChoiceBar)");
        comp (ed.places, "places", "EqEditor::places (ChoiceBar)");
        const char* keys[] = { "freq", "gain", "q", "slope", "release", "output" };
        for (size_t i = 0; i < ed.knobs.size(); ++i)
        {
            auto& k = ed.knobs[i];
            if (k.slider.isVisible())
                parts.push_back ({ juce::String ("knob:") + keys[i], ix::partmap::boxOf (k.label, ed).getUnion (ix::partmap::boxOf (k.slider, ed)), false, &k.slider,
                                   keys[i], "EqEditor::knobs" });
        }
        comp (ed.dynamicButton, "dynamic", "EqEditor::dynamicButton");
        comp (ed.threshold, "threshold", "EqEditor::threshold (ThresholdBar)");
        comp (ed.thresholdValue, "thresholdValue", "EqEditor::thresholdValue");
        ix::partmap::addUnlisted (ed, parts);
        return parts;
    }
};
