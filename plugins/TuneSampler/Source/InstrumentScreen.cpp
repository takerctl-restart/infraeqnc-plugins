#include "InstrumentScreen.h"
#include "Guard.h"
#include "infraeqnc/InfraeqncLookAndFeel.h"

namespace {

using instui::Kind;

juce::Colour colourAttr(const juce::XmlElement& x, const char* name, juce::Colour fallback)
{
    auto t = x.getStringAttribute(name).trim().removeCharacters("#");
    if (t.startsWithIgnoreCase("0x"))
        t = t.substring(2);
    if (t.length() == 6)
        t = "FF" + t;
    return t.length() == 8 && t.containsOnly("0123456789abcdefABCDEF") ? juce::Colour((juce::uint32) t.getHexValue64()) : fallback;
}

juce::Image imageAt(const juce::File& folder, const juce::String& path)
{
    const auto file = guard::within(folder, path);
    return file == juce::File() ? juce::Image() : juce::ImageCache::getFromFile(file);
}

// An image strip's first frame, or the whole image
void drawFrame(juce::Graphics& g, const juce::Image& img, juce::Rectangle<float> box, int frames, bool horizontal, int frame,
               bool keepRatio)
{
    if (!img.isValid())
        return;
    frames = std::max(1, frames);
    frame = juce::jlimit(0, frames - 1, frame);
    const int fw = std::max(1, horizontal ? img.getWidth() / frames : img.getWidth());
    const int fh = std::max(1, horizontal ? img.getHeight() : img.getHeight() / frames);
    const auto part = img.getClippedImage({ horizontal ? frame * fw : 0, horizontal ? 0 : frame * fh, fw, fh });
    g.drawImage(part, box, keepRatio ? juce::RectanglePlacement::centred : juce::RectanglePlacement::stretchToFit);
}

// A knob drawn from a KnobMan image strip
struct SkinLook : juce::LookAndFeel_V4
{
    juce::Image strip;
    int frames = 1;
    bool horizontal = false;
    void drawRotarySlider(juce::Graphics& g, int x, int y, int w, int h, float pos, float, float, juce::Slider&) override
    {
        drawFrame(g, strip, juce::Rectangle<int>(x, y, w, h).toFloat(), frames, horizontal,
                  juce::roundToInt(pos * (float) (frames - 1)), true);
    }
};

// A button that steps through its states
class StateButton : public juce::Component, public juce::SettableTooltipClient
{
public:
    std::function<void(int)> onChoose;
    juce::StringArray names;
    std::vector<std::array<juce::Image, 3>> images;   // per state: main, hover, click (or the button's own)
    bool imageStyle = false;
    juce::Colour textColour { 0xffffffff };
    int state = 0;

    void paint(juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat();
        if (imageStyle && juce::isPositiveAndBelow(state, (int) images.size()))
        {
            const auto& set = images[(size_t) state];
            const auto& img = isMouseButtonDown() && set[2].isValid() ? set[2] : isMouseOver() && set[1].isValid() ? set[1] : set[0];
            g.drawImage(img, r, juce::RectanglePlacement::stretchToFit);
            return;
        }
        g.setColour(juce::Colour(0xff3a3a3a).withMultipliedBrightness(isMouseOver() ? 1.25f : 1.0f));
        g.fillRoundedRectangle(r.reduced(0.5f), 3.0f);
        g.setColour(textColour);
        g.setFont(juce::FontOptions(std::min(14.0f, r.getHeight() * 0.6f)));
        g.drawText(names[state], getLocalBounds().reduced(4, 0), juce::Justification::centred, true);
    }
    void mouseUp(const juce::MouseEvent& e) override
    {
        if (!e.mouseWasDraggedSinceMouseDown() && getLocalBounds().contains(e.getPosition()) && !names.isEmpty())
        {
            state = (state + 1) % std::max(1, (int) names.size());
            repaint();
            if (onChoose)
                onChoose(state);
        }
    }
    void mouseEnter(const juce::MouseEvent&) override { repaint(); }
    void mouseExit(const juce::MouseEvent&) override { repaint(); }
    void mouseDown(const juce::MouseEvent&) override { repaint(); }
};

class XyPad : public juce::Component, public juce::SettableTooltipClient
{
public:
    std::function<void(float, float)> onMove;
    std::function<void(bool)> onGesture;
    float x = 0.0f, y = 0.0f, marker = 10.0f;
    juce::Colour background { 0xff202020 }, outline { 0xff808080 }, markerFill { 0xffffffff }, markerLine { 0xff000000 };

    void paint(juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat();
        g.setColour(background);
        g.fillRect(r);
        g.setColour(outline);
        g.drawRect(r);
        const juce::Point<float> c { r.getX() + x * r.getWidth(), r.getBottom() - y * r.getHeight() };
        const auto m = juce::Rectangle<float>(marker, marker).withCentre(c);
        g.setColour(markerFill);
        g.fillEllipse(m);
        g.setColour(markerLine);
        g.drawEllipse(m, 1.0f);
    }
    void mouseDown(const juce::MouseEvent& e) override { if (onGesture) onGesture(true); mouseDrag(e); }
    void mouseUp(const juce::MouseEvent&) override { if (onGesture) onGesture(false); }
    void mouseDrag(const juce::MouseEvent& e) override
    {
        x = juce::jlimit(0.0f, 1.0f, (float) e.x / (float) std::max(1, getWidth()));
        y = juce::jlimit(0.0f, 1.0f, 1.0f - (float) e.y / (float) std::max(1, getHeight()));
        repaint();
        if (onMove)
            onMove(x, y);
    }
};

// A knob with its name over it (DecentSampler's labeled-knob) or alone (its control)
class LabeledKnob : public juce::Component
{
public:
    juce::Slider slider;
    juce::String label;
    bool showLabel = false;
    juce::Colour textColour { 0xffffffff };
    float textSize = 12.0f;

    LabeledKnob() { addAndMakeVisible(slider); }
    void paint(juce::Graphics& g) override
    {
        if (!showLabel)
            return;
        g.setColour(textColour);
        g.setFont(juce::FontOptions(textSize));
        g.drawFittedText(label, getLocalBounds().removeFromTop(juce::roundToInt(textSize + 4.0f)).reduced(2, 0), juce::Justification::centred, 1, 0.8f);
    }
    void resized() override
    {
        auto r = getLocalBounds();
        if (showLabel)
            r.removeFromTop(juce::roundToInt(textSize + 4.0f));
        slider.setBounds(r);
    }
};

// A menu or a button with its name over it, laid out like the knobs beside it
class LabeledControl : public juce::Component
{
public:
    LabeledControl(juce::String name, std::unique_ptr<juce::Component> c) : label(std::move(name)), control(std::move(c))
    {
        addAndMakeVisible(*control);
    }
    void paint(juce::Graphics& g) override
    {
        g.setColour(ix::colour::dim);
        g.setFont(juce::FontOptions(12.0f));
        g.drawFittedText(label, getLocalBounds().removeFromTop(16).reduced(2, 0), juce::Justification::centred, 1, 0.8f);
    }
    void resized() override { control->setBounds(getLocalBounds().withTrimmedTop(16).withSizeKeepingCentre(getWidth() - 8, 24)); }

private:
    juce::String label;
    std::unique_ptr<juce::Component> control;
};

// A slider drawn from an image of its slot and one of its handle
struct FaderLook : juce::LookAndFeel_V4
{
    juce::Image handle, slot;
    int getSliderThumbRadius(juce::Slider& s) override
    {
        return std::max(1, (s.isVertical() ? handle.getHeight() : handle.getWidth()) / 2);
    }
    void drawLinearSlider(juce::Graphics& g, int, int, int, int, float pos, float, float, juce::Slider::SliderStyle, juce::Slider& s) override
    {
        const auto r = s.getLocalBounds().toFloat();
        g.drawImage(slot, r, juce::RectanglePlacement::stretchToFit);
        const juce::Point<float> at = s.isVertical() ? juce::Point<float>(r.getCentreX(), pos) : juce::Point<float>(pos, r.getCentreY());
        g.drawImage(handle, handle.getBounds().toFloat().withCentre(at));
    }
};

// A menu as ARIA draws it: its words alone, on its own colour
struct PlainMenuLook : ix::LookAndFeel
{
    float textSize = 12.0f;
    juce::Justification place { juce::Justification::centred };
    void drawComboBox(juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& b) override
    {
        g.setColour(b.findColour(juce::ComboBox::backgroundColourId));
        g.fillRect(0, 0, w, h);
        if (b.isMouseOver(true))
        {
            g.setColour(b.findColour(juce::ComboBox::textColourId).withAlpha(0.5f));
            g.drawRect(0, 0, w, h);
        }
    }
    juce::Font getComboBoxFont(juce::ComboBox&) override { return juce::Font(juce::FontOptions(textSize)); }
    void positionComboBoxText(juce::ComboBox& b, juce::Label& l) override
    {
        l.setBounds(b.getLocalBounds());
        l.setBorderSize({ 0, 2, 0, 2 });
        l.setMinimumHorizontalScale(0.7f);
        l.setFont(getComboBoxFont(b));
        l.setJustificationType(place);
    }
};

float letterHeight(const aria::Part& p) { return p.small ? 10.5f : 11.5f; }

} // namespace

// ---------------------------------------------------------------- an SFZ's screen in its ARIA bank

class InstrumentScreen::AriaCanvas : public juce::Component
{
public:
    AriaCanvas(SamplerProcessor& p, instui::Model& m) : proc(p), model(m)
    {
        const auto& screen = m.ariaScreen;
        setSize(screen.width, screen.height);
        setInterceptsMouseClicks(false, true);
        for (const auto& part : screen.parts)
        {
            Shown s;
            s.part = &part;
            if (part.picture != juce::File())
                s.picture = juce::ImageCache::getFromFile(part.picture);
            s.element = part.cc >= 0 ? m.elementForCc(part.cc) : -1;
            add(s);
            shown.push_back(std::move(s));
        }
    }

    // Every picture the screen asks for could be read
    static bool complete(const aria::Screen& screen)
    {
        using P = aria::Part;
        return !screen.parts.empty() && std::all_of(screen.parts.begin(), screen.parts.end(), [](const P& p) {
            auto good = [](const juce::File& f) { return juce::ImageCache::getFromFile(f).isValid(); };
            return p.kind == P::text || p.kind == P::menu || (good(p.picture) && (p.kind != P::slider || good(p.slot)));
        });
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(juce::Colours::black);
        for (const auto& s : shown)
        {
            const auto& p = *s.part;
            if (p.kind == aria::Part::image)
            {
                g.setOpacity(1.0f);
                g.drawImage(s.picture, p.box, juce::RectanglePlacement::stretchToFit);
            }
            else if (p.kind == aria::Part::text)
            {
                g.setColour(p.ink);
                g.setFont(juce::FontOptions(letterHeight(p)));
                g.drawFittedText(p.words, p.box.toNearestInt(), p.place, 1, 0.7f);
            }
        }
    }

    // The controls follow their values, whoever moved them
    void follow()
    {
        for (auto& s : shown)
        {
            if (s.component == nullptr || s.component->isMouseButtonDown(true))
                continue;
            const float v = model.ccValue(s.element);
            if (s.slider != nullptr)
                s.slider->setValue(v, juce::dontSendNotification);
            else if (s.menu != nullptr)
                s.menu->setSelectedId(nearest(s.part->choices, v) + 1, juce::dontSendNotification);
            else if (s.button != nullptr && s.button->state != (v >= 0.5f ? 1 : 0))
            {
                s.button->state = v >= 0.5f ? 1 : 0;
                s.button->repaint();
            }
        }
    }

private:
    struct Shown
    {
        const aria::Part* part = nullptr;
        juce::Image picture;
        int element = -1;
        std::unique_ptr<juce::LookAndFeel> look;   // outlives the component that uses it
        std::unique_ptr<juce::Component> component;
        juce::Slider* slider = nullptr;
        juce::ComboBox* menu = nullptr;
        StateButton* button = nullptr;
    };

    static int nearest(const std::vector<std::pair<juce::String, float>>& choices, float v)
    {
        int best = 0;
        for (int i = 1; i < (int) choices.size(); ++i)
            if (std::abs(choices[(size_t) i].second - v) < std::abs(choices[(size_t) best].second - v))
                best = i;
        return best;
    }

    void move(int element, float cc) { proc.setControl(element, 0, model.elementValue(element, cc)); }
    void choose(int element, float cc)
    {
        proc.beginControl(element, 0);
        move(element, cc);
        proc.endControl(element, 0);
    }

    void add(Shown& s)
    {
        if (s.element < 0)
            return;
        const auto& p = *s.part;
        const int element = s.element;
        auto box = p.box.toNearestInt();
        if (p.kind == aria::Part::knob || p.kind == aria::Part::slider)
        {
            auto slider = std::make_unique<juce::Slider>();
            if (p.kind == aria::Part::knob)
            {
                box.setSize(s.picture.getWidth(), s.picture.getHeight() / p.frames);
                slider->setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
                auto look = std::make_unique<SkinLook>();
                look->strip = s.picture;
                look->frames = p.frames;
                s.look = std::move(look);
            }
            else
            {
                slider->setSliderStyle(p.vertical ? juce::Slider::LinearVertical : juce::Slider::LinearHorizontal);
                auto look = std::make_unique<FaderLook>();
                look->handle = s.picture;
                look->slot = juce::ImageCache::getFromFile(p.slot);
                s.look = std::move(look);
            }
            slider->setLookAndFeel(s.look.get());
            slider->setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
            slider->setRange(0.0, 1.0);
            slider->setNumDecimalPlacesToDisplay(2);
            slider->setDoubleClickReturnValue(true, model.targets[(size_t) element].first.value_or(0.0));
            slider->onDragStart = [this, element] { proc.beginControl(element, 0); };
            slider->onDragEnd = [this, element] { proc.endControl(element, 0); };
            slider->onValueChange = [this, element, sp = slider.get()] { move(element, (float) sp->getValue()); };
            s.slider = slider.get();
            s.component = std::move(slider);
        }
        else if (p.kind == aria::Part::button)
        {
            // Two pictures, one over the other: off, on
            auto b = std::make_unique<StateButton>();
            b->names = { "Off", "On" };
            b->imageStyle = true;
            const int w = s.picture.getWidth(), h = s.picture.getHeight() / 2;
            for (int i = 0; i < 2; ++i)
                b->images.push_back({ s.picture.getClippedImage({ 0, i * h, w, h }), juce::Image(), juce::Image() });
            if (box.isEmpty())
                box.setSize(w, h);
            b->onChoose = [this, element](int state) { choose(element, (float) state); };
            s.button = b.get();
            s.component = std::move(b);
        }
        else
        {
            auto m = std::make_unique<juce::ComboBox>();
            auto look = std::make_unique<PlainMenuLook>();
            look->textSize = letterHeight(p);
            look->place = p.place;
            s.look = std::move(look);
            m->setLookAndFeel(s.look.get());
            for (int i = 0; i < (int) p.choices.size(); ++i)
                m->addItem(p.choices[(size_t) i].first, i + 1);
            m->setColour(juce::ComboBox::textColourId, p.ink);
            m->setColour(juce::ComboBox::backgroundColourId, p.back);
            m->onChange = [this, element, part = &p, mp = m.get()] {
                if (const int i = mp->getSelectedId() - 1; i >= 0)
                    choose(element, part->choices[(size_t) i].second);
            };
            s.menu = m.get();
            s.component = std::move(m);
        }
        s.component->setBounds(box);
        addAndMakeVisible(*s.component);
    }

    SamplerProcessor& proc;
    instui::Model& model;
    std::vector<Shown> shown;
};

// ---------------------------------------------------------------- the drawing surface of a DecentSampler screen

class InstrumentScreen::Canvas : public juce::Component
{
public:
    explicit Canvas(instui::Model& m) : model(m)
    {
        setSize(m.width, m.height);
        setInterceptsMouseClicks(false, true);
        background = m.backgroundImage.existsAsFile() ? juce::ImageCache::getFromFile(m.backgroundImage) : juce::Image();
    }
    void paint(juce::Graphics& g) override
    {
        g.fillAll(model.background);
        if (background.isValid())
            g.drawImage(background, getLocalBounds().toFloat(), juce::RectanglePlacement::stretchToFit);
        for (int i = 0; i < (int) model.elements.size(); ++i)
        {
            const auto& e = model.elements[(size_t) i];
            if (!model.visible(i))
                continue;
            const auto& x = e.xml;
            switch (e.kind)
            {
                case Kind::image:
                {
                    const auto img = imageAt(model.folder, x.getStringAttribute("path"));
                    const bool strip = x.hasAttribute("numFrames");
                    g.setOpacity((float) guard::number(x, "opacity", 1.0));
                    drawFrame(g, img, e.box, strip ? x.getIntAttribute("numFrames", 1) : 1,
                              x.getStringAttribute("sourceFormat").startsWith("horizontal"), 0,
                              !x.getStringAttribute("aspectRatioMode").equalsIgnoreCase("stretch"));
                    g.setOpacity(1.0f);
                    break;
                }
                case Kind::label:
                {
                    juce::Justification just = juce::Justification::centred;
                    const auto h = x.getStringAttribute("hAlign").toLowerCase(), v = x.getStringAttribute("vAlign").toLowerCase();
                    const int hf = h == "left" ? juce::Justification::left : h == "right" ? juce::Justification::right : juce::Justification::horizontallyCentred;
                    const int vf = v == "top" ? juce::Justification::top : v == "bottom" ? juce::Justification::bottom : juce::Justification::verticallyCentred;
                    just = juce::Justification(hf | vf);
                    g.setColour(colourAttr(x, "textColor", juce::Colours::white));
                    g.setFont(juce::FontOptions((float) guard::number(x, "textSize", 12.0)));
                    g.drawFittedText(x.getStringAttribute("text"), e.box.toNearestInt(), just, 3);
                    break;
                }
                case Kind::rect:
                    g.setColour(colourAttr(x, "fillColor", juce::Colour(0xff808080)));
                    g.fillRect(e.box);
                    if (guard::number(x, "borderThickness") > 0.0)
                    {
                        g.setColour(colourAttr(x, "borderColor", juce::Colours::transparentBlack));
                        g.drawRect(e.box, (float) guard::number(x, "borderThickness"));
                    }
                    break;
                case Kind::line:
                    g.setColour(colourAttr(x, "lineColor", juce::Colours::white));
                    g.drawLine(e.line, (float) guard::number(x, "lineThickness", 1.0));
                    break;
                default:
                    break;
            }
        }
    }

private:
    instui::Model& model;
    juce::Image background;
};

// ---------------------------------------------------------------- one control

struct InstrumentScreen::Widget
{
    int index = 0;
    Kind kind = Kind::knob;
    std::unique_ptr<juce::Component> component;
    std::unique_ptr<juce::LookAndFeel> look;
    LabeledKnob* knob = nullptr;
    juce::ComboBox* menu = nullptr;
    StateButton* button = nullptr;
    XyPad* pad = nullptr;
    float disabledOpacity = 0.5f;
    bool shownVisible = true, shownEnabled = true;
};

InstrumentScreen::InstrumentScreen(SamplerProcessor& p) : proc(p) { setOpaque(false); }

// An SFZ's image over its controls, as tall as they need
class InstrumentScreen::Rows : public juce::Component
{
public:
    juce::Image image;
    juce::Rectangle<int> imageArea;
    void paint(juce::Graphics& g) override
    {
        if (image.isValid())
            g.drawImage(image, imageArea.toFloat(), juce::RectanglePlacement::centred | juce::RectanglePlacement::onlyReduceInSize);
    }
};

InstrumentScreen::~InstrumentScreen()
{
    // The widgets' looks go after the widgets that use them
    for (auto& w : widgets)
        if (w != nullptr)
            w->component.reset();
}

bool InstrumentScreen::rebuild()
{
    stopTimer();
    for (auto& w : widgets)
        if (w != nullptr)
            w->component.reset();
    widgets.clear();
    canvas.reset();
    scroller.setViewedComponent(nullptr, false);
    scroller.setVisible(false);
    rows.reset();
    aria.reset();   // before the model it draws
    shownLoad = proc.loadCount();
    model = proc.screen();
    drawable = model != nullptr && AriaCanvas::complete(model->ariaScreen);
    if (model == nullptr)
    {
        repaint();
        return false;
    }
    if (drawable && ownScreen)
    {
        aria = std::make_unique<AriaCanvas>(proc, *model);
        addAndMakeVisible(*aria);
        layout();
        timerCallback();
        startTimerHz(15);
        repaint();
        return true;
    }
    juce::Component* parent = this;
    if (!model->generic)
    {
        canvas = std::make_unique<Canvas>(*model);
        addAndMakeVisible(*canvas);
        parent = canvas.get();
    }
    else
    {
        rows = std::make_unique<Rows>();
        if (model->backgroundImage.existsAsFile())
            rows->image = juce::ImageCache::getFromFile(model->backgroundImage);
        scroller.setViewedComponent(rows.get(), false);
        scroller.setScrollBarsShown(true, false);
        scroller.setScrollBarThickness(8);
        scroller.setViewPosition(0, 0);
        addAndMakeVisible(scroller);
        parent = rows.get();
    }

    for (int i = 0; i < (int) model->elements.size(); ++i)
    {
        const auto& e = model->elements[(size_t) i];
        if (!e.interactive())
        {
            widgets.push_back(nullptr);
            continue;
        }
        auto w = std::make_unique<Widget>();
        w->index = i;
        w->kind = e.kind;
        const auto& x = e.xml;
        w->disabledOpacity = (float) guard::number(x, "disabledOpacity", 0.5);
        const auto tip = x.getStringAttribute("tooltip");
        if (e.kind == Kind::knob)
        {
            auto k = std::make_unique<LabeledKnob>();
            auto& s = k->slider;
            k->label = x.getStringAttribute("label");
            k->showLabel = model->generic || x.getBoolAttribute("showLabel", x.getTagName() == "labeled-knob");
            k->textColour = model->generic ? ix::colour::dim : colourAttr(x, "textColor", juce::Colours::white);
            k->textSize = model->generic ? 12.0f : (float) guard::number(x, "textSize", 12.0);
            const auto style = x.getStringAttribute("style", "rotary_vertical_drag").toLowerCase();
            using S = juce::Slider;
            S::SliderStyle st = S::RotaryVerticalDrag;
            if (style == "linear_bar") st = S::LinearBar;
            else if (style == "linear_bar_vertical") st = S::LinearBarVertical;
            else if (style == "linear_horizontal") st = S::LinearHorizontal;
            else if (style == "linear_vertical") st = S::LinearVertical;
            else if (style.endsWith("horizontal_vertical_drag")) st = S::RotaryHorizontalVerticalDrag;
            else if (style.endsWith("horizontal_drag")) st = S::RotaryHorizontalDrag;
            s.setSliderStyle(st);
            const bool labeled = model->generic || x.getTagName() == "labeled-knob";
            s.setTextBoxStyle(labeled && st != S::LinearBar && st != S::LinearBarVertical ? S::TextBoxBelow : S::NoTextBox,
                              true, 60, 16);
            const double lo = std::min(e.minValue, e.maxValue), hi = std::max(e.minValue, e.maxValue);
            s.setRange(lo, hi > lo ? hi : lo + 1.0, e.whole ? 1.0 : 0.0);
            s.setNumDecimalPlacesToDisplay(e.whole ? 0 : hi - lo >= 100.0 ? 0 : hi - lo >= 10.0 ? 1 : 2);
            s.setDoubleClickReturnValue(true, guard::number(x, "defaultValue", e.initial));
            if (model->generic)
            {
                // Like the common knobs beside it: the value as plain text
                s.setColour(S::textBoxOutlineColourId, juce::Colours::transparentBlack);
                s.setColour(S::textBoxBackgroundColourId, juce::Colours::transparentBlack);
            }
            else
            {
                auto look = std::make_unique<SkinLook>();
                if (style.startsWith("custom_skin"))
                {
                    look->strip = imageAt(model->folder, x.getStringAttribute("customSkinImage"));
                    look->frames = std::max(1, x.getIntAttribute("customSkinNumFrames", 1));
                    look->horizontal = x.getStringAttribute("customSkinImageOrientation").equalsIgnoreCase("horizontal");
                }
                else
                    look.reset();
                const auto text = colourAttr(x, "textColor", juce::Colours::white);
                s.setColour(S::textBoxTextColourId, text);
                s.setColour(S::textBoxOutlineColourId, juce::Colours::transparentBlack);
                s.setColour(S::textBoxBackgroundColourId, juce::Colours::transparentBlack);
                const auto fore = colourAttr(x, "trackForegroundColor", juce::Colour(0xffd0d0d0));
                const auto back = colourAttr(x, "trackBackgroundColor", juce::Colour(0xff505050));
                s.setColour(S::rotarySliderFillColourId, fore);
                s.setColour(S::trackColourId, fore);
                s.setColour(S::rotarySliderOutlineColourId, back);
                s.setColour(S::backgroundColourId, back);
                s.setColour(S::thumbColourId, fore);
                if (look != nullptr)
                    s.setLookAndFeel(look.get());
                w->look = std::move(look);
            }
            s.setValue(model->get(i), juce::dontSendNotification);
            s.setTooltip(tip);
            s.onDragStart = [this, i] { proc.beginControl(i, 0); };
            s.onDragEnd = [this, i] { proc.endControl(i, 0); };
            s.onValueChange = [this, i, sp = &s] { proc.setControl(i, 0, sp->getValue()); };
            w->knob = k.get();
            w->component = std::move(k);
        }
        else if (e.kind == Kind::button)
        {
            auto b = std::make_unique<StateButton>();
            b->names = e.choices;
            b->imageStyle = x.getStringAttribute("style").equalsIgnoreCase("image");
            const auto main = imageAt(model->folder, x.getStringAttribute("mainImage"));
            const auto hover = imageAt(model->folder, x.getStringAttribute("hoverImage"));
            const auto click = imageAt(model->folder, x.getStringAttribute("clickImage"));
            int n = 0;
            for (const auto* st : x.getChildWithTagNameIterator("state"))
            {
                auto own = [&](const char* name, const juce::Image& fallback) {
                    const auto img = imageAt(model->folder, st->getStringAttribute(name));
                    return img.isValid() ? img : fallback;
                };
                b->images.push_back({ own("mainImage", main), own("hoverImage", hover), own("clickImage", click) });
                ++n;
            }
            b->textColour = colourAttr(x, "textColor", juce::Colours::white);
            b->state = juce::roundToInt(model->get(i));
            b->setTooltip(tip);
            b->onChoose = [this, i](int state) {
                proc.beginControl(i, 0);
                proc.setControl(i, 0, state);
                proc.endControl(i, 0);
            };
            w->button = b.get();
            w->component = std::move(b);
        }
        else if (e.kind == Kind::menu)
        {
            auto m = std::make_unique<juce::ComboBox>();
            for (int o = 0; o < e.choices.size(); ++o)
                m->addItem(e.choices[o], o + 1);
            m->setTextWhenNothingSelected(x.getStringAttribute("placeholderText"));
            m->setColour(juce::ComboBox::textColourId, colourAttr(x, "textColor", juce::Colours::white));
            m->setColour(juce::ComboBox::backgroundColourId, colourAttr(x, "backgroundColor", juce::Colour(0xff303030)));
            m->setColour(juce::ComboBox::outlineColourId, juce::Colours::transparentBlack);
            m->setSelectedId(juce::roundToInt(model->get(i)), juce::dontSendNotification);
            m->setTooltip(tip);
            m->onChange = [this, i, mp = m.get()] {
                proc.beginControl(i, 0);
                proc.setControl(i, 0, mp->getSelectedId());
                proc.endControl(i, 0);
            };
            w->menu = m.get();
            w->component = std::move(m);
        }
        else if (e.kind == Kind::xypad)
        {
            auto p = std::make_unique<XyPad>();
            p->marker = (float) guard::number(x, "markerDiameter", 10.0);
            p->background = colourAttr(x, "bgColor", p->background);
            p->outline = colourAttr(x, "outlineColor", p->outline);
            p->markerFill = colourAttr(x, "markerFillColor", p->markerFill);
            p->markerLine = colourAttr(x, "markerOutlineColor", p->markerLine);
            p->x = (float) model->get(i, 0);
            p->y = (float) model->get(i, 1);
            p->setTooltip(tip);
            p->onGesture = [this, i](bool start) {
                for (int axis = 0; axis < 2; ++axis)
                    start ? proc.beginControl(i, axis) : proc.endControl(i, axis);
            };
            p->onMove = [this, i](float px, float py) {
                proc.setControl(i, 0, px);
                proc.setControl(i, 1, py);
            };
            w->pad = p.get();
            w->component = std::move(p);
        }
        if (!model->generic)
            w->component->setBounds(e.box.toNearestInt());
        else if (e.kind != Kind::knob)
            w->component = std::make_unique<LabeledControl>(x.getStringAttribute("label"), std::move(w->component));
        parent->addAndMakeVisible(*w->component);
        widgets.push_back(std::move(w));
    }
    layout();
    timerCallback();
    startTimerHz(15);
    repaint();
    return true;
}

void InstrumentScreen::showOwnScreen(bool own)
{
    if (own == ownScreen)
        return;
    ownScreen = own;
    if (drawable && !stale())
        rebuild();
}

void InstrumentScreen::resized() { layout(); }

void InstrumentScreen::layout()
{
    if (model == nullptr)
        return;
    const auto area = getLocalBounds().reduced(16);
    if (auto* drawn = aria != nullptr ? (juce::Component*) aria.get() : canvas.get())
    {
        // The screen at its own size, scaled down (never up) to fit and centred
        const float scale = std::min(1.0f, std::min((float) area.getWidth() / (float) drawn->getWidth(),
                                                    (float) area.getHeight() / (float) drawn->getHeight()));
        const float w = (float) drawn->getWidth() * scale, h = (float) drawn->getHeight() * scale;
        drawn->setTransform(juce::AffineTransform::scale(scale).translated((float) area.getX() + ((float) area.getWidth() - w) * 0.5f,
                                                                           (float) area.getY() + ((float) area.getHeight() - h) * 0.5f));
        return;
    }
    if (rows == nullptr)
        return;
    // An SFZ: its controls in rows at the bottom, its image over them. More than fit scroll, the image with them.
    constexpr int cellW = 101, cellH = 82, rowH = 92, gap = 8;   // room between a value and the name under it
    const int perRow = std::max(1, area.getWidth() / cellW);
    int count = 0;
    for (auto& w : widgets)
        if (w != nullptr)
            ++count;
    const int needed = (count + perRow - 1) / perRow * rowH;
    const bool scrolls = needed > area.getHeight();
    int imageH = area.getHeight() - needed - gap;
    if (scrolls)
        imageH = rows->image.isValid() ? std::min(area.getHeight() / 2, rows->image.getHeight()) : -gap;
    scroller.setBounds(area.withRight(area.getRight() + 12));   // the scroll bar in the margin, clear of the controls
    rows->setSize(area.getWidth(), std::max(area.getHeight(), imageH + gap + needed));
    rows->imageArea = { 0, 0, area.getWidth(), std::max(0, imageH) };
    int n = 0;
    for (auto& w : widgets)
    {
        if (w == nullptr)
            continue;
        const int row = n / perRow, col = n % perRow;
        // Rows shorter than the others are centred while everything is in view; in a list they start at the left
        const int inRow = scrolls ? perRow : std::min(perRow, count - row * perRow);
        const int x0 = (area.getWidth() - inRow * cellW) / 2;
        w->component->setBounds(x0 + col * cellW, imageH + gap + row * rowH, cellW, cellH);
        if (w->knob != nullptr)
            w->knob->slider.setScrollWheelEnabled(!scrolls);   // the wheel moves the list, not the knob under it
        ++n;
    }
}

void InstrumentScreen::paint(juce::Graphics& g)
{
    g.setColour(ix::colour::display);
    g.fillRoundedRectangle(getLocalBounds().toFloat(), ix::corner);
}

void InstrumentScreen::timerCallback()
{
    // The controls follow their values (moved by the host, MIDI or another control) and their flags
    if (model == nullptr || stale())
        return;
    if (aria != nullptr)
    {
        aria->follow();
        return;
    }
    bool drawn = false;
    for (int i = 0; i < (int) model->elements.size(); ++i)
    {
        const bool visible = model->visible(i), enabled = model->enabled(i);
        auto* w = juce::isPositiveAndBelow(i, (int) widgets.size()) ? widgets[(size_t) i].get() : nullptr;
        if (w == nullptr)
        {
            drawn = true;
            continue;
        }
        auto& c = *w->component;
        if (c.isVisible() != visible)
            c.setVisible(visible);
        if (c.isEnabled() != enabled)
        {
            c.setEnabled(enabled);
            c.setAlpha(enabled ? 1.0f : w->disabledOpacity);
        }
        if (c.isMouseButtonDown(true))
            continue;
        const double v = model->get(i);
        if (w->knob != nullptr && w->knob->slider.getValue() != v)
            w->knob->slider.setValue(v, juce::dontSendNotification);
        else if (w->menu != nullptr && w->menu->getSelectedId() != juce::roundToInt(v))
            w->menu->setSelectedId(juce::roundToInt(v), juce::dontSendNotification);
        else if (w->button != nullptr && w->button->state != juce::roundToInt(v))
        {
            w->button->state = juce::roundToInt(v);
            w->button->repaint();
        }
        else if (w->pad != nullptr && (w->pad->x != (float) v || w->pad->y != (float) model->get(i, 1)))
        {
            w->pad->x = (float) v;
            w->pad->y = (float) model->get(i, 1);
            w->pad->repaint();
        }
    }
    // What is only drawn may be shown or hidden by a control
    if (drawn && canvas != nullptr)
    {
        juce::BigInteger now;
        for (int i = 0; i < (int) model->elements.size(); ++i)
            if (model->visible(i))
                now.setBit(i);
        if (now != shownFlags)
        {
            shownFlags = now;
            canvas->repaint();
        }
    }
}
