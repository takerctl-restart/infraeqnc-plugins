#pragma once

#include "KeyMap.h"

// What an ARIA bank (the *.bank.xml that sforzando and the ARIA Player read) says about one of its SFZ files:
// the $definitions the SFZ relies on, and the screen whose controls move its controllers. The screen itself is
// not drawn; its controls are listed, in its order, for the plugin's own knobs.
namespace aria {

struct Control
{
    enum Kind { knob, menu, button } kind = knob;
    int cc = 0;
    juce::String name;                                      // the text beside it on the screen; may be empty
    std::vector<std::pair<juce::String, float>> choices;    // a menu's items and their values, 0..1
};

struct Program
{
    keymap::Defines defines;    // names with their $
    juce::File gui;
};

// Looks for a bank that lists this SFZ, in its folder and up to three above; empty if there is none
Program find(const juce::File& sfz);

std::vector<Control> controls(const juce::File& gui);

} // namespace aria
