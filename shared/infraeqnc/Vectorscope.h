// A vectorscope (goniometer) that is also the control for one parameter, such as a widener's width.
// The audio thread pushes output samples into a ScopeBuffer; the editor copies the latest ones into the
// Vectorscope on its timer. The scope is a juce::Slider underneath, so a SliderAttachment, host automation,
// double-click reset, the mouse wheel and keyboard access work as on any slider.
// The value is the distance from the centre line on the side where the drag began: the centre is 0 and that
// edge of the plot is the maximum. Past the centre it stays at 0 and rises again when the pointer comes back.
// Right-click types a value (ValueEntry).
#pragma once

#include <utility>
#include <vector>
#include "InfraeqncLookAndFeel.h"
#include "ScopeBuffer.h"
#include "ValueEntry.h"

namespace ix
{
class Vectorscope : public ix::Slider
{
public:
    explicit Vectorscope (juce::String nameToShow) : name (std::move (nameToShow))
    {
        setSliderStyle (juce::Slider::LinearHorizontal);
        setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
        setSliderSnapsToMousePosition (true);
        setMouseCursor (juce::MouseCursor::LeftRightResizeCursor);
        setPopupDisplayEnabled (false, false, nullptr);
        setWantsKeyboardFocus (true);
    }

    void setSamples (const std::vector<float>& l, const std::vector<float>& r)
    {
        pts.clear();
        float peak = 0.0f;
        for (size_t i = 0; i < l.size(); ++i)
        {
            const float x = (r[i] - l[i]) * 0.70710678f; // side: L to the left, R to the right
            const float y = (l[i] + r[i]) * 0.70710678f; // mid: up
            pts.push_back ({ x, y });
            peak = juce::jmax (peak, std::abs (l[i]), std::abs (r[i]));
        }
        // Slow automatic gain so quiet material still fills the window
        envelope = juce::jmax (peak, envelope * 0.96f);
        repaint();
    }

    void setActive (bool on) { if (active != on) { active = on; repaint(); } }

    // Hand the Slider an x position that it maps to the proportion |x - centre| / half.
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu()) { ix::Slider::mouseDown (e); return; }   // the value field opens at the pointer
        side = e.position.x < plotGeometry().first.x ? -1.0f : 1.0f;
        ix::Slider::mouseDown (mirrored (e));
    }
    void mouseDrag (const juce::MouseEvent& e) override { ix::Slider::mouseDrag (mirrored (e)); }

    void paint (juce::Graphics& g) override
    {
        using namespace colour;
        auto area = getLocalBounds().toFloat();
        g.setColour (display);
        g.fillRoundedRectangle (area, corner);

        const auto [c, half] = plotGeometry();

        // Axes: M vertical, S horizontal, L and R on the diagonals
        g.setColour (grid);
        g.drawLine (c.x, c.y - half, c.x, c.y + half, 1.0f);
        g.drawLine (c.x - half, c.y, c.x + half, c.y, 1.0f);
        const float dq = half * 0.70710678f;
        g.drawLine (c.x - dq, c.y - dq, c.x + dq, c.y + dq, 1.0f);
        g.drawLine (c.x + dq, c.y - dq, c.x - dq, c.y + dq, 1.0f);
        g.setColour (dim);
        g.setFont (juce::FontOptions (11.0f));
        g.drawText ("L", juce::Rectangle<float> (14, 14).withCentre ({ c.x - dq + 2, c.y - dq + 2 }), juce::Justification::centred);
        g.drawText ("R", juce::Rectangle<float> (14, 14).withCentre ({ c.x + dq - 2, c.y - dq + 2 }), juce::Justification::centred);

        // Width guides: where the parameter sits, mirrored about the centre
        const float pos = (float) valueToProportionOfLength (getValue());
        const float gx = half * pos;
        const auto guide = (active ? text : dim).withAlpha (isMouseOverOrDragging() ? 0.7f : 0.35f);
        g.setColour (guide);
        const float dashes[] = { 3.0f, 4.0f };
        for (float sx : { -gx, gx })
            g.drawDashedLine ({ c.x + sx, c.y - half, c.x + sx, c.y + half }, dashes, 2, 1.0f);

        // Trace
        const float scale = 0.9f * half / juce::jmax (envelope, 0.02f);
        g.setColour (trace.withAlpha (active ? 0.45f : 0.3f));
        for (auto p : pts)
        {
            const float px = c.x + juce::jlimit (-half, half, p.x * scale);
            const float py = c.y - juce::jlimit (-half, half, p.y * scale);
            g.fillRect (px - 0.75f, py - 0.75f, 1.5f, 1.5f);
        }

        // Name and value of the parameter this scope controls
        auto label = area.reduced (10.0f, 6.0f).removeFromBottom (18.0f);
        g.setFont (juce::FontOptions (13.0f));
        g.setColour (dim);
        g.drawText (name, label, juce::Justification::centredLeft);
        g.setColour (text);
        g.drawText (getTextFromValue (getValue()), label, juce::Justification::centredRight);

        if (hasKeyboardFocus (false))
        {
            g.setColour (knobRim);
            g.drawRoundedRectangle (area.reduced (0.5f), corner, 1.0f);
        }
    }

private:
    std::pair<juce::Point<float>, float> plotGeometry() const
    {
        const auto plot = getLocalBounds().toFloat().reduced (10.0f);
        return { plot.getCentre(), juce::jmin (plot.getWidth(), plot.getHeight()) * 0.5f };
    }

    juce::MouseEvent mirrored (const juce::MouseEvent& e)
    {
        const auto [c, half] = plotGeometry();
        const double prop = juce::jlimit (0.0, 1.0, (double) (side * (e.position.x - c.x)) / (double) half);
        const float x = getPositionOfValue (proportionOfLengthToValue (prop));
        return e.withNewPosition (juce::Point<float> (x, e.position.y));
    }

    float side = 1.0f;
    juce::String name;
    std::vector<juce::Point<float>> pts;
    float envelope = 0.0f;
    bool active = true;
};
} // namespace ix
