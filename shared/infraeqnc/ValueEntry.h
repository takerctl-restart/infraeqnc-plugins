// Typing a value into any control: right-click (or Ctrl-click on a Mac) opens a small field at the pointer
// with the current value selected; Enter applies, Escape or clicking elsewhere cancels.
// Each editor owns one ValueEntry (a child it adds but does not show); controls find it with open().
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "InfraeqncLookAndFeel.h"
#include "ParamText.h"
#include <optional>

namespace ix
{
// Plain value for typed text, or nothing when the text does not name one (it is then ignored).
//   numbers with units: "2.5 k", "2.5 kHz", "-3 dB", "−1.5" (the first number counts; a k right after it means x1000)
//   percent parameters (shown as "60 %", stored as 0..1): the number is in percent, so "50" is 0.5
//   ratios: "4:1" and "4 : 1" are 4
//   choices: the name or its start ("24" for "24 dB/oct"), or the index
//   switches: on / off / true / false / 1 / 0
//   pans (-1..1, shown as L30, C, R30): the same words, or the number in percent with its sign
//   "off" on a number parameter means its default (the pass filters' Off)
//   "full" on a number parameter means its maximum (SpacePan's ITD Band Full)
// site/assets/value-text.js valueFromText follows the same rules; change both together.
inline std::optional<float> valueFromText (juce::RangedAudioParameter& p, const juce::String& typed)
{
    const auto t = typed.trim().replace (juce::String::fromUTF8 ("\xe2\x88\x92"), "-");

    // First number in the text ("-3", "+1.5", ".5"), before any ':' of a ratio
    auto firstNumber = [] (const juce::String& s) -> std::optional<double>
    {
        const auto str = s.upToFirstOccurrenceOf (":", false, false);
        for (int i = 0; i < str.length(); ++i)
        {
            const auto c = str[i];
            const bool sign = (c == '-' || c == '+') && i + 1 < str.length() && (juce::CharacterFunctions::isDigit (str[i + 1]) || str[i + 1] == '.');
            if (juce::CharacterFunctions::isDigit (c) || sign || (c == '.' && i + 1 < str.length() && juce::CharacterFunctions::isDigit (str[i + 1])))
            {
                int j = i + 1;
                while (j < str.length() && (juce::CharacterFunctions::isDigit (str[j]) || str[j] == '.')) ++j;
                double v = str.substring (i, j).getDoubleValue();
                while (j < str.length() && str[j] == ' ') ++j;
                if (j < str.length() && (str[j] == 'k' || str[j] == 'K')) v *= 1000.0;   // "2.5k", "2.5 kHz"
                return v;
            }
        }
        return std::nullopt;
    };

    if (auto* choice = dynamic_cast<juce::AudioParameterChoice*> (&p))
    {
        if (t.isEmpty()) return std::nullopt;
        for (int i = 0; i < choice->choices.size(); ++i)
            if (choice->choices[i].equalsIgnoreCase (t)) return (float) i;
        for (int i = 0; i < choice->choices.size(); ++i)
            if (choice->choices[i].startsWithIgnoreCase (t)) return (float) i;
        if (auto n = firstNumber (t)) return (float) juce::roundToInt (*n);
        return std::nullopt;
    }
    if (dynamic_cast<juce::AudioParameterBool*> (&p) != nullptr)
    {
        if (t.equalsIgnoreCase ("on") || t.equalsIgnoreCase ("true")) return 1.0f;
        if (t.equalsIgnoreCase ("off") || t.equalsIgnoreCase ("false")) return 0.0f;
        if (auto n = firstNumber (t)) return *n > 0.5 ? 1.0f : 0.0f;
        return std::nullopt;
    }
    if (const auto& r = p.getNormalisableRange(); r.start == -1.0f && r.end == 1.0f && t.isNotEmpty()) // a pan: "L30", "C", "R30", "-30"
    {
        if (t.startsWithIgnoreCase ("C")) return 0.0f;
        const auto n = (t.startsWithIgnoreCase ("L") || t.startsWithIgnoreCase ("R") ? t.substring (1) : t).trim();
        return n.trimCharactersAtStart ("+-.").substring (0, 1).containsAnyOf ("0123456789") ? std::optional<float> (typedPan (t)) : std::nullopt;
    }
    if (t.containsIgnoreCase ("off"))
        return p.convertFrom0to1 (p.getDefaultValue());
    if (t.containsIgnoreCase ("full"))
        return p.convertFrom0to1 (1.0f);
    auto n = firstNumber (t);
    if (! n) return std::nullopt;
    double v = *n;
    // The label counts too: a percent parameter may show a word instead (Ducking at 0 shows "Off")
    if (p.getLabel() == "%" || p.getCurrentValueAsText().trimEnd().endsWithChar ('%')) v /= 100.0;
    return (float) v;
}

class ValueEntry : public juce::Component
{
public:
    ValueEntry()
    {
        setComponentID ("ix-value-entry");
        field.setFont (juce::FontOptions (13.5f, juce::Font::bold));
        field.setJustification (juce::Justification::centredLeft);
        field.setColour (juce::TextEditor::backgroundColourId, colour::display);
        field.setColour (juce::TextEditor::textColourId, colour::text);
        field.setColour (juce::TextEditor::outlineColourId, colour::lampOn);
        field.setColour (juce::TextEditor::focusedOutlineColourId, colour::lampOn);
        field.setColour (juce::TextEditor::highlightColourId, colour::lampOn.withAlpha (0.35f));
        field.onReturnKey = [this] { apply(); };
        field.onEscapeKey = [this] { close(); };
        field.onFocusLost = [this] { close(); };
        addAndMakeVisible (field);
    }

    ~ValueEntry() override { juce::Desktop::getInstance().removeGlobalMouseListener (this); }

    // Opens the field over `source` at `pos` (in the source's coordinates)
    static void open (juce::Component& source, juce::RangedAudioParameter& p, juce::Point<int> pos)
    {
        auto* editor = source.findParentComponentOfClass<juce::AudioProcessorEditor>();
        if (editor == nullptr) return;
        if (auto* entry = dynamic_cast<ValueEntry*> (editor->findChildWithID ("ix-value-entry")))
            entry->show (p, editor->getLocalPoint (&source, pos));
    }

    void resized() override { field.setBounds (getLocalBounds()); }

    // Any press outside the field cancels it, also on parts of the editor that never take keyboard focus
    // (the background, a knob), where onFocusLost does not fire. The press that opened the field is skipped:
    // global listeners hear it after the control that called open(), and a right-click on another control
    // has just moved the field there.
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (! isVisible() || e.eventTime == openedBy) return;
        if (e.eventComponent == this || isParentOf (e.eventComponent)) return;
        close();
    }

private:
    void show (juce::RangedAudioParameter& p, juce::Point<int> at)
    {
        param = &p;
        openedBy = juce::Desktop::getInstance().getMainMouseSource().getLastMouseDownTime();
        juce::Desktop::getInstance().addGlobalMouseListener (this);
        const auto area = getParentComponent()->getLocalBounds().reduced (4);
        setBounds (juce::Rectangle<int> (at.x - 10, at.y - 14, 120, 26).constrainedWithin (area));
        field.setText (p.getCurrentValueAsText(), juce::dontSendNotification);
        setVisible (true);
        toFront (true);
        field.grabKeyboardFocus();
        field.selectAll();
    }

    void apply()
    {
        if (param != nullptr)
        {
            const auto typed = valueFromText (*param, field.getText());
            if (! typed) { close(); return; }
            const auto& r = param->getNormalisableRange();
            const float v = juce::jlimit (r.start, r.end, *typed);
            param->beginChangeGesture();
            param->setValueNotifyingHost (param->convertTo0to1 (v));
            param->endChangeGesture();
        }
        close();
    }

    void close()
    {
        param = nullptr;
        juce::Desktop::getInstance().removeGlobalMouseListener (this);
        setVisible (false);
    }

    juce::TextEditor field;
    juce::RangedAudioParameter* param = nullptr;
    juce::Time openedBy;
};

// A juce::Slider whose right-click opens the value field instead of dragging
class Slider : public juce::Slider
{
public:
    using juce::Slider::Slider;
    juce::RangedAudioParameter* param = nullptr;   // set by the owner; nullptr = no typing

    // The text under the knob takes the same words as the field: "50" in a percent is 50 %, "8 kHz" is 8000
    double getValueFromText (const juce::String& text) override
    {
        if (param == nullptr) return juce::Slider::getValueFromText (text);
        const auto v = valueFromText (*param, text);
        return v ? (double) *v : getValue();
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        rightClick = e.mods.isPopupMenu();
        if (rightClick) { if (param != nullptr) ValueEntry::open (*this, *param, e.getPosition()); return; }
        juce::Slider::mouseDown (e);
    }
    void mouseDrag (const juce::MouseEvent& e) override { if (! rightClick) juce::Slider::mouseDrag (e); }
    void mouseUp (const juce::MouseEvent& e) override { if (! rightClick) juce::Slider::mouseUp (e); rightClick = false; }

private:
    bool rightClick = false;
};

// For custom components: true when the click was a right-click and the field was opened
inline bool openOnRightClick (juce::Component& c, juce::RangedAudioParameter* p, const juce::MouseEvent& e)
{
    if (! e.mods.isPopupMenu()) return false;
    if (p != nullptr) ValueEntry::open (c, *p, e.getPosition());
    return true;
}
} // namespace ix
