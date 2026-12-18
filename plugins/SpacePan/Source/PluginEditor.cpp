#include "PluginEditor.h"
#include <cstring>

namespace {

inline juce::String U(const char* s) { return juce::String(juce::CharPointer_UTF8(s)); }

struct KnobSpec { const char* id; const char* tip; };

// Three sections, each a row of knobs: source position, room, levels
constexpr int kNumSections = 4;
// The last section's title is the Doppler switch itself
const char* kSectionNames[kNumSections] = { "Source", "Room", "Levels", "" };
const std::vector<KnobSpec> kSections[kNumSections] = {
    { { ParamId::azimuth,  u8"音源の左右の向きです。-90° が真左、+90° が真右です。部屋の図の中で音源をドラッグしても動かせます" },
      { ParamId::distance, u8"聴き手から音源までの距離です。近いほど左右の耳の音量差が大きくなります" },
      { ParamId::width,    u8"ステレオの入力を二つの音源として左右に離す量です。100 % で左右に 45° ずつ離れます。モノラルの入力には効きません" },
      { ParamId::depth,    u8"頭の影による左右差の強さです。遠い側の耳の音を最大 6 dB 下げるので、スピーカーで聴いても左右が分かります" },
      { ParamId::itdBand,  u8"この周波数より低い音に、左右の耳に届く時間差を付けます。右端の Full では全帯域に付けます" } },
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

const char* kRoomTip = u8"部屋を上から見た図です。音源をドラッグすると向きと距離が変わります。ダブルクリックで初期の位置に戻ります。右クリックで向きを数値で打ち込めます";

constexpr int pad = 16, leftW = 300, gap = 24;
constexpr int knobW = 101, dial = 64, textH = 18, labelH = 16, titleH = 20;
constexpr int sectionH = titleH + labelH + dial + textH;

} // namespace

// ---------------------------------------------------------------- RoomView

RoomView::RoomView(SpacePanProcessor& p)
    : proc(p), azimuth(p.state.getParameter(ParamId::azimuth)), distance(p.state.getParameter(ParamId::distance))
{
    setTooltip(U(kRoomTip));
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
    startTimerHz(30);
}

RoomView::Geometry RoomView::geometry() const
{
    const auto room = space::Room::fromSize((double) proc.state.getRawParameterValue(ParamId::roomSize)->load());
    // Room: x to the right, y towards the front (drawn upwards). Leave room for the caption at the bottom.
    auto area = getLocalBounds().toFloat().reduced(16.0f);
    area.removeFromBottom(20.0f);
    Geometry geo;
    geo.scale = (float) std::min(area.getWidth() / room.width, area.getHeight() / room.length);
    geo.room = juce::Rectangle<float>(0, 0, (float) room.width * geo.scale, (float) room.length * geo.scale)
                   .withCentre(area.getCentre());
    geo.head = { geo.room.getX() + (float) room.listenerX * geo.scale, geo.room.getBottom() - (float) room.listenerY * geo.scale };
    return geo;
}

void RoomView::paint(juce::Graphics& g)
{
    using namespace ix::colour;
    auto value = [this](const char* id) { return (double) proc.state.getRawParameterValue(id)->load(); };
    const auto room = space::Room::fromSize(value(ParamId::roomSize));
    const auto geo = geometry();
    auto toScreen = [&](double x, double y) {
        return juce::Point<float>(geo.room.getX() + (float) x * geo.scale, geo.room.getBottom() - (float) y * geo.scale);
    };

    g.setColour(display);
    g.fillRoundedRectangle(getLocalBounds().toFloat(), ix::corner);

    // 1 m grid inside the room
    g.setColour(grid);
    for (double x = 1.0; x < room.width; x += 1.0)
        g.drawVerticalLine(juce::roundToInt(toScreen(x, 0).x), geo.room.getY(), geo.room.getBottom());
    for (double y = 1.0; y < room.length; y += 1.0)
        g.drawHorizontalLine(juce::roundToInt(toScreen(0, y).y), geo.room.getX(), geo.room.getRight());
    g.setColour(dim);
    g.drawRect(geo.room, 1.5f);

    // Listener, facing up
    g.setColour(text);
    g.fillEllipse(juce::Rectangle<float>(12.0f, 12.0f).withCentre(geo.head));
    g.drawLine(geo.head.x, geo.head.y - 6.0f, geo.head.x, geo.head.y - 11.0f, 2.0f);

    const double az = value(ParamId::azimuth);
    const double dist = value(ParamId::distance);
    const double spread = value(ParamId::width) * space::kMaxSpreadDeg * proc.stereoness();
    const bool twoSources = spread > 0.5;
    for (int i = 0; i < (twoSources ? 2 : 1); ++i)
    {
        const double a = juce::jlimit(-90.0, 90.0, twoSources ? az + (i == 0 ? -spread : spread) : az)
                       * juce::MathConstants<double>::pi / 180.0;
        const double x = juce::jlimit(0.1, room.width - 0.1, room.listenerX + dist * std::sin(a));
        const double y = juce::jlimit(0.1, room.length - 0.1, room.listenerY + dist * std::cos(a));
        const auto pt = toScreen(x, y);
        g.setColour(lampOn.withAlpha(0.35f));
        g.drawLine(juce::Line<float>(geo.head, pt), 1.0f);
        g.setColour(lampOn);
        g.fillEllipse(juce::Rectangle<float>(dragging ? 14.0f : 12.0f, dragging ? 14.0f : 12.0f).withCentre(pt));
        if (twoSources)
        {
            g.setColour(display);
            g.setFont(juce::FontOptions(9.0f, juce::Font::bold));
            g.drawText(i == 0 ? "L" : "R", juce::Rectangle<float>(12.0f, 12.0f).withCentre(pt), juce::Justification::centred);
        }
    }

    g.setColour(dim);
    g.setFont(juce::FontOptions(12.0f));
    g.drawText(juce::String(room.width, 1) + " x " + juce::String(room.length, 1) + " x "
                   + juce::String(room.height, 1) + " m   RT60 "
                   + juce::String(room.rt60(value(ParamId::absorption), value(ParamId::decay)), 2) + " s",
               getLocalBounds().reduced(8, 6).removeFromBottom(16), juce::Justification::centred);
}

void RoomView::moveSource(juce::Point<float> screen)
{
    const auto geo = geometry();
    const double dx = (screen.x - geo.head.x) / geo.scale;
    const double dy = (geo.head.y - screen.y) / geo.scale;
    // Only the front half exists: anything behind the listener maps to ±90°
    const double deg = juce::jlimit(-90.0, 90.0, juce::radiansToDegrees(std::atan2(dx, std::max(0.0, dy))));
    const double metres = std::sqrt(dx * dx + dy * dy);
    azimuth->setValueNotifyingHost(azimuth->convertTo0to1((float) deg));
    distance->setValueNotifyingHost(distance->convertTo0to1((float) metres));
}

void RoomView::mouseDown(const juce::MouseEvent& e)
{
    if (ix::openOnRightClick(*this, azimuth, e))
        return;
    dragging = true;
    azimuth->beginChangeGesture();
    distance->beginChangeGesture();
    moveSource(e.position);
}

void RoomView::mouseDrag(const juce::MouseEvent& e)
{
    if (dragging)
        moveSource(e.position);
}

void RoomView::mouseUp(const juce::MouseEvent&)
{
    if (!dragging)
        return;
    dragging = false;
    azimuth->endChangeGesture();
    distance->endChangeGesture();
}

void RoomView::mouseDoubleClick(const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
        return;
    for (auto* p : { azimuth, distance })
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
            k->slider.setTooltip(U(spec.tip) + U(u8"。右クリックで数値を打ち込めます"));
            k->label.setText(std::strcmp(spec.id, ParamId::dopplerAmount) == 0 ? juce::String("Amount") : prm->getName(32),
                             juce::dontSendNotification);
            k->label.setFont(juce::FontOptions(13.0f));
            k->label.setJustificationType(juce::Justification::centred);
            addAndMakeVisible(k->label);
            knobs.push_back(std::move(k));
        }
    dopplerButton.setTooltip(U(u8"音源を動かしている間だけ、近づくと高く、離れると低くします。止まった音は距離にかかわらず拍どおりに鳴ります。"
                               u8"オンの間は音が約 59 ms 遅れますが、DAW が補正します"));
    addAndMakeVisible(dopplerButton);
    dopplerAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(proc.state, ParamId::doppler, dopplerButton);
    // Amount stays usable while Doppler is off (it can be set first), but reads as inactive
    dopplerButton.onStateChange = [this] {
        const float a = dopplerButton.getToggleState() ? 1.0f : 0.45f;
        knobs.back()->slider.setAlpha(a);
        knobs.back()->label.setAlpha(a);
    };
    dopplerButton.onStateChange();
    setSize(pad + leftW + gap + 5 * knobW + pad, 40 + kNumSections * sectionH + (kNumSections - 1) * 24 + pad);
}

SpacePanEditor::~SpacePanEditor() { setLookAndFeel(nullptr); }

void SpacePanEditor::paint(juce::Graphics& g)
{
    g.fillAll(ix::colour::face);
    ix::drawHeader(g, header, "SpacePan");
    g.setFont(juce::FontOptions(12.0f, juce::Font::bold));
    for (int s = 0; s < kNumSections; ++s)
    {
        g.setColour(ix::colour::dim);
        g.drawText(kSectionNames[s], sectionTitles[s], juce::Justification::centredLeft);
        if (s > 0)
        {
            g.setColour(ix::colour::faceLine);
            g.drawHorizontalLine(sectionTitles[s].getY() - 12, (float) rightX, (float) (getWidth() - pad));
        }
    }
}

void SpacePanEditor::resized()
{
    auto area = getLocalBounds().reduced(pad, 0);
    header = area.removeFromTop(40);
    area.removeFromBottom(pad);

    roomView.setBounds(area.removeFromLeft(leftW));
    area.removeFromLeft(gap);
    rightX = area.getX();

    size_t idx = 0;
    for (int s = 0; s < kNumSections; ++s)
    {
        if (s > 0)
            area.removeFromTop(24);
        auto row = area.removeFromTop(sectionH);
        sectionTitles[s] = row.removeFromTop(titleH);
        if (s == kNumSections - 1)
            dopplerButton.setBounds(sectionTitles[s].withWidth(110).withSizeKeepingCentre(110, 24));
        for (size_t c = 0; c < kSections[s].size(); ++c, ++idx)
        {
            auto cell = row.removeFromLeft(knobW);
            knobs[idx]->label.setBounds(cell.removeFromTop(labelH));
            knobs[idx]->slider.setBounds(cell.removeFromTop(dial + textH));
        }
    }
}
