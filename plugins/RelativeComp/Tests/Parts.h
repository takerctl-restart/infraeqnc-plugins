#pragma once
// RelativeComp's parts for the part map (shared/Tests/PartMap.h). Reads the editor's layout through
// `friend struct PartMapAccess`; the boxes follow the same geometry the editor paints with.
// A band's parts are keyed by its set (full, low, mid, high), so they keep their numbers in every layout.
#include "../Source/PluginEditor.h"
#include "../../../shared/Tests/PartMap.h"

struct PartMapAccess
{
    static std::vector<ix::partmap::Part> collect (RelativeCompEditor& ed)
    {
        using ix::partmap::Part;
        using ix::partmap::textBox;
        auto U = [] (const char* s) { return juce::String::fromUTF8 (s); };
        std::vector<Part> parts;
        auto comp = [&] (juce::Component& c, const juce::String& key, const juce::String& name, const juce::String& code, bool area = false)
        {
            bool shown = true;   // visible all the way up to the editor (the editor itself is not on screen)
            for (auto* x = &c; x != nullptr && x != &ed; x = x->getParentComponent()) shown = shown && x->isVisible();
            if (shown) parts.push_back ({ key, ix::partmap::boxOf (c, ed), area, &c, name, code });
        };
        auto drawn = [&] (const juce::String& key, juce::Rectangle<float> box, const juce::String& name, const juce::String& code, bool area = false)
        {
            parts.push_back ({ key, box, area, nullptr, name, code });
        };
        auto knobs = [&] (KnobSet& set, const juce::String& prefix, const juce::String& who, const juce::String& code)
        {
            for (auto& k : set.knobs)
                if (k->slider.isVisible())
                    parts.push_back ({ prefix + ":knob:" + k->id,
                                       ix::partmap::boxOf (k->label, ed).getUnion (ix::partmap::boxOf (k->slider, ed)), false, &k->slider,
                                       who + k->label.getText() + U (u8" のつまみ"), code + "knobs (" + k->id + "): slider, label" });
        };

        ix::partmap::addHeader (parts, ed.header, "RelativeComp", "RelativeCompEditor::header");

        // ---- spectrum
        auto& sv = ed.spectrum;
        const auto so = sv.getPosition().toFloat();
        const auto r = sv.plotArea();
        comp (sv, "spectrum", U (u8"スペクトル（灰色は入る音、白い線は出る音、桃色は Sidechain、太い線は音量の変化）"),
              "RelativeCompEditor::spectrum (SpectrumView)", true);
        drawn ("spectrum:freqScale", juce::Rectangle<float> (r.getX(), r.getBottom() + 1.0f, r.getWidth(), 15.0f) + so,
               U (u8"周波数の目盛り（50〜10k）"), "SpectrumView::paint, xForFreq");
        drawn ("spectrum:dbScale", juce::Rectangle<float> (r.getRight() - 32.0f, sv.gainY (12.0f) - 15.0f, 30.0f, sv.gainY (-12.0f) - sv.gainY (12.0f) + 16.0f) + so,
               U (u8"音量の変化の目盛り（+12・−12）"), "SpectrumView::paint, gainY");
        const juce::String setKey[4] = { "full", "low", "mid", "high" };
        const juce::String setLabel[4] = { "Full", "Low", "Mid", "High" };
        for (int s = sv.threeBand ? 1 : 0; s <= (sv.threeBand ? 3 : 0); ++s)
        {
            const auto x = sv.regionX (s);
            const auto ps = (size_t) sv.paramSet (s);
            drawn (setKey[s] + ":region", juce::Rectangle<float>::leftTopRightBottom (x.getStart(), r.getY(), x.getEnd(), r.getBottom()) + so,
                   setLabel[s] + U (u8" の帯域（上下に動かすとその帯域の Gain）"), "SpectrumView::regionX, Grab::gain", true);
            const float yc = sv.gainY (-SpectrumView::valueOf (sv.cutP[ps]));
            drawn (setKey[s] + ":cutLine", juce::Rectangle<float>::leftTopRightBottom (x.getStart() + 3.0f, yc - 4.0f, x.getEnd() - 3.0f, yc + 4.0f) + so,
                   setLabel[s] + U (u8" の Max Cut の破線"), "SpectrumView::paint, Grab::cut (" + setKey[s] + "_maxCut)");
            if (sv.showsBoost (s))
            {
                const float yb = sv.gainY (SpectrumView::valueOf (sv.boostP[ps]));
                drawn (setKey[s] + ":boostLine", juce::Rectangle<float>::leftTopRightBottom (x.getStart() + 3.0f, yb - 4.0f, x.getEnd() - 3.0f, yb + 4.0f) + so,
                       setLabel[s] + U (u8" の Max Boost の破線"), "SpectrumView::paint, Grab::boost (" + setKey[s] + "_maxBoost)");
            }
        }
        if (sv.threeBand)
            for (int i = 0; i < 2; ++i)
            {
                const float x = sv.xForFreq (i == 0 ? sv.f1 : sv.f2);
                drawn (i == 0 ? "spectrum:dividerLow" : "spectrum:dividerHigh", juce::Rectangle<float> (x - 30.0f, r.getY() + 4.0f, 60.0f, 17.0f) + so,
                       i == 0 ? U (u8"Low と Mid の分け目（周波数の札と縦線）") : U (u8"Mid と High の分け目（周波数の札と縦線）"),
                       juce::String ("SpectrumView::Grab::divider (") + (i == 0 ? "xLow" : "xHigh") + ")");
            }
        for (int i = 0; i < 2; ++i)
        {
            drawn (i == 0 ? "spectrum:hpf" : "spectrum:lpf", juce::Rectangle<float> (18.0f, 18.0f).withCentre (sv.filterDot (i)) + so,
                   i == 0 ? U (u8"ハイパスフィルターの点（周波数）") : U (u8"ローパスフィルターの点（周波数）"),
                   juce::String ("SpectrumView::Grab::filter (") + (i == 0 ? "hpf" : "lpf") + ")");
            drawn (i == 0 ? "spectrum:hpfSlope" : "spectrum:lpfSlope", juce::Rectangle<float> (14.0f, 14.0f).withCentre (sv.filterTip (i)) + so,
                   i == 0 ? U (u8"ハイパスフィルターの傾きの先") : U (u8"ローパスフィルターの傾きの先"),
                   juce::String ("SpectrumView::Grab::slope (") + (i == 0 ? "hpfSlope" : "lpfSlope") + ")");
        }

        // ---- right column
        auto& os = ed.outputStrip;
        parts.push_back ({ "out:meter", os.meterArea.toFloat() + os.getPosition().toFloat(), false, &os,
                           U (u8"出力のメーター（白は出力のピーク、色はリミッターが下げた量、横線は Ceiling）"), "RelativeCompEditor::outputStrip (OutputStrip), meterArea" });
        comp (os.ceilingField, "out:ceiling", U (u8"Ceiling の欄"), "OutputStrip::ceilingField");
        comp (os.limitButton, "out:limit", U (u8"Limit のスイッチ"), "OutputStrip::limitButton");
        parts.push_back ({ "output", ix::partmap::boxOf (ed.outputLabel, ed).getUnion (ix::partmap::boxOf (ed.output, ed)), false, &ed.output,
                           U (u8"Output のつまみ"), "RelativeCompEditor::output, outputLabel" });

        // ---- band columns
        for (int s = 0; s < 4; ++s)
        {
            auto& c = *ed.columns[(size_t) s];
            if (! c.isVisible()) continue;
            const auto co = c.getPosition().toFloat();
            const auto& k = setKey[s];
            const auto who = setLabel[s] + " ";
            const auto code = "BandColumn[" + setLabel[s] + "]::";
            parts.push_back ({ k + ":panel", c.topPanel.toFloat() + co, true, &c, who + U (u8"の欄"), code + "topPanel" });
            if (! c.knobPanel.isEmpty())
                drawn (k + ":knobPanel", c.knobPanel.toFloat() + co, who + U (u8"のつまみの欄"), code + "knobPanel", true);
            comp (c.onButton, k + ":on", who + U (u8"の On（ランプと名前）"), code + "onButton");
            comp (c.modeSel, k + ":mode", who + U (u8"のモード（Comp・Duck・Ride）"), code + "modeSel");
            drawn (k + ":number", c.numberArea.toFloat() + co, who + U (u8"の今の音量の変化（大きな数字）"), code + "numberArea");
            drawn (k + ":history", c.histArea.toFloat() + co, who + U (u8"の音量の変化の履歴"), code + "histArea");
            comp (c.curve, k + ":curve", who + U (u8"の曲線のグラフ"), code + "curve (CurveGraph)");
            comp (c.levelMeter, k + ":levelMeter", who + U (u8"の Level のメーター（白は自分、桃色は Sidechain）"), code + "levelMeter");
            comp (c.levelField, k + ":levelField", who + U (u8"の Threshold・Floor の欄（モードで変わる）"), code + "levelField");
            comp (c.diffMeter, k + ":diffMeter", who + U (u8"の音量の差のメーター（Duck・Ride）"), code + "diffMeter");
            comp (c.diffField, k + ":diffField", who + U (u8"の Duck Thr・Target の欄（モードで変わる）"), code + "diffField");
            comp (c.gainField, k + ":gain", who + U (u8"の Gain の欄"), code + "gainField");
            comp (c.cutField, k + ":maxCut", who + U (u8"の Max Cut の欄"), code + "cutField");
            comp (c.boostField, k + ":maxBoost", who + U (u8"の Max Boost の欄（Ride）"), code + "boostField");
            knobs (c.knobs, k, who, code);
        }
        if (ed.linkedKnobs.isVisible())
        {
            comp (ed.linkedKnobs, "linked", U (u8"Link で共通のつまみの欄"), "RelativeCompEditor::linkedKnobs (LinkedKnobs)", true);
            knobs (ed.linkedKnobs.knobs, "linked", U (u8"共通の "), "LinkedKnobs::");
        }

        // ---- footer
        comp (ed.bandMode, "bandMode", U (u8"Full と 3 Band の切り替え"), "RelativeCompEditor::bandMode");
        comp (ed.linkButton, "link", U (u8"Link のスイッチ"), "RelativeCompEditor::linkButton");
        comp (ed.lookaheadButton, "lookahead", U (u8"Lookahead のスイッチ"), "RelativeCompEditor::lookaheadButton");
        if (ed.shownLatency > 0)
            drawn ("latency", textBox (ed.latencyArea.toFloat(), juce::String (ed.shownLatency) + " smp", juce::FontOptions (12.0f)),
                   U (u8"遅れの文字（サンプル数）"), "RelativeCompEditor::latencyArea");
        comp (ed.weightingButton, "weighting", U (u8"Ride Weighting のスイッチ（Full の Ride だけ）"), "RelativeCompEditor::weightingButton");
        drawn ("sidechain", ed.lampArea.toFloat().withWidth (90.0f), U (u8"Sidechain のランプ（つながっていると桃色）"), "RelativeCompEditor::lampArea");

        ix::partmap::addUnlisted (ed, parts);
        return parts;
    }
};
