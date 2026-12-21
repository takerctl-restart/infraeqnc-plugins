#pragma once
// SpacePan's parts for the part map (shared/Tests/PartMap.h). Reads the editor's layout through
// `friend struct PartMapAccess`; the boxes follow the same geometry the room view paints with.
#include "../Source/PluginEditor.h"
#include "../../../shared/Tests/PartMap.h"

struct PartMapAccess
{
    static std::vector<ix::partmap::Part> collect (SpacePanEditor& ed)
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

        ix::partmap::addHeader (parts, ed.header, "SpacePan", "SpacePanEditor::header");

        // ---- the room
        auto& rv = ed.roomView;
        const auto o = rv.getPosition().toFloat();
        auto in = [&] (juce::Rectangle<float> r) { return r + o; };
        comp (rv, "room", u8"部屋の図（背景の目盛りは Line・Free で四角、Circle で同心円）", "SpacePanEditor::roomView (RoomView)", true);
        const auto f = rv.frame();
        const auto room = rv.room();
        const auto corner = rv.cornerOnScreen (f);
        const auto roomRect = juce::Rectangle<float>::leftTopRightBottom (f.toScreen (-room.listenerX, 0).x, corner.y,
                                                                          corner.x, f.toScreen (0, -room.listenerY).y);
        drawn ("room:walls", in (roomRect.getIntersection (rv.getLocalBounds().toFloat())), u8"部屋の壁（灰色の四角）",
               "RoomView::paint roomRect, space::Room", true);
        drawn ("room:behind", in (rv.getLocalBounds().toFloat().withTop (f.head.y)), u8"耳より後ろの暗い所（音源は置けません）",
               "RoomView::paint, fillRect below Frame::head", true);
        drawn ("room:corner", in (juce::Rectangle<float> (15.0f, 15.0f).withCentre (corner)), u8"部屋の角のつまみ（大きさを変える）",
               "RoomView::Grab::Corner (roomSize)");
        const auto sizeText = juce::String (room.width, 1) + juce::String::fromUTF8 (" \xc3\x97 ") + juce::String (room.length, 1) + " m";
        drawn ("room:sizeText", in (textBox (juce::Rectangle<float> (140.0f, 14.0f).withBottomY (corner.y - 5.5f - 3.0f).withRightX (corner.x + 5.5f),
                                             sizeText, juce::FontOptions (12.0f), juce::Justification::centredRight)),
               u8"部屋の大きさの文字（幅 × 奥行き）", "RoomView::paint, text above the corner");
        drawn ("room:listener", in (juce::Rectangle<float> (18.0f, 24.0f).withCentre (f.head.translated (0.0f, -3.0f))),
               u8"耳（聴く人、上が正面）", "RoomView::paint, Frame::head");

        if (rv.pathInRoom())
        {
            const auto off = rv.pathOffset();
            drawn ("room:centre", in (juce::Rectangle<float> (16.0f, 16.0f).withCentre (f.toScreen (off.x, off.y))),
                   u8"道筋の中心（＋の印、In Room のとき）", "RoomView::paint, pathOffset");
        }
        const auto md = rv.mode();
        const auto a = rv.pointA(), b = rv.pointB();
        auto xy = [] (space::PathPoint p) { const double r = p.azimuthDeg * juce::MathConstants<double>::pi / 180.0;
                                            return juce::Point<double> (p.distance * std::sin (r), p.distance * std::cos (r)); };
        const auto off = rv.pathOffset();
        auto screen = [&] (space::PathPoint p) { const auto m = xy (p) + off; return f.toScreen (m.x, m.y); };
        if (md != space::PathMode::Free)
        {
            juce::Rectangle<float> pathBox;
            for (int i = 0; i <= 96; ++i)
            {
                const auto s = screen (space::pointOnPath (md, a, b, i / 96.0));
                pathBox = i == 0 ? juce::Rectangle<float> (s, s) : pathBox.getUnion (juce::Rectangle<float> (s, s));
            }
            if (md == space::PathMode::Circle)
                drawn ("room:arc", in (pathBox.expanded (4.0f)), u8"A から B への弧（橙色、Circle の道筋）", "RoomView::Grab::Arc, space::pointOnPath");
            else
                drawn ("room:line", in (pathBox.expanded (4.0f)), u8"A から B への線（橙色、Line の道筋）", "RoomView::Grab::Line, space::pointOnPath");
            drawn ("room:A", in (juce::Rectangle<float> (18.0f, 18.0f).withCentre (screen (a))), u8"A の点（道筋の始まり）", "RoomView::Grab::A (azimuth, distance)");
            drawn ("room:B", in (juce::Rectangle<float> (18.0f, 18.0f).withCentre (screen (b))), u8"B の点（道筋の終わり）", "RoomView::Grab::B (bAzimuth, bDistance)");
        }
        const auto at = space::seenFromEar (space::pointOnPath (md, a, b, rv.position->convertFrom0to1 (rv.position->getValue())), off.x, off.y);
        const auto main = [&] { const auto m = xy (at); return f.toScreen (m.x, m.y); }();
        drawn ("room:source", in (juce::Rectangle<float> (20.0f, 20.0f).withCentre (main)), u8"音源（橙色の丸、ステレオでは L と R の二つ）",
               "RoomView::Grab::Source (position, or azimuth and distance in Free)");
        const bool leftSide = main.x < f.head.x;
        const auto readout = juce::String (at.azimuthDeg, 1) + juce::String::fromUTF8 ("\xc2\xb0  ") + juce::String (at.distance, 2) + " m";
        drawn ("room:sourceText", in (textBox (juce::Rectangle<float> (120.0f, 16.0f).withCentre (main).translated (leftSide ? -72.0f : 72.0f, -14.0f),
                                               readout, juce::FontOptions (12.0f),
                                               leftSide ? juce::Justification::centredRight : juce::Justification::centredLeft)),
               u8"音源の方角と距離の文字", "RoomView::paint, text beside the source");
        const auto rt = rv.getLocalBounds().reduced (8, 6).removeFromBottom (16).toFloat();
        drawn ("room:rt60", in (textBox (rt, "RT60 0.00 s", juce::FontOptions (12.0f), juce::Justification::centred)),
               u8"残響の長さの文字（RT60）", "RoomView::paint \"RT60\"");

        // ---- under the room
        const char* pathKeys[3] = { "path:circle", "path:free", "path:line" };
        const char* pathNames[3] = { u8"Circle のボタン（耳を中心に回る）", u8"Free のボタン（好きな位置に置く）", u8"Line のボタン（まっすぐ進む）" };
        for (int i = 0; i < 3; ++i)
            comp (ed.pathButtons[i], pathKeys[i], pathNames[i], "SpacePanEditor::pathButtons[" + juce::String (i) + "]");
        comp (ed.earButtons[0], "ear:withEar", u8"With Ear のボタン（音源も耳と一緒に動く）", "SpacePanEditor::earButtons[0]");
        comp (ed.earButtons[1], "ear:inRoom", u8"In Room のボタン（音源は部屋に止まる）", "SpacePanEditor::earButtons[1]");
        comp (ed.snapButton, "snap", u8"Snap のスイッチ（目盛りにそろえる）", "SpacePanEditor::snapButton");

        // ---- the knobs at the right
        const char* titleKeys[3] = { "title:source", "title:room", "title:levels" };
        const char* titleText[3] = { "Source", "Room", "Levels" };
        const char* titleNames[3] = { u8"「Source」の見出し", u8"「Room」の見出し", u8"「Levels」の見出し" };
        for (int s = 0; s < 3; ++s)
            drawn (titleKeys[s], textBox (ed.sectionTitles[(size_t) s].toFloat(), titleText[s], juce::FontOptions (12.0f, juce::Font::bold)),
                   titleNames[s], "SpacePanEditor::sectionTitles[" + juce::String (s) + "]");
        comp (ed.dopplerButton, "doppler", u8"Doppler のスイッチ", "SpacePanEditor::dopplerButton");
        for (auto& k : ed.knobs)
        {
            const auto id = k->slider.param != nullptr ? k->slider.param->getParameterID() : juce::String();
            auto box = ix::partmap::boxOf (k->label, ed).getUnion (ix::partmap::boxOf (k->slider, ed));
            parts.push_back ({ "knob:" + id, box, false, &k->slider, k->label.getText() + U (u8" のつまみ"),
                               "SpacePanEditor::knobs (" + id + "): slider, label" });
        }

        ix::partmap::addUnlisted (ed, parts);
        return parts;
    }
};
