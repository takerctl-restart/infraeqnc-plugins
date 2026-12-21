#include "PluginEditor.h"
#include <cstring>

namespace {

inline juce::String U(const char* s) { return juce::String(juce::CharPointer_UTF8(s)); }

struct KnobSpec { const char* id; const char* tip; };

// Four groups of small knobs to the right of the room: source, room, levels, Doppler
constexpr int kNumSections = 4;
// The last section's title is the Doppler switch itself
const char* kSectionNames[kNumSections] = { "Source", "Room", "Levels", "" };
const std::vector<KnobSpec> kSections[kNumSections] = {
    { { ParamId::position, u8"A から B までの、音源の位置です" },
      { ParamId::width,    u8"ステレオの入力を二つの音源として左右に離す量です。100 % で左右に 45° ずつ離れます。モノラルの入力には効きません" },
      { ParamId::depth,    u8"頭の影による左右差の強さです。遠い側の耳の音を最大 6 dB 下げるので、スピーカーで聴いても左右が分かります" },
      { ParamId::itdBand,  u8"この周波数より低い音に、左右の耳に届く時間差を付けます" } },
    { { ParamId::roomSize,     u8"部屋の幅です。奥行きは幅の 1.3 倍、高さは 0.35 倍になります" },
      { ParamId::absorption,   u8"壁が音を吸う割合です。大きいほど残響が短くなります" },
      { ParamId::decay,        u8"残響の長さを、部屋の大きさと吸音から求めた長さに対する割合で変えます" },
      { ParamId::roomPresence, u8"部屋の響きの 2.5 kHz だけを下げます。直接音は変わりません。耳につく響きを抑えます" } },
    { { ParamId::direct, u8"直接届く音の音量です。-48 dB で消えます" },
      { ParamId::early,  u8"壁で 1 回か 2 回はね返った音の音量です。-48 dB で消えます" },
      { ParamId::late,   u8"後から続く残響の音量です。-48 dB で消えます" },
      { ParamId::mix,    u8"元の音と処理した音の割合です。50 % で両方とも元の大きさになります" } },
    { { ParamId::dopplerAmount, u8"動かしたときの音程の変わり方です。100 % で実際の音の速さどおり、200 % で倍に変わります" } },
};

const char* kRoomTip = u8"耳と音源の位置関係のイメージです";
const char* kCornerTip = u8"部屋の大きさを変えます";
const char* kEarTip = u8"部屋の中の、聴く人の位置です";
const char* kEarModeNames[2] = { "With Ear", "In Room" };
const char* kEarModeTips[2] = { u8"音源も耳と一緒に動きます。変わるのは部屋の響きだけです",
                                u8"音源は部屋に止まり、耳だけが動きます" };
const char* kPathNames[3] = { "Free", "Circle", "Line" };
const char* kPathTips[3] = { u8"音源を好きな位置に置きます",
                             u8"耳を中心に、A から B まで回り込みます",
                             u8"A から B まで、まっすぐ進みます" };
// Buttons in the order shown; each is the index of its choice
constexpr int kPathOrder[3] = { 1, 0, 2 };
const juce::Identifier kSnapProperty { "snap" };

constexpr int pad = 16, viewW = 560, viewH = 500, gap = 20;
constexpr int knobW = 72, dial = 44, textH = 18, labelH = 16, titleH = 22, groupGap = 18;
constexpr int sectionH = titleH + labelH + dial + textH;

constexpr double kDegToRad = juce::MathConstants<double>::pi / 180.0;

juce::Point<double> toXY(space::PathPoint p)
{
    return { p.distance * std::sin(p.azimuthDeg * kDegToRad), p.distance * std::cos(p.azimuthDeg * kDegToRad) };
}

// Only the front half exists: a point behind the listener lands on the side
space::PathPoint fromXY(juce::Point<double> m)
{
    const double y = std::max(0.0, m.y);
    return { juce::jlimit(-90.0, 90.0, std::atan2(m.x, y) / kDegToRad),
             juce::jlimit(space::kMinDistance, space::kMaxDistance, std::hypot(m.x, y)) };
}

} // namespace

// ---------------------------------------------------------------- RoomView

RoomView::RoomView(SpacePanProcessor& p)
    : proc(p),
      aAz(p.state.getParameter(ParamId::azimuth)), aDist(p.state.getParameter(ParamId::distance)),
      bAz(p.state.getParameter(ParamId::bAzimuth)), bDist(p.state.getParameter(ParamId::bDistance)),
      position(p.state.getParameter(ParamId::position)), roomSize(p.state.getParameter(ParamId::roomSize)),
      earX(p.state.getParameter(ParamId::earX)), earY(p.state.getParameter(ParamId::earY)), earMode(p.state.getParameter(ParamId::earMode))
{
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
    startTimerHz(30);
}

space::PathMode RoomView::mode() const
{
    return (space::PathMode) juce::roundToInt(proc.state.getRawParameterValue(ParamId::path)->load());
}
space::PathPoint RoomView::pointA() const { return { aAz->convertFrom0to1(aAz->getValue()), aDist->convertFrom0to1(aDist->getValue()) }; }
space::PathPoint RoomView::pointB() const { return { bAz->convertFrom0to1(bAz->getValue()), bDist->convertFrom0to1(bDist->getValue()) }; }
bool RoomView::snapOn() const { return (bool) proc.state.state.getProperty(kSnapProperty, true); }

space::Room RoomView::room() const
{
    return space::Room::fromSize(roomSize->convertFrom0to1(roomSize->getValue()), earX->convertFrom0to1(earX->getValue()),
                                 earY->convertFrom0to1(earY->getValue()));
}
bool RoomView::pathInRoom() const { return earMode->getValue() > 0.5f; }
juce::Point<double> RoomView::pathOffset() const
{
    if (!pathInRoom())
        return {};
    const auto r = room();
    return { r.refX - r.listenerX, r.refY - r.listenerY };
}
juce::Point<double> RoomView::toXYPoint(space::PathPoint p) { return toXY(p); }
space::PathPoint RoomView::fromEar(juce::Point<double> m) const { return fromXY(m - pathOffset()); }

// The corner and the ear have their own tips; the rest of the room shares one
juce::String RoomView::getTooltip()
{
    const auto f = frame();
    const auto at = getMouseXYRelative().toFloat();
    if (at.getDistanceFrom(cornerOnScreen(f)) < 9.0f)
        return U(kCornerTip);
    return U(at.getDistanceFrom(f.head) < 10.0f ? kEarTip : kRoomTip);
}

RoomView::Frame RoomView::frame() const
{
    if (grab == Grab::None)
        return fitFrame();
    auto f = frozen;
    if (grab == Grab::Ear) // the room holds still and the ear follows the pointer
    {
        const auto r = room();
        f.head += juce::Point<float>((float) (r.listenerX - downEar.x) * f.scale, -(float) (r.listenerY - downEar.y) * f.scale);
    }
    return f;
}

// Fits the room and both points, so a point outside the room stays in view
RoomView::Frame RoomView::fitFrame() const
{
    const auto room = this->room();
    juce::Rectangle<double> box(-room.listenerX, -room.listenerY, room.width, room.length);
    const auto md = mode();
    for (int i = 0; i <= 16; ++i)
    {
        const auto pt = toEar(space::pointOnPath(md, pointA(), pointB(), i / 16.0));
        box = box.getUnion(juce::Rectangle<double>(pt.x, pt.y, 0.0, 0.0));
    }
    if (md != space::PathMode::Free)
        box = box.getUnion(juce::Rectangle<double>(toEar(pointB()).x, toEar(pointB()).y, 0.0, 0.0));
    box = box.expanded(0.6);

    auto area = getLocalBounds().toFloat().reduced(16.0f);
    area.removeFromTop(10.0f);
    area.removeFromBottom(20.0f);
    Frame f;
    f.scale = (float) std::min(area.getWidth() / box.getWidth(), area.getHeight() / box.getHeight());
    const auto c = area.getCentre();
    f.head = { c.x - (float) (box.getCentreX() * f.scale), c.y + (float) (box.getCentreY() * f.scale) };
    return f;
}

// Grid spacing: the finest of these that keeps the lines apart
double RoomView::gridStep(const Frame& f) const
{
    for (double s : { 0.25, 0.5, 1.0, 2.0, 5.0 })
        if (s * f.scale >= 18.0)
            return s;
    return 10.0;
}

space::PathPoint RoomView::snapped(space::PathPoint p, const Frame& f) const
{
    if (!snapOn())
        return p;
    const double step = gridStep(f);
    if (mode() == space::PathMode::Circle)
        return { juce::jlimit(-90.0, 90.0, 15.0 * std::round(p.azimuthDeg / 15.0)),
                 juce::jlimit(space::kMinDistance, space::kMaxDistance, std::max(step, step * std::round(p.distance / step))) };
    auto m = toXY(p);
    return fromXY({ step * std::round(m.x / step), step * std::round(m.y / step) });
}

double RoomView::nearestPosition(juce::Point<double> m) const
{
    const auto a = pointA(), b = pointB();
    const auto md = mode();
    double best = 0.0, bestD = 1e30;
    for (int i = 0; i <= 400; ++i)
    {
        const double t = i / 400.0;
        const double d = toEar(space::pointOnPath(md, a, b, t)).getDistanceFrom(m);
        if (d < bestD)
            bestD = d, best = t;
    }
    return best;
}

juce::Point<float> RoomView::cornerOnScreen(const Frame& f) const
{
    const auto room = this->room();
    return f.toScreen(room.width - room.listenerX, room.length - room.listenerY);
}

RoomView::Grab RoomView::hitTest(juce::Point<float> p, const Frame& f) const
{
    const auto md = mode();
    if (p.getDistanceFrom(cornerOnScreen(f)) < 9.0f)
        return Grab::Corner;
    if (md != space::PathMode::Free)
    {
        if (p.getDistanceFrom(f.toScreen(toEar(pointA()).x, toEar(pointA()).y)) < 9.0f)
            return Grab::A;
        if (p.getDistanceFrom(f.toScreen(toEar(pointB()).x, toEar(pointB()).y)) < 9.0f)
            return Grab::B;
    }
    const auto off = pathOffset();
    const auto src = toXY(space::seenFromEar(space::pointOnPath(md, pointA(), pointB(), position->convertFrom0to1(position->getValue())), off.x, off.y));
    if (p.getDistanceFrom(f.toScreen(src.x, src.y)) < 11.0f)
        return Grab::Source;
    if (p.getDistanceFrom(f.head) < 10.0f)
        return Grab::Ear;
    if (md != space::PathMode::Free)
    {
        const auto on = toEar(space::pointOnPath(md, pointA(), pointB(), nearestPosition(f.toMetres(p))));
        if (p.getDistanceFrom(f.toScreen(on.x, on.y)) < 6.0f)
            return md == space::PathMode::Circle ? Grab::Arc : Grab::Line;
    }
    return Grab::Source; // elsewhere: the source comes to the pointer
}

std::vector<juce::RangedAudioParameter*> RoomView::paramsFor(Grab g) const
{
    switch (g)
    {
        case Grab::Source: return mode() == space::PathMode::Free ? std::vector<juce::RangedAudioParameter*> { aAz, aDist }
                                                                   : std::vector<juce::RangedAudioParameter*> { position };
        case Grab::A: return { aAz, aDist };
        case Grab::B: return { bAz, bDist };
        case Grab::Arc: return { aDist, bDist };
        case Grab::Line: return { aAz, aDist, bAz, bDist };
        case Grab::Corner: return { roomSize };
        case Grab::Ear: return { earX, earY };
        case Grab::None: break;
    }
    return {};
}

void RoomView::setPoint(juce::RangedAudioParameter* az, juce::RangedAudioParameter* dist, space::PathPoint p)
{
    az->setValueNotifyingHost(az->convertTo0to1((float) p.azimuthDeg));
    dist->setValueNotifyingHost(dist->convertTo0to1((float) p.distance));
}

void RoomView::paint(juce::Graphics& g)
{
    using namespace ix::colour;
    auto value = [this](const char* id) { return (double) proc.state.getRawParameterValue(id)->load(); };
    const auto room = this->room();
    const auto f = frame();
    const auto off = pathOffset();
    const auto centre = f.toScreen(off.x, off.y); // what the path is drawn around: the ear, or the room's reference point
    const auto md = mode();
    const auto bounds = getLocalBounds().toFloat();

    g.setColour(display);
    g.fillRoundedRectangle(bounds, ix::corner);
    juce::Graphics::ScopedSaveState clip(g);
    g.reduceClipRegion(getLocalBounds());

    // Grid, centred on the listener: rings and 15° rays for Circle, squares otherwise
    const double step = gridStep(f);
    g.setColour(grid);
    if (md == space::PathMode::Circle)
    {
        const float far = bounds.getWidth() + bounds.getHeight();
        for (double r = step; r * f.scale < far; r += step)
        {
            juce::Path arc;
            const float rr = (float) r * f.scale;
            arc.addCentredArc(centre.x, centre.y, rr, rr, 0.0f, -juce::MathConstants<float>::halfPi, juce::MathConstants<float>::halfPi, true);
            g.strokePath(arc, juce::PathStrokeType(1.0f));
        }
        for (int deg = -90; deg <= 90; deg += 15)
        {
            const double a = deg * kDegToRad;
            g.drawLine(juce::Line<float>(centre, centre + juce::Point<float>((float) std::sin(a), (float) -std::cos(a)) * far), 1.0f);
        }
    }
    else
    {
        const auto lo = f.toMetres(bounds.getBottomLeft()), hi = f.toMetres(bounds.getTopRight());
        // Lines through the point the path is drawn around, so Snap lands on them
        for (double x = off.x + step * std::floor((lo.x - off.x) / step); x <= hi.x; x += step)
            g.drawVerticalLine(juce::roundToInt(f.toScreen(x, 0).x), 0.0f, bounds.getBottom());
        for (double y = off.y + step * std::floor((lo.y - off.y) / step); y <= hi.y; y += step)
            g.drawHorizontalLine(juce::roundToInt(f.toScreen(0, y).y), 0.0f, bounds.getRight());
    }
    // Behind the listener: the source cannot go there
    g.setColour(display.withAlpha(0.7f));
    g.fillRect(bounds.withTop(f.head.y));

    // Room and its corner handle
    const auto roomRect = juce::Rectangle<float>::leftTopRightBottom(f.toScreen(-room.listenerX, 0).x, cornerOnScreen(f).y,
                                                                     cornerOnScreen(f).x, f.toScreen(0, -room.listenerY).y);
    g.setColour(dim);
    g.drawRect(roomRect, 1.5f);
    const auto corner = juce::Rectangle<float>(11.0f, 11.0f).withCentre(cornerOnScreen(f));
    g.setColour(display);
    g.fillRect(corner);
    g.setColour(grab == Grab::Corner ? lampOn : text);
    g.drawRect(corner, 1.5f);
    g.setColour(dim);
    g.setFont(juce::FontOptions(12.0f));
    g.drawText(juce::String(room.width, 1) + juce::String(juce::CharPointer_UTF8(" \xc3\x97 ")) + juce::String(room.length, 1) + " m",
               juce::Rectangle<float>(140.0f, 14.0f).withBottomY(corner.getY() - 3.0f).withRightX(corner.getRight()),
               juce::Justification::centredRight);

    // The point a path kept in the room is drawn around
    if (pathInRoom())
    {
        g.setColour(dim);
        g.drawLine(centre.x - 6.0f, centre.y, centre.x + 6.0f, centre.y, 1.5f);
        g.drawLine(centre.x, centre.y - 6.0f, centre.x, centre.y + 6.0f, 1.5f);
    }

    // Listener, facing up
    g.setColour(grab == Grab::Ear ? lampOn : text);
    g.fillEllipse(juce::Rectangle<float>(14.0f, 14.0f).withCentre(f.head));
    juce::Path nose;
    nose.addTriangle(f.head.x - 3.5f, f.head.y - 7.5f, f.head.x, f.head.y - 13.0f, f.head.x + 3.5f, f.head.y - 7.5f);
    g.fillPath(nose);

    const auto a = pointA(), b = pointB();
    const double pos = position->convertFrom0to1(position->getValue());

    // The path and its ends
    if (md != space::PathMode::Free)
    {
        juce::Path path;
        for (int i = 0; i <= 96; ++i)
        {
            const auto m = toEar(space::pointOnPath(md, a, b, i / 96.0));
            const auto s = f.toScreen(m.x, m.y);
            i == 0 ? path.startNewSubPath(s) : path.lineTo(s);
        }
        g.setColour(lampOn.withAlpha(grab == Grab::Arc || grab == Grab::Line ? 0.9f : 0.5f));
        g.strokePath(path, juce::PathStrokeType(1.5f));
        g.setFont(juce::FontOptions(11.0f, juce::Font::bold));
        for (int i = 0; i < 2; ++i)
        {
            const auto m = toEar(i == 0 ? a : b);
            const auto r = juce::Rectangle<float>(14.0f, 14.0f).withCentre(f.toScreen(m.x, m.y));
            g.setColour(display);
            g.fillRect(r);
            g.setColour(grab == (i == 0 ? Grab::A : Grab::B) ? lampOn : text);
            g.drawRect(r, 1.5f);
            g.drawText(i == 0 ? "A" : "B", r, juce::Justification::centred);
        }
    }

    // The source: one dot, or two (L and R) for a stereo input spread by Width
    // Where the ear hears it (a point behind the ear lands on its side)
    const auto at = space::seenFromEar(space::pointOnPath(md, a, b, pos), off.x, off.y);
    const double spread = value(ParamId::width) * space::kMaxSpreadDeg * proc.stereoness();
    const bool twoSources = spread > 0.5;
    juce::Point<float> main;
    for (int i = 0; i < (twoSources ? 2 : 1); ++i)
    {
        const double az = juce::jlimit(-90.0, 90.0, twoSources ? at.azimuthDeg + (i == 0 ? -spread : spread) : at.azimuthDeg);
        const auto m = toXY({ az, at.distance });
        const auto pt = f.toScreen(m.x, m.y);
        main = twoSources ? f.toScreen(toXY(at).x, toXY(at).y) : pt;
        g.setColour(lampOn.withAlpha(0.35f));
        g.drawLine(juce::Line<float>(f.head, pt), 1.0f);
        const float d = grab == Grab::Source ? 16.0f : 14.0f;
        g.setColour(lampOn);
        g.fillEllipse(juce::Rectangle<float>(d, d).withCentre(pt));
        if (twoSources)
        {
            g.setColour(display);
            g.setFont(juce::FontOptions(9.0f, juce::Font::bold));
            g.drawText(i == 0 ? "L" : "R", juce::Rectangle<float>(d, d).withCentre(pt), juce::Justification::centred);
        }
    }
    g.setColour(text);
    g.setFont(juce::FontOptions(12.0f));
    const bool leftSide = main.x < f.head.x;
    g.drawText(juce::String(at.azimuthDeg, 1) + juce::String(juce::CharPointer_UTF8("\xc2\xb0  ")) + juce::String(at.distance, 2) + " m",
               juce::Rectangle<float>(120.0f, 16.0f).withCentre(main).translated(leftSide ? -72.0f : 72.0f, -14.0f),
               leftSide ? juce::Justification::centredRight : juce::Justification::centredLeft);

    g.setColour(dim);
    g.drawText("RT60 " + juce::String(room.rt60(value(ParamId::absorption), value(ParamId::decay)), 2) + " s",
               getLocalBounds().reduced(8, 6).removeFromBottom(16), juce::Justification::centred);
}

void RoomView::dragTo(juce::Point<float> screen)
{
    const auto& f = frozen;
    const auto m = f.toMetres(screen);
    switch (grab)
    {
        case Grab::Source:
            if (mode() == space::PathMode::Free)
                setPoint(aAz, aDist, snapped(fromEar(m), f));
            else
                position->setValueNotifyingHost(position->convertTo0to1((float) nearestPosition(m)));
            break;
        case Grab::A: setPoint(aAz, aDist, snapped(fromEar(m), f)); break;
        case Grab::B: setPoint(bAz, bDist, snapped(fromEar(m), f)); break;
        case Grab::Arc:
        {
            // Both distances scale together, so the arc keeps its shape
            const auto off = pathOffset(); // the arc is about the point the path is drawn around
            double ratio = std::max((m - off).getDistanceFromOrigin(), 0.05) / std::max((downAt - off).getDistanceFromOrigin(), 0.05);
            if (snapOn())
            {
                const double step = gridStep(f);
                ratio = std::max(step, step * std::round(downA.distance * ratio / step)) / downA.distance;
            }
            const double lo = space::kMinDistance / std::min(downA.distance, downB.distance);
            const double hi = space::kMaxDistance / std::max(downA.distance, downB.distance);
            ratio = juce::jlimit(lo, hi, ratio);
            aDist->setValueNotifyingHost(aDist->convertTo0to1((float) (downA.distance * ratio)));
            bDist->setValueNotifyingHost(bDist->convertTo0to1((float) (downB.distance * ratio)));
            break;
        }
        case Grab::Line:
        {
            // The line moves as a whole, never behind the listener
            auto d = m - downAt;
            if (snapOn())
            {
                const double step = gridStep(f);
                d = { step * std::round(d.x / step), step * std::round(d.y / step) };
            }
            const auto pa = toXY(downA), pb = toXY(downB);
            d.y = std::max(d.y, -std::min(pa.y, pb.y));
            setPoint(aAz, aDist, fromXY(pa + d));
            setPoint(bAz, bDist, fromXY(pb + d));
            break;
        }
        case Grab::Corner:
        {
            const double size = downRoom * m.getDistanceFromOrigin() / downCornerDist;
            roomSize->setValueNotifyingHost(roomSize->convertTo0to1((float) size));
            break;
        }
        case Grab::Ear:
        {
            // In the room's metres; Snap puts the ear on the lines through the reference point
            const auto r = room();
            auto at = downEar + (m - downAt);
            if (snapOn())
            {
                const double step = gridStep(f);
                at = { r.refX + step * std::round((at.x - r.refX) / step), r.refY + step * std::round((at.y - r.refY) / step) };
            }
            earX->setValueNotifyingHost(earX->convertTo0to1((float) (at.x / r.width)));
            earY->setValueNotifyingHost(earY->convertTo0to1((float) (at.y / r.length)));
            break;
        }
        case Grab::None: break;
    }
}

void RoomView::mouseDown(const juce::MouseEvent& e)
{
    const auto f = fitFrame();
    const auto hit = hitTest(e.position, f);
    if (e.mods.isPopupMenu())
    {
        const auto ps = paramsFor(hit);
        ix::openOnRightClick(*this, hit == Grab::Corner ? roomSize : ps.empty() ? nullptr : ps.front(), e);
        return;
    }
    frozen = f;
    grab = hit;
    downAt = f.toMetres(e.position);
    downA = pointA();
    downB = pointB();
    downRoom = roomSize->convertFrom0to1(roomSize->getValue());
    downEar = { room().listenerX, room().listenerY };
    downCornerDist = std::max(0.1, f.toMetres(cornerOnScreen(f)).getDistanceFromOrigin());
    for (auto* p : paramsFor(grab))
        p->beginChangeGesture();
    // Grabbing the arc or the line holds it where it is; anywhere else the source comes to the pointer
    if (grab == Grab::Source)
        dragTo(e.position);
}

void RoomView::mouseDrag(const juce::MouseEvent& e)
{
    if (grab != Grab::None)
        dragTo(e.position);
}

void RoomView::mouseUp(const juce::MouseEvent&)
{
    for (auto* p : paramsFor(grab))
        p->endChangeGesture();
    grab = Grab::None;
}

void RoomView::mouseDoubleClick(const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
        return;
    const auto hit = hitTest(e.position, fitFrame());
    if (hit == Grab::Arc || hit == Grab::Line)
        return;
    for (auto* p : paramsFor(hit))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost(p->getDefaultValue());
        p->endChangeGesture();
    }
}

// ---------------------------------------------------------------- Editor

SpacePanEditor::SpacePanEditor(SpacePanProcessor& p) : AudioProcessorEditor(&p), proc(p), roomView(p)
{
    setLookAndFeel(&lnf);
    addChildComponent(valueEntry);
    addAndMakeVisible(roomView);
    for (const auto& section : kSections)
        for (const auto& spec : section)
        {
            auto k = std::make_unique<Knob>();
            addAndMakeVisible(k->slider); // first, so the text box is made by this editor's look and feel
            k->slider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
            k->slider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, knobW, textH);
            k->attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(proc.state, spec.id, k->slider);
            auto* prm = proc.state.getParameter(spec.id);
            k->slider.setDoubleClickReturnValue(true, prm->convertFrom0to1(prm->getDefaultValue()));
            k->slider.param = prm;
            k->slider.setTooltip(U(spec.tip));
            k->label.setText(std::strcmp(spec.id, ParamId::dopplerAmount) == 0 ? juce::String("Amount") : prm->getName(32),
                             juce::dontSendNotification);
            k->label.setFont(juce::FontOptions(12.0f));
            k->label.setJustificationType(juce::Justification::centred);
            k->label.setMinimumHorizontalScale(0.85f);
            addAndMakeVisible(k->label);
            knobs.push_back(std::move(k));
        }

    for (int i = 0; i < 3; ++i)
    {
        auto& b = pathButtons[i];
        const int choice = kPathOrder[i];
        b.setButtonText(kPathNames[choice]);
        b.setTooltip(U(kPathTips[choice]));
        b.setRadioGroupId(1);
        b.onClick = [this, choice] { if (pathAtt != nullptr) pathAtt->setValueAsCompleteGesture((float) choice); };
        addAndMakeVisible(b);
    }
    pathAtt = std::make_unique<juce::ParameterAttachment>(*proc.state.getParameter(ParamId::path),
                                                          [this](float v) { pathChanged(juce::roundToInt(v)); });
    pathAtt->sendInitialUpdate();

    for (int i = 0; i < 2; ++i)
    {
        auto& b = earButtons[i];
        b.setButtonText(kEarModeNames[i]);
        b.setTooltip(U(kEarModeTips[i]));
        b.setRadioGroupId(2);
        b.onClick = [this, i] { if (earAtt != nullptr) earAtt->setValueAsCompleteGesture((float) i); };
        addAndMakeVisible(b);
    }
    earAtt = std::make_unique<juce::ParameterAttachment>(*proc.state.getParameter(ParamId::earMode), [this](float v) {
        for (int i = 0; i < 2; ++i)
            earButtons[i].setToggleState(juce::roundToInt(v) == i, juce::dontSendNotification);
        roomView.repaint();
    });
    earAtt->sendInitialUpdate();

    snapButton.setTooltip(U(u8"点を背景の目盛りにそろえます"));
    snapButton.setToggleState((bool) proc.state.state.getProperty(kSnapProperty, true), juce::dontSendNotification); // on until turned off
    snapButton.onClick = [this] { proc.state.state.setProperty(kSnapProperty, snapButton.getToggleState(), nullptr); };
    snapButton.setClickingTogglesState(true);
    addAndMakeVisible(snapButton);

    dopplerButton.setTooltip(U(u8"ドップラー効果を再現します"));
    addAndMakeVisible(dopplerButton);
    dopplerAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(proc.state, ParamId::doppler, dopplerButton);
    // Amount stays usable while Doppler is off (it can be set first), but reads as inactive
    dopplerButton.onStateChange = [this] {
        const float a = dopplerButton.getToggleState() ? 1.0f : 0.45f;
        knobs.back()->slider.setAlpha(a);
        knobs.back()->label.setAlpha(a);
    };
    dopplerButton.onStateChange();
    setSize(pad + viewW + gap + 4 * knobW + pad, 40 + viewH + 48);
}

SpacePanEditor::~SpacePanEditor() { setLookAndFeel(nullptr); }

// Free has no path, so Position reads as inactive there
void SpacePanEditor::pathChanged(int index)
{
    for (int i = 0; i < 3; ++i)
        pathButtons[i].setToggleState(kPathOrder[i] == index, juce::dontSendNotification);
    const float a = index == (int) space::PathMode::Free ? 0.45f : 1.0f;
    knobs.front()->slider.setAlpha(a);
    knobs.front()->label.setAlpha(a);
    roomView.repaint();
}

void SpacePanEditor::paint(juce::Graphics& g)
{
    g.fillAll(ix::colour::face);
    ix::drawHeader(g, header, "SpacePan");
    g.setFont(juce::FontOptions(12.0f, juce::Font::bold));
    for (int s = 0; s < kNumSections; ++s)
    {
        g.setColour(ix::colour::dim);
        g.drawText(kSectionNames[s], sectionTitles[(size_t) s], juce::Justification::centredLeft);
        if (s > 0)
        {
            g.setColour(ix::colour::faceLine);
            g.drawHorizontalLine(sectionTitles[(size_t) s].getY() - groupGap / 2, (float) rightX, (float) (getWidth() - pad));
        }
    }
}

void SpacePanEditor::resized()
{
    auto area = getLocalBounds().reduced(pad, 0);
    header = area.removeFromTop(40);

    auto left = area.removeFromLeft(viewW);
    roomView.setBounds(left.removeFromTop(viewH));
    auto under = left.removeFromTop(48).withTrimmedTop(8).withHeight(28);
    for (auto& b : pathButtons)
        b.setBounds(under.removeFromLeft(96));
    snapButton.setBounds(under.removeFromRight(80));
    under.removeFromRight(4);
    earButtons[1].setBounds(under.removeFromRight(92));  // the switch for the ear's path sits just left of Snap
    earButtons[0].setBounds(under.removeFromRight(92));

    area.removeFromLeft(gap);
    rightX = area.getX();
    sectionTitles.assign(kNumSections, {});
    size_t idx = 0;
    for (int s = 0; s < kNumSections; ++s)
    {
        if (s > 0)
            area.removeFromTop(groupGap);
        auto row = area.removeFromTop(sectionH);
        sectionTitles[(size_t) s] = row.removeFromTop(titleH);
        if (s == kNumSections - 1)
            dopplerButton.setBounds(sectionTitles[(size_t) s].withWidth(110));
        for (size_t c = 0; c < kSections[s].size(); ++c, ++idx)
        {
            auto cell = row.removeFromLeft(knobW);
            knobs[idx]->label.setBounds(cell.removeFromTop(labelH));
            knobs[idx]->slider.setBounds(cell.removeFromTop(dial + textH));
        }
    }
}
