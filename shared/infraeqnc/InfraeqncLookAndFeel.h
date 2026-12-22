// The look shared by every infraeqnc plugin: a neutral grey faceplate, dark knobs with a pointer line,
// dark display windows for scopes and meters, and colour only where it carries meaning
// (amber "on" lamps, meter colours). The demo pages mirror these values in site/assets/style.css (--ix-*).
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace ix
{
namespace colour
{
    const juce::Colour face      { 0xff2e3033 };  // faceplate
    const juce::Colour faceLine  { 0xff45484d };  // dividers on the faceplate
    const juce::Colour display   { 0xff151618 };  // scope and meter windows
    const juce::Colour grid      { 0xff2a2c30 };  // lines inside a display
    const juce::Colour text      { 0xffe6e5e1 };
    const juce::Colour dim       { 0xff9b9da1 };
    const juce::Colour knobBody  { 0xff1c1d20 };
    const juce::Colour knobRim   { 0xff4b4e53 };
    const juce::Colour pointer   { 0xfff1f0ea };
    const juce::Colour arcTrack  { 0xff3a3c41 };
    const juce::Colour arcValue  { 0xffc9cacc };
    const juce::Colour lampOn    { 0xfff0a43a };  // amber: on / engaged
    const juce::Colour lampOff   { 0xff4a4237 };
    const juce::Colour button    { 0xff3a3c40 };  // raised switch cap
    const juce::Colour buttonRim { 0xff55585e };
    const juce::Colour trace     { 0xffa9d38f };  // scope phosphor
    const juce::Colour good      { 0xff7cc36b };  // meters: in phase
    const juce::Colour bad       { 0xffe0605a };  // meters: out of phase
} // namespace colour

constexpr float corner = 2.0f;

class LookAndFeel : public juce::LookAndFeel_V4
{
public:
    LookAndFeel()
    {
        using namespace colour;
        setColour (juce::ResizableWindow::backgroundColourId, face);
        setColour (juce::Label::textColourId, dim);
        setColour (juce::Slider::textBoxTextColourId, text);
        setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
        setColour (juce::Slider::textBoxHighlightColourId, lampOn.withAlpha (0.4f));
        setColour (juce::TextEditor::focusedOutlineColourId, knobRim);
        setColour (juce::TextEditor::backgroundColourId, display);
        setColour (juce::CaretComponent::caretColourId, text);
        setColour (juce::ScrollBar::thumbColourId, dim.withAlpha (0.5f));
        setColour (juce::ToggleButton::textColourId, text);
        setColour (juce::PopupMenu::backgroundColourId, display);
        setColour (juce::PopupMenu::textColourId, text);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, knobRim);
        setColour (juce::ComboBox::backgroundColourId, display);
        setColour (juce::ComboBox::outlineColourId, knobRim);
        setColour (juce::ComboBox::textColourId, text);
        setColour (juce::ComboBox::arrowColourId, dim);
        setColour (juce::TextButton::buttonColourId, button);
        setColour (juce::TextButton::textColourOffId, text);
        setColour (juce::TextEditor::outlineColourId, knobRim);
        setColour (juce::TextEditor::textColourId, text);
        setColour (juce::AlertWindow::backgroundColourId, face);
        setColour (juce::AlertWindow::textColourId, text);
        setColour (juce::AlertWindow::outlineColourId, knobRim);
    }

    // Dark knob with a light pointer line; a thin neutral arc outside shows where the value sits in its range.
    void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                           float startAngle, float endAngle, juce::Slider& s) override
    {
        using namespace colour;
        const auto box = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (2.0f);
        const float r = juce::jmin (box.getWidth(), box.getHeight()) * 0.5f;
        const auto c = box.getCentre();
        const float angle = startAngle + pos * (endAngle - startAngle);
        const bool on = s.isEnabled();

        const float arcR = r - 1.5f;
        juce::Path track, value;
        track.addCentredArc (c.x, c.y, arcR, arcR, 0.0f, startAngle, endAngle, true);
        g.setColour (arcTrack);
        g.strokePath (track, juce::PathStrokeType (2.0f));
        if (pos > 0.001f)
        {
            value.addCentredArc (c.x, c.y, arcR, arcR, 0.0f, startAngle, angle, true);
            // A slider may name its own arc colour (e.g. a band colour); otherwise the neutral one
            const auto arc = s.isColourSpecified (juce::Slider::rotarySliderFillColourId)
                                 ? s.findColour (juce::Slider::rotarySliderFillColourId) : arcValue;
            g.setColour (arc.withAlpha (on ? 1.0f : 0.4f));
            g.strokePath (value, juce::PathStrokeType (2.0f));
        }

        const float bodyR = r * 0.74f;
        g.setColour (knobBody);
        g.fillEllipse (juce::Rectangle<float> (bodyR * 2, bodyR * 2).withCentre (c));
        g.setColour (s.isMouseOverOrDragging() && on ? knobRim.brighter (0.3f) : knobRim);
        g.drawEllipse (juce::Rectangle<float> (bodyR * 2, bodyR * 2).withCentre (c), 1.0f);

        const auto dir = juce::Point<float> (std::sin (angle), -std::cos (angle));
        g.setColour (pointer.withAlpha (on ? 1.0f : 0.45f));
        g.drawLine ({ c + dir * (bodyR * 0.25f), c + dir * (bodyR * 0.88f) }, 2.0f);
    }

    // A section switch: a round indicator like a radio button (amber dot when on) and the section's name.
    void drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool over, bool down) override
    {
        using namespace colour;
        auto r = b.getLocalBounds().toFloat();
        const float d = 14.0f;
        const float alpha = b.isEnabled() ? 1.0f : 0.4f;  // a switch that does nothing right now fades out
        if (! b.isEnabled()) over = down = false;
        const auto ring = juce::Rectangle<float> (d, d).withCentre ({ r.getX() + 1.0f + d * 0.5f, r.getCentreY() });
        g.setColour ((down ? display.darker (0.3f) : display).withMultipliedAlpha (alpha));
        g.fillEllipse (ring);
        g.setColour ((over ? buttonRim.brighter (0.5f) : buttonRim).withMultipliedAlpha (alpha));
        g.drawEllipse (ring.reduced (0.5f), 1.5f);
        if (b.getToggleState())
        {
            g.setColour (lampOn.withMultipliedAlpha (alpha));
            g.fillEllipse (ring.reduced (3.5f));
        }
        g.setColour ((b.getToggleState() || over ? text : dim).withMultipliedAlpha (alpha));
        g.setFont (juce::FontOptions (14.0f, juce::Font::bold));
        g.drawText (b.getButtonText(), r.withTrimmedLeft (d + 9.0f), juce::Justification::centredLeft);
        if (b.hasKeyboardFocus (false))
        {
            g.setColour (text.withAlpha (0.5f));
            g.drawEllipse (ring.expanded (2.5f), 1.0f);
        }
    }

    // Tooltips: Japanese text in Yu Gothic UI, balanced lines, placed away from the pointer
    juce::Rectangle<int> getTooltipBounds (const juce::String& tip, juce::Point<int> pos, juce::Rectangle<int> parent) override
    {
        const auto tl = tipLayout (tip);
        const int w = (int) std::ceil (tl.getWidth()) + 18, h = (int) std::ceil (tl.getHeight()) + 12;
        return juce::Rectangle<int> (pos.x > parent.getCentreX() ? pos.x - (w + 12) : pos.x + 18,
                                     pos.y > parent.getCentreY() ? pos.y - (h + 6) : pos.y + 18, w, h)
            .constrainedWithin (parent);
    }

    void drawTooltip (juce::Graphics& g, const juce::String& tip, int width, int height) override
    {
        g.fillAll (juce::Colour (0xff3e4146));
        g.setColour (colour::faceLine);
        g.drawRect (0, 0, width, height);
        tipLayout (tip).draw (g, juce::Rectangle<float> (9.0f, 6.0f, (float) width - 18.0f, (float) height - 12.0f));
    }

    juce::Label* createSliderTextBox (juce::Slider& s) override
    {
        auto* l = LookAndFeel_V4::createSliderTextBox (s);
        l->setFont (juce::FontOptions (13.0f));
        return l;
    }

private:
    static juce::TextLayout tipLayout (const juce::String& tip)
    {
        juce::AttributedString s;
        s.setJustification (juce::Justification::centredLeft);
        s.append (tip, juce::FontOptions ("Yu Gothic UI", 14.0f, juce::Font::plain), colour::text);
        juce::TextLayout tl;
        tl.createLayoutWithBalancedLineLengths (s, 340.0f);
        return tl;
    }
};

// Plugin name on the left, maker on the right.
inline void drawHeader (juce::Graphics& g, juce::Rectangle<int> r, const juce::String& name)
{
    g.setColour (colour::text);
    g.setFont (juce::FontOptions (17.0f, juce::Font::bold));
    g.drawText (name, r, juce::Justification::centredLeft);
    g.setColour (colour::dim);
    g.setFont (juce::FontOptions (13.0f));
    g.drawText (juce::String::fromUTF8 ("infr\xc3\xa6qnc"), r, juce::Justification::centredRight);
}

// A horizontal meter in a display window. pos is 0..1 across the bar, centre is where the fill starts.
inline void drawMeter (juce::Graphics& g, juce::Rectangle<int> r, const juce::String& title, const juce::String& value,
                       float pos, float centre, juce::Colour fill, const juce::StringArray& scale = {})
{
    g.setFont (juce::FontOptions (13.0f));
    auto head = r.removeFromTop (18);
    g.setColour (colour::dim);
    g.drawText (title, head, juce::Justification::centredLeft);
    g.setColour (colour::text);
    g.drawText (value, head, juce::Justification::centredRight);

    auto bar = r.removeFromTop (12).toFloat();
    g.setColour (colour::display);
    g.fillRoundedRectangle (bar, corner);
    pos = juce::jlimit (0.0f, 1.0f, pos);
    const float x = bar.getX() + pos * bar.getWidth();
    const float cx = bar.getX() + centre * bar.getWidth();
    g.setColour (fill);
    g.fillRect (juce::Rectangle<float>::leftTopRightBottom (juce::jmin (x, cx), bar.getY() + 2, juce::jmax (x, cx), bar.getBottom() - 2));
    g.setColour (colour::grid.brighter (0.4f));
    g.drawVerticalLine ((int) cx, bar.getY(), bar.getBottom());
    g.setColour (colour::pointer);
    g.fillRect (juce::Rectangle<float> (x - 1.0f, bar.getY(), 2.0f, bar.getHeight()));

    if (! scale.isEmpty())
    {
        auto lab = r.removeFromTop (14);
        g.setColour (colour::dim);
        g.setFont (juce::FontOptions (11.0f));
        const int n = scale.size();
        for (int i = 0; i < n; ++i)
        {
            const auto just = i == 0 ? juce::Justification::centredLeft
                            : i == n - 1 ? juce::Justification::centredRight : juce::Justification::centred;
            const float fx = n == 1 ? 0.5f : (float) i / (float) (n - 1);
            auto cell = lab.withWidth (40).withX (lab.getX() + juce::roundToInt (fx * (float) lab.getWidth()) - (i == 0 ? 0 : i == n - 1 ? 40 : 20));
            g.drawText (scale[i], cell, just);
        }
    }
}
} // namespace ix
