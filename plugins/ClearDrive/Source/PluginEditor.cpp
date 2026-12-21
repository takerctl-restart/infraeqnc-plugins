#include "PluginEditor.h"
#include <complex>

namespace {

inline juce::String U(const char* s) { return juce::String(juce::CharPointer_UTF8(s)); }

struct KnobSpec { const char* id; const char* tip; };

// Under the graph: the drive, with Low, Mid and High under their bands
const KnobSpec kDriveKnobs[] = {
    { ParamId::gain,      u8"歪ませる量の基準です。2 段のクリップに半分ずつかかります" },
    { ParamId::low,       u8"120 Hz より低い帯域の歪みを足し引きします" },
    { ParamId::mid,       u8"120 Hz から 2.5 kHz までの帯域の歪みを足し引きします" },
    { ParamId::high,      u8"2.5 kHz より高い帯域の歪みを足し引きします" },
    { ParamId::harmonics, u8"偶数次の倍音を足します。高い帯域ではエキサイターの役目もします" },
};
// To the right
const KnobSpec kOutputKnobs[] = {
    { ParamId::gate,   u8"これより小さい音を消すゲートです" },
    { ParamId::width,  u8"左右に広げる量です。0 % で左右は同じ音になります。どこまで上げても、モノラルにまとめた音は変わりません" },
    { ParamId::output, u8"出力の音量です" },
};
constexpr int kNumDrive = (int) std::size(kDriveKnobs), kNumOutput = (int) std::size(kOutputKnobs);

const char* kCabTip = u8"キャビネットの特性をオンにします。5 kHz より上を一般的なキャビネットより多く残します";
const char* kViewTip = u8"白い線は音色、橙色の線はそのうちキャビネットの分、桃色の帯は歪みの量、灰色は出てくる音です";
const char* kPresetTip = u8"最初から入っているプリセットと、自分で保存したプリセットです";

constexpr int pad = 16, viewW = 600, viewH = 480, gap = 24, rightW = 244;
constexpr int knobW = 72, dial = 44, textH = 18, labelH = 16, titleH = 22;
constexpr int knobH = labelH + dial + textH;
constexpr int rowH = 22;

constexpr double kLowSplitHz = drive::kLowSplitHz, kHighSplitHz = drive::kHighSplitHz;
constexpr double kMinHz = 20.0, kMaxHz = 20000.0;
constexpr int kCurvePoints = 300;
constexpr double kToneRangeDb = 18.0;               // the curve's scale: +-18 dB
constexpr double kDriveMinDb = -24.0, kDriveMaxDb = 78.0; // the bands' scale: every Gain plus offset
constexpr float kPointRadius = 5.5f, kHitRadius = 10.0f;

// Spectrum: a 4096-point FFT of the output, the loudest bin in each column, falling slowly when the sound stops
constexpr int kFftOrder = 12, kFftSize = 1 << kFftOrder, kSpectrumColumns = 200;
constexpr float kSpectrumFloorDb = -90.0f, kSpectrumTopDb = -6.0f; // drawn from the bottom of the graph to its top
constexpr float kSpectrumFallDb = 1.5f;                             // per frame at 30 frames a second

void fft(std::vector<std::complex<float>>& a)
{
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i)
    {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j)
            std::swap(a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1)
    {
        const float ang = -2.0f * juce::MathConstants<float>::pi / (float) len;
        const std::complex<float> wl(std::cos(ang), std::sin(ang));
        for (size_t i = 0; i < n; i += len)
        {
            std::complex<float> w(1.0f, 0.0f);
            for (size_t k = 0; k < len / 2; ++k, w *= wl)
            {
                const auto u = a[i + k], v = a[i + k + len / 2] * w;
                a[i + k] = u + v;
                a[i + k + len / 2] = u - v;
            }
        }
    }
}

const juce::Colour kPink { 0xffd9799f };
const juce::Colour kAxisText { 0xff6f7276 };

} // namespace

// ---------------------------------------------------------------- PresetPanel

PresetPanel::PresetPanel(ClearDriveProcessor& p) : proc(p)
{
    list.setRowHeight(rowH);
    list.setColour(juce::ListBox::backgroundColourId, ix::colour::display);
    list.setColour(juce::ListBox::outlineColourId, juce::Colours::transparentBlack);
    list.getViewport()->setScrollBarThickness(8);
    list.setTooltip(U(kPresetTip));
    saveButton.onClick = [this] { save(); };
    deleteButton.onClick = [this] { remove(); };
    folderButton.onClick = [] {
        PresetManager::folder().createDirectory();
        PresetManager::folder().startAsProcess();
    };
    saveButton.setTooltip(U(u8"今の設定をプリセットとして保存します"));
    deleteButton.setTooltip(U(u8"選んでいる自作のプリセットを消します"));
    folderButton.setTooltip(U(u8"プリセットの保存先のフォルダーを開きます"));
    for (juce::Component* c : { (juce::Component*) &list, (juce::Component*) &saveButton, (juce::Component*) &deleteButton,
                                (juce::Component*) &folderButton })
        addAndMakeVisible(c);
    refresh();
}

void PresetPanel::resized()
{
    auto r = getLocalBounds();
    auto buttons = r.removeFromBottom(26);
    r.removeFromBottom(6);
    list.setBounds(r);
    // Three equal widths across the panel
    constexpr int gapW = 4;
    const int w = (buttons.getWidth() - 2 * gapW) / 3;
    saveButton.setBounds(buttons.removeFromLeft(w));
    buttons.removeFromLeft(gapW);
    deleteButton.setBounds(buttons.removeFromLeft(w));
    buttons.removeFromLeft(gapW);
    folderButton.setBounds(buttons); // takes the pixel or two the division leaves
}

void PresetPanel::refresh()
{
    auto& pm = proc.presets;
    rows.clear();
    rows.push_back({ "Factory", true });
    for (int i = 0; i < pm.numFactory(); ++i)
        rows.push_back({ pm.factoryName(i), false, i });
    const auto users = pm.userNames();
    if (!users.isEmpty())
    {
        rows.push_back({ "User", true });
        for (const auto& n : users)
            rows.push_back({ n, false, -1 });
    }
    list.updateContent();

    const auto current = pm.currentName();
    int selected = -1;
    for (int i = 0; i < (int) rows.size(); ++i)
        if (!rows[(size_t) i].heading && rows[(size_t) i].name == current && selected < 0)
            selected = i;
    if (selected >= 0)
        list.selectRow(selected, true, true);
    else
        list.deselectAllRows();
    deleteButton.setEnabled(selected >= 0 && rows[(size_t) selected].factory < 0);
    list.repaint();
}

void PresetPanel::paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool selected)
{
    if (!juce::isPositiveAndBelow(row, (int) rows.size()))
        return;
    const auto& r = rows[(size_t) row];
    if (r.heading)
    {
        g.setColour(kAxisText);
        g.setFont(juce::FontOptions(11.0f));
        g.drawText(r.name, 10, 0, width - 14, height, juce::Justification::bottomLeft);
        return;
    }
    if (selected)
    {
        g.setColour(ix::colour::text);
        g.fillRect(0, 0, width, height);
    }
    g.setColour(selected ? ix::colour::display : ix::colour::text);
    g.setFont(juce::FontOptions(13.0f));
    g.drawText(r.name, 10, 0, width - 14, height, juce::Justification::centredLeft, true);
}

void PresetPanel::listBoxItemClicked(int row, const juce::MouseEvent&)
{
    if (!juce::isPositiveAndBelow(row, (int) rows.size()) || rows[(size_t) row].heading)
    {
        refresh(); // a heading is not a preset: keep the selection on the loaded one
        return;
    }
    const auto& r = rows[(size_t) row];
    if (r.factory >= 0)
        proc.loadFactoryProgram(r.factory); // the host's program number follows the list
    else
        proc.presets.loadUser(r.name);
    refresh();
}

juce::String PresetPanel::getTooltipForRow(int) { return U(kPresetTip); }

void PresetPanel::save()
{
    auto* w = new juce::AlertWindow("Save preset", "Preset name", juce::MessageBoxIconType::NoIcon, this);
    const auto current = proc.presets.currentName();
    w->addTextEditor("name", proc.presets.isFactoryName(current) ? juce::String() : current);
    w->addButton("Save", 1, juce::KeyPress(juce::KeyPress::returnKey));
    w->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    juce::Component::SafePointer<PresetPanel> safe(this);
    w->enterModalState(true, juce::ModalCallbackFunction::create([safe, w](int result) {
        if (result != 1 || safe == nullptr)
            return;
        const auto name = juce::File::createLegalFileName(w->getTextEditorContents("name").trim());
        auto& pm = safe->proc.presets;
        if (name.isEmpty())
            return;
        if (pm.isFactoryName(name))
        {
            juce::AlertWindow::showAsync(juce::MessageBoxOptions()
                                             .withIconType(juce::MessageBoxIconType::WarningIcon)
                                             .withTitle("Save preset")
                                             .withMessage("\"" + name + "\" is a factory preset name. Choose another name.")
                                             .withButton("OK")
                                             .withAssociatedComponent(safe.getComponent()),
                                         nullptr);
            return;
        }
        auto write = [safe, name] {
            if (safe == nullptr)
                return;
            if (!safe->proc.presets.saveUser(name))
                juce::AlertWindow::showAsync(juce::MessageBoxOptions()
                                                 .withIconType(juce::MessageBoxIconType::WarningIcon)
                                                 .withTitle("Save preset")
                                                 .withMessage("Could not write to " + PresetManager::folder().getFullPathName())
                                                 .withButton("OK")
                                                 .withAssociatedComponent(safe.getComponent()),
                                             nullptr);
            safe->refresh();
        };
        if (pm.userExists(name))
            juce::AlertWindow::showAsync(juce::MessageBoxOptions()
                                             .withIconType(juce::MessageBoxIconType::QuestionIcon)
                                             .withTitle("Save preset")
                                             .withMessage("\"" + name + "\" already exists. Overwrite it?")
                                             .withButton("Overwrite")
                                             .withButton("Cancel")
                                             .withAssociatedComponent(safe.getComponent()),
                                         [write](int r) {
                                             if (r == 1)
                                                 write();
                                         });
        else
            write();
    }), true);
}

void PresetPanel::remove()
{
    const auto name = proc.presets.currentName();
    if (name.isEmpty() || proc.presets.isFactoryName(name) || !proc.presets.userExists(name))
        return;
    juce::Component::SafePointer<PresetPanel> safe(this);
    juce::AlertWindow::showAsync(juce::MessageBoxOptions()
                                     .withIconType(juce::MessageBoxIconType::QuestionIcon)
                                     .withTitle("Delete preset")
                                     .withMessage("Delete \"" + name + "\"? The file is removed from "
                                                  + PresetManager::folder().getFullPathName() + ".")
                                     .withButton("Delete")
                                     .withButton("Cancel")
                                     .withAssociatedComponent(this),
                                 [safe, name](int r) {
                                     if (r != 1 || safe == nullptr)
                                         return;
                                     safe->proc.presets.deleteUser(name);
                                     safe->refresh();
                                 });
}

// ---------------------------------------------------------------- ToneView

float ToneView::Geo::x(double f) const
{
    return left + (right - left) * (float) (std::log(f / kMinHz) / std::log(kMaxHz / kMinHz));
}
double ToneView::Geo::hz(float px) const
{
    return kMinHz * std::pow(kMaxHz / kMinHz, (double) ((px - left) / (right - left)));
}
float ToneView::Geo::yTone(double db) const
{
    return toneTop + (toneBottom - toneTop) * (float) ((kToneRangeDb - db) / (2.0 * kToneRangeDb));
}
float ToneView::Geo::yDrive(double db) const
{
    const double c = juce::jlimit(kDriveMinDb, kDriveMaxDb, db);
    return driveBottom - (driveBottom - driveTop) * (float) ((c - kDriveMinDb) / (kDriveMaxDb - kDriveMinDb));
}

ToneView::ToneView(ClearDriveProcessor& p) : proc(p)
{
    startTimerHz(30);
    timerCallback();
}

ToneView::Geo ToneView::geo() const
{
    const float w = (float) getWidth(), h = (float) getHeight();
    Geo g;
    g.left = 44.0f;
    g.right = w - 12.0f;
    g.toneTop = 16.0f;
    g.toneBottom = 16.0f + (h - 44.0f) * 0.628f;
    g.driveTop = g.toneBottom + 26.0f;
    g.driveBottom = h - 28.0f;
    return g;
}

float ToneView::xOf(double hz) const { return geo().x(hz); }

double ToneView::value(const char* id) const { return proc.state.getRawParameterValue(id)->load(); }

drive::Params ToneView::toneParams() const
{
    drive::Params p;
    p.gainDb = value(ParamId::gain);
    p.lowDb = value(ParamId::low);
    p.midDb = value(ParamId::mid);
    p.highDb = value(ParamId::high);
    p.tightHz = value(ParamId::tight);
    p.mudDb = value(ParamId::mud);
    p.presenceDb = value(ParamId::presence);
    p.leadDb = value(ParamId::lead);
    p.leadHz = value(ParamId::leadFreq);
    p.hiCutHz = value(ParamId::hiCut);
    p.airDb = value(ParamId::air);
    p.cab = value(ParamId::cab) > 0.5;
    return p;
}

bool ToneView::updateSpectrum()
{
    const int n = kFftSize;
    proc.output.read(scopeL, scopeR, n);
    std::vector<std::complex<float>> a((size_t) n);
    for (int i = 0; i < n; ++i)
    {
        const float w = 0.5f - 0.5f * std::cos(2.0f * juce::MathConstants<float>::pi * (float) i / (float) n);
        a[(size_t) i] = { 0.5f * (scopeL[(size_t) i] + scopeR[(size_t) i]) * w, 0.0f };
    }
    fft(a);
    const double fs = proc.outputRate.load(), df = fs / n;
    const float norm = 4.0f / (float) n; // a full-scale sine reads 0 dB
    if (spectrum.size() != (size_t) kSpectrumColumns)
        spectrum.assign((size_t) kSpectrumColumns, kSpectrumFloorDb);
    bool changed = false;
    for (int c = 0; c < kSpectrumColumns; ++c)
    {
        const double f0 = kMinHz * std::pow(kMaxHz / kMinHz, c / (double) kSpectrumColumns);
        const double f1 = kMinHz * std::pow(kMaxHz / kMinHz, (c + 1) / (double) kSpectrumColumns);
        int k0 = juce::jlimit(1, n / 2 - 1, (int) std::floor(f0 / df)), k1 = juce::jlimit(k0, n / 2 - 1, (int) std::ceil(f1 / df));
        float peak = 0.0f;
        for (int k = k0; k <= k1; ++k)
            peak = std::max(peak, std::abs(a[(size_t) k]) * norm);
        const float db = juce::jlimit(kSpectrumFloorDb, 0.0f, 20.0f * std::log10(std::max(peak, 1e-9f)));
        auto& level = spectrum[(size_t) c];
        const float next = std::max(db, level - kSpectrumFallDb);
        changed = changed || std::abs(next - level) > 0.01f;
        level = next;
    }
    return changed;
}

void ToneView::timerCallback()
{
    if (updateSpectrum())
        repaint();
    const auto p = toneParams();
    const bool same = !curve.empty() && p.gainDb == shown.gainDb && p.lowDb == shown.lowDb && p.midDb == shown.midDb
                   && p.highDb == shown.highDb && p.tightHz == shown.tightHz && p.mudDb == shown.mudDb
                   && p.presenceDb == shown.presenceDb && p.leadDb == shown.leadDb && p.leadHz == shown.leadHz
                   && p.hiCutHz == shown.hiCutHz && p.airDb == shown.airDb && p.cab == shown.cab;
    if (same)
        return;
    shown = p;
    curve.resize(kCurvePoints + 1);
    cabCurve.resize(kCurvePoints + 1);
    for (int i = 0; i <= kCurvePoints; ++i)
    {
        const double f = kMinHz * std::pow(kMaxHz / kMinHz, i / (double) kCurvePoints);
        curve[(size_t) i] = drive::toneResponseDb(p, f);
        cabCurve[(size_t) i] = drive::cabResponseDb(f);
    }
    repaint();
}

juce::Point<float> ToneView::pointOf(Item item, const Geo& g) const
{
    double f = 0.0;
    switch (item)
    {
        case Item::Tight:    f = shown.tightHz; break;
        case Item::Mud:      f = 300.0; break;
        case Item::Lead:     f = shown.leadHz; break;
        case Item::Presence: f = 4000.0; break;
        case Item::HiCut:    f = shown.hiCutHz; break;
        case Item::Air:      f = 12000.0; break;
        default:             return {};
    }
    const double db = juce::jlimit(-kToneRangeDb, kToneRangeDb, drive::toneResponseDb(shown, f));
    return { g.x(f), g.yTone(db) };
}

juce::Rectangle<float> ToneView::bandRect(int band, const Geo& g) const
{
    const double lo[3] = { kMinHz, kLowSplitHz, kHighSplitHz }, hi[3] = { kLowSplitHz, kHighSplitHz, kMaxHz };
    const double off[3] = { shown.lowDb, shown.midDb, shown.highDb };
    const float x0 = g.x(lo[band]) + 1.5f, x1 = g.x(hi[band]) - 1.5f, top = g.yDrive(shown.gainDb + off[band]);
    return { x0, top, x1 - x0, g.driveBottom - top };
}

ToneView::Item ToneView::hitTest(juce::Point<float> p, const Geo& g) const
{
    Item best = Item::None;
    float bestD = kHitRadius;
    for (Item it : { Item::Tight, Item::Mud, Item::Lead, Item::Presence, Item::HiCut, Item::Air })
    {
        const float d = pointOf(it, g).getDistanceFrom(p);
        if (d < bestD)
        {
            bestD = d;
            best = it;
        }
    }
    if (best != Item::None)
        return best;
    if (std::abs(p.y - g.yDrive(shown.gainDb)) <= 5.0f && p.x >= g.left - 36.0f && p.x <= g.right)
        return Item::Gain;
    for (int b = 0; b < 3; ++b)
    {
        const auto r = bandRect(b, g);
        if (p.x >= r.getX() && p.x <= r.getRight() && p.y >= r.getY() - 6.0f && p.y <= g.driveBottom)
            return b == 0 ? Item::Low : b == 1 ? Item::Mid : Item::High;
    }
    return Item::None;
}

// The first is the one right-click opens
std::vector<juce::RangedAudioParameter*> ToneView::paramsFor(Item item) const
{
    auto* s = &proc.state;
    switch (item)
    {
        case Item::Tight:    return { s->getParameter(ParamId::tight) };
        case Item::Mud:      return { s->getParameter(ParamId::mud) };
        case Item::Lead:     return { s->getParameter(ParamId::lead), s->getParameter(ParamId::leadFreq) };
        case Item::Presence: return { s->getParameter(ParamId::presence) };
        case Item::HiCut:    return { s->getParameter(ParamId::hiCut) };
        case Item::Air:      return { s->getParameter(ParamId::air) };
        case Item::Gain:     return { s->getParameter(ParamId::gain) };
        case Item::Low:      return { s->getParameter(ParamId::low) };
        case Item::Mid:      return { s->getParameter(ParamId::mid) };
        case Item::High:     return { s->getParameter(ParamId::high) };
        case Item::None:     break;
    }
    return {};
}

juce::String ToneView::labelFor(Item item) const
{
    static const char* names[] = { "", "Tight", "Mud", "Lead", "Presence", "Hi-Cut", "Air" };
    const juce::String name = names[(int) item];
    if (item != hover && item != grab)
        return name;
    const auto ps = paramsFor(item);
    juce::String s = name;
    for (int i = (int) ps.size() - 1; i >= 0; --i) // Lead: the frequency first
        s << "  " << ps[(size_t) i]->getCurrentValueAsText();
    return s;
}

juce::String ToneView::getTooltip()
{
    switch (hover)
    {
        case Item::Tight:    return U(u8"歪ませる前に低音を削るハイパスです。上げるほど低音が締まります");
        case Item::Mud:      return U(u8"300 Hz のこもりを削ります");
        case Item::Lead:     return U(u8"持ち上げる中心の周波数と量です。歪ませる前と後の両方にかかるので、音が前に出て伸びます");
        case Item::Presence: return U(u8"4 kHz を上げ下げします");
        case Item::HiCut:    return U(u8"これより高い音を削ります。Cab を切っても効きます");
        case Item::Air:      return U(u8"12 kHz より上を持ち上げます");
        case Item::Gain:     return U(kDriveKnobs[0].tip);
        case Item::Low:      return U(kDriveKnobs[1].tip);
        case Item::Mid:      return U(kDriveKnobs[2].tip);
        case Item::High:     return U(kDriveKnobs[3].tip);
        case Item::None:     break;
    }
    return U(kViewTip);
}

void ToneView::paint(juce::Graphics& g)
{
    const auto G = geo();
    g.setColour(ix::colour::display);
    g.fillRoundedRectangle(getLocalBounds().toFloat(), ix::corner);

    // Spectrum of the output, behind everything
    if (!spectrum.empty())
    {
        juce::Path fill;
        const float top = G.toneTop, bottom = G.driveBottom;
        fill.startNewSubPath(G.left, bottom);
        for (int c = 0; c < kSpectrumColumns; ++c)
        {
            const float x = G.left + (G.right - G.left) * ((float) c + 0.5f) / (float) kSpectrumColumns;
            const float t = (spectrum[(size_t) c] - kSpectrumFloorDb) / (kSpectrumTopDb - kSpectrumFloorDb);
            fill.lineTo(x, bottom - (bottom - top) * juce::jlimit(0.0f, 1.0f, t));
        }
        fill.lineTo(G.right, bottom);
        fill.closeSubPath();
        g.setColour(ix::colour::dim.withAlpha(0.13f));
        g.fillPath(fill);
    }

    // Grid: frequencies through both halves, dB on the tone half
    g.setFont(juce::FontOptions(11.0f));
    for (double f : { 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0 })
    {
        const float x = G.x(f);
        g.setColour(ix::colour::grid);
        g.drawVerticalLine(juce::roundToInt(x), G.toneTop, G.driveBottom);
        g.setColour(kAxisText);
        g.drawText(f >= 1000.0 ? juce::String((int) (f / 1000.0)) + "k" : juce::String((int) f),
                   juce::Rectangle<float>(x - 20.0f, G.driveBottom + 6.0f, 40.0f, 14.0f), juce::Justification::centred);
    }
    for (int db : { -12, -6, 0, 6, 12 })
    {
        const float y = G.yTone(db);
        g.setColour(db == 0 ? ix::colour::arcTrack : ix::colour::grid);
        g.drawHorizontalLine(juce::roundToInt(y), G.left, G.right);
        g.setColour(kAxisText);
        g.drawText(db > 0 ? "+" + juce::String(db) : juce::String(db), juce::Rectangle<float>(0.0f, y - 7.0f, G.left - 6.0f, 14.0f),
                   juce::Justification::centredRight);
    }
    g.drawText("Tone (dB)", juce::Rectangle<float>(G.left + 4.0f, G.toneTop - 2.0f, 100.0f, 14.0f), juce::Justification::centredLeft);
    g.drawText("Drive (dB)", juce::Rectangle<float>(G.left + 4.0f, G.driveTop - 20.0f, 100.0f, 14.0f), juce::Justification::centredLeft);

    // Drive bands
    const double off[3] = { shown.lowDb, shown.midDb, shown.highDb };
    const char* bandNames[3] = { "Low", "Mid", "High" };
    const Item bandItems[3] = { Item::Low, Item::Mid, Item::High };
    for (int b = 0; b < 3; ++b)
    {
        const auto r = bandRect(b, G);
        const bool hot = hover == bandItems[b] || grab == bandItems[b];
        g.setColour(kPink.withAlpha(hot ? 0.42f : 0.28f));
        g.fillRect(r);
        g.setColour(kPink);
        g.fillRect(r.withHeight(2.5f).translated(0.0f, -1.25f));
        g.setColour(ix::colour::text);
        g.setFont(juce::FontOptions(12.0f));
        g.drawText(juce::String(bandNames[b]) + "  " + (off[b] > 0.0 ? "+" : "") + juce::String(off[b], 1),
                   juce::Rectangle<float>(r.getX(), G.driveBottom - 20.0f, r.getWidth(), 16.0f), // clear of the Gain line
                   juce::Justification::centred);
    }

    // Gain: the level the bands are set against
    {
        const float y = G.yDrive(shown.gainDb);
        const bool hot = hover == Item::Gain || grab == Item::Gain;
        juce::Path line;
        line.startNewSubPath(G.left, y);
        line.lineTo(G.right, y);
        juce::Path dashed;
        const float dash[] = { 5.0f, 4.0f };
        juce::PathStrokeType(hot ? 2.0f : 1.5f).createDashedStroke(dashed, line, dash, 2);
        g.setColour(ix::colour::text);
        g.fillPath(dashed);
        const juce::Rectangle<float> box(G.left - 36.0f, y - 8.0f, 32.0f, 16.0f);
        g.fillRoundedRectangle(box, ix::corner);
        g.setColour(ix::colour::display);
        g.setFont(juce::FontOptions(11.0f, juce::Font::bold));
        g.drawText(juce::String(juce::roundToInt(shown.gainDb)), box, juce::Justification::centred);
        g.setColour(ix::colour::text);
        g.setFont(juce::FontOptions(11.5f));
        g.drawText(hot ? "Gain  " + juce::String(shown.gainDb, 1) + " dB" : juce::String("Gain"),
                   juce::Rectangle<float>(G.left + 4.0f, y - 18.0f, 160.0f, 14.0f), juce::Justification::centredLeft);
    }

    // Tone curve, clipped to its half
    {
        juce::Graphics::ScopedSaveState save(g);
        g.reduceClipRegion(juce::Rectangle<float>(G.left, G.toneTop, G.right - G.left, G.toneBottom - G.toneTop).toNearestInt());
        juce::Path p;
        for (int i = 0; i <= kCurvePoints; ++i)
        {
            const float x = G.left + (G.right - G.left) * (float) i / kCurvePoints;
            const float y = G.yTone(juce::jlimit(-30.0, kToneRangeDb, curve[(size_t) i]));
            if (i == 0)
                p.startNewSubPath(x, y);
            else
                p.lineTo(x, y);
        }
        // The cabinet's part, under the white curve
        if (shown.cab)
        {
            juce::Path c;
            for (int i = 0; i <= kCurvePoints; ++i)
            {
                const float x = G.left + (G.right - G.left) * (float) i / kCurvePoints;
                const float y = G.yTone(cabCurve[(size_t) i]);
                if (i == 0)
                    c.startNewSubPath(x, y);
                else
                    c.lineTo(x, y);
            }
            g.setColour(ix::colour::lampOn.withAlpha(0.85f));
            g.strokePath(c, juce::PathStrokeType(1.5f));
            g.setFont(juce::FontOptions(11.0f));
            g.drawText("Cab", juce::Rectangle<float>(G.right - 40.0f, G.yTone(cabCurve.back()) - 16.0f, 36.0f, 14.0f),
                       juce::Justification::centredRight);
        }
        g.setColour(ix::colour::text);
        g.strokePath(p, juce::PathStrokeType(2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // Points on the curve, with their names
    for (Item it : { Item::Tight, Item::Mud, Item::Lead, Item::Presence, Item::HiCut, Item::Air })
    {
        const auto pt = pointOf(it, G);
        const bool hot = it == hover || it == grab;
        const float r = hot ? 7.0f : kPointRadius;
        g.setColour(hot ? ix::colour::text : ix::colour::display);
        g.fillEllipse(pt.x - r, pt.y - r, 2 * r, 2 * r);
        g.setColour(ix::colour::text);
        g.drawEllipse(pt.x - r, pt.y - r, 2 * r, 2 * r, 1.8f);

        g.setColour(hot ? ix::colour::text : ix::colour::dim);
        g.setFont(juce::FontOptions(hot ? 12.0f : 11.5f));
        const auto text = labelFor(it);
        if (it == Item::HiCut)
            g.drawText(text, juce::Rectangle<float>(pt.x - 209.0f, pt.y - 7.0f, 200.0f, 14.0f), juce::Justification::centredRight);
        else if (it == Item::Air)
            g.drawText(text, juce::Rectangle<float>(pt.x + 9.0f, pt.y - 3.0f, 200.0f, 14.0f), juce::Justification::centredLeft);
        else
        {
            const float y = it == Item::Mud ? pt.y + 9.0f : pt.y - 23.0f;
            g.drawText(text, juce::Rectangle<float>(pt.x - 110.0f, y, 220.0f, 14.0f), juce::Justification::centred);
        }
    }
}

void ToneView::mouseMove(const juce::MouseEvent& e)
{
    const auto h = hitTest(e.position, geo());
    if (h != hover)
    {
        hover = h;
        setMouseCursor(h == Item::None ? juce::MouseCursor::NormalCursor
                       : (h == Item::Tight || h == Item::HiCut) ? juce::MouseCursor::LeftRightResizeCursor
                       : h == Item::Lead ? juce::MouseCursor::UpDownLeftRightResizeCursor
                                         : juce::MouseCursor::UpDownResizeCursor);
        repaint();
    }
}

void ToneView::mouseExit(const juce::MouseEvent&)
{
    if (grab == Item::None && hover != Item::None)
    {
        hover = Item::None;
        repaint();
    }
}

void ToneView::mouseDown(const juce::MouseEvent& e)
{
    const auto hit = hitTest(e.position, geo());
    if (e.mods.isPopupMenu())
    {
        const auto ps = paramsFor(hit);
        ix::openOnRightClick(*this, ps.empty() ? nullptr : ps.front(), e);
        return;
    }
    grab = hit;
    downAt = e.position;
    downValues.clear();
    for (auto* p : paramsFor(grab))
    {
        downValues.push_back(p->convertFrom0to1(p->getValue()));
        p->beginChangeGesture();
    }
    repaint();
}

void ToneView::mouseDrag(const juce::MouseEvent& e)
{
    if (grab == Item::None)
        return;
    const auto G = geo();
    const float dx = e.position.x - downAt.x, dy = downAt.y - e.position.y;
    const double octaves = (double) dx / (G.right - G.left) * std::log2(kMaxHz / kMinHz);
    auto set = [](juce::RangedAudioParameter* p, double v) {
        const auto& range = p->getNormalisableRange();
        p->setValueNotifyingHost(p->convertTo0to1(range.snapToLegalValue((float) juce::jlimit((double) range.start, (double) range.end, v))));
    };
    const auto ps = paramsFor(grab);
    switch (grab)
    {
        case Item::Tight:
        case Item::HiCut:
            set(ps[0], downValues[0] * std::pow(2.0, octaves));
            break;
        case Item::Lead:
            // The curve shows the boost before and after the clipping together
            set(ps[0], downValues[0] + dy / G.pxPerToneDb() / (1.0 + drive::kLeadPreShare));
            set(ps[1], downValues[1] * std::pow(2.0, octaves));
            break;
        case Item::Mud:
        case Item::Presence:
        case Item::Air:
            set(ps[0], downValues[0] + dy / G.pxPerToneDb());
            break;
        case Item::Gain:
        case Item::Low:
        case Item::Mid:
        case Item::High:
            set(ps[0], downValues[0] + dy / G.pxPerDriveDb());
            break;
        case Item::None:
            break;
    }
    timerCallback();
}

void ToneView::mouseUp(const juce::MouseEvent& e)
{
    for (auto* p : paramsFor(grab))
        p->endChangeGesture();
    grab = Item::None;
    hover = hitTest(e.position, geo());
    repaint();
}

void ToneView::mouseDoubleClick(const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
        return;
    for (auto* p : paramsFor(hitTest(e.position, geo())))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost(p->getDefaultValue());
        p->endChangeGesture();
    }
}

// ---------------------------------------------------------------- Editor

ClearDriveEditor::ClearDriveEditor(ClearDriveProcessor& p) : AudioProcessorEditor(&p), proc(p), toneView(p), presets(p)
{
    setLookAndFeel(&lnf);
    addChildComponent(valueEntry);
    addAndMakeVisible(toneView);
    addAndMakeVisible(presets);
    auto addKnob = [this](const KnobSpec& spec) {
        auto k = std::make_unique<Knob>();
        addAndMakeVisible(k->slider); // first, so the text box is made by this editor's look and feel
        k->slider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        k->slider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, knobW, textH);
        k->attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(proc.state, spec.id, k->slider);
        auto* prm = proc.state.getParameter(spec.id);
        k->slider.setDoubleClickReturnValue(true, prm->convertFrom0to1(prm->getDefaultValue()));
        k->slider.param = prm;
        k->slider.setTooltip(U(spec.tip));
        k->label.setText(prm->getName(32), juce::dontSendNotification);
        k->label.setFont(juce::FontOptions(12.0f));
        k->label.setJustificationType(juce::Justification::centred);
        k->label.setMinimumHorizontalScale(0.85f);
        addAndMakeVisible(k->label);
        knobs.push_back(std::move(k));
    };
    for (const auto& s : kDriveKnobs)
        addKnob(s);
    for (const auto& s : kOutputKnobs)
        addKnob(s);
    cabButton.setTooltip(U(kCabTip));
    cabAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(proc.state, ParamId::cab, cabButton);
    addAndMakeVisible(cabButton);
    setSize(pad + viewW + gap + rightW + pad, 40 + viewH + 10 + knobH + pad);
}

ClearDriveEditor::~ClearDriveEditor() { setLookAndFeel(nullptr); }

void ClearDriveEditor::paint(juce::Graphics& g)
{
    g.fillAll(ix::colour::face);
    ix::drawHeader(g, header, "ClearDrive");
    g.setFont(juce::FontOptions(12.0f, juce::Font::bold));
    g.setColour(ix::colour::dim);
    g.drawText("Presets", presetTitle, juce::Justification::centredLeft);
    g.drawText("Output", outputTitle, juce::Justification::centredLeft);
    g.setColour(ix::colour::faceLine);
    g.drawHorizontalLine(outputTitle.getY() - 9, (float) rightX, (float) (getWidth() - pad));
    g.drawHorizontalLine(cabLineY, (float) rightX, (float) (getWidth() - pad));
}

void ClearDriveEditor::resized()
{
    auto area = getLocalBounds().reduced(pad, 0);
    header = area.removeFromTop(40);
    auto left = area.removeFromLeft(viewW);
    toneView.setBounds(left.removeFromTop(viewH));
    left.removeFromTop(10);
    const int rowY = left.getY();

    // Drive row: Gain at the left, Low, Mid and High under their bands, Harmonics at the right
    auto place = [&](int index, int x) {
        knobs[(size_t) index]->label.setBounds(x, rowY, knobW, labelH);
        knobs[(size_t) index]->slider.setBounds(x, rowY + labelH, knobW, dial + textH);
    };
    const int x0 = toneView.getX();
    const int harmonicsX = x0 + viewW - knobW;
    auto under = [&](double lo, double hi) { return x0 + juce::roundToInt(toneView.xOf(std::sqrt(lo * hi))) - knobW / 2; };
    place(0, x0);
    place(1, std::max(x0 + knobW + 4, under(20.0, kLowSplitHz)));
    place(2, under(kLowSplitHz, kHighSplitHz));
    place(3, std::min(harmonicsX - knobW - 4, under(kHighSplitHz, 20000.0)));
    place(4, harmonicsX);

    area.removeFromLeft(gap);
    rightX = area.getX();
    presetTitle = area.removeFromTop(titleH);
    presets.setBounds(area.removeFromTop(266));
    area.removeFromTop(18);
    outputTitle = area.removeFromTop(titleH);
    auto row = area.removeFromTop(knobH);
    for (int i = 0; i < kNumOutput; ++i)
    {
        auto cell = row.removeFromLeft(knobW + 8).withWidth(knobW);
        knobs[(size_t) (kNumDrive + i)]->label.setBounds(cell.removeFromTop(labelH));
        knobs[(size_t) (kNumDrive + i)]->slider.setBounds(cell);
    }
    cabLineY = rowY;
    cabButton.setBounds(rightX, rowY + 10, 110, 26);
}
