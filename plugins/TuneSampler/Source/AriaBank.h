#pragma once

#include "KeyMap.h"
#include <juce_graphics/juce_graphics.h>

// What an ARIA bank (the *.bank.xml that sforzando and the ARIA Player read) says about its SFZ files: their names,
// the $definitions they rely on, and the screen whose controls move their controllers. The controls are also listed
// alone, in the screen's order, for the plugin's own knobs.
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
    juce::String name, bank;    // its name in the bank, and the bank's
    juce::File sfz;
    keymap::Defines defines;    // names with their $
    juce::File gui;
};

// The programs a *.bank.xml lists, in its order, those whose SFZ is there
std::vector<Program> programs(const juce::File& bankFile);
// Looks for a bank that lists this SFZ, in its folder and up to three above; without a name if there is none.
// With siblings it also gives all of that bank's programs.
Program find(const juce::File& sfz, std::vector<Program>* siblings = nullptr);

std::vector<Control> controls(const juce::File& gui);

// The screen as it is to be drawn: its parts from back to front. Links and parts of other kinds are left out.
struct Part
{
    enum Kind { image, text, knob, slider, menu, button } kind = image;
    juce::Rectangle<float> box;         // a knob's has no size: it is that of one frame of its image
    juce::File picture, slot;           // an image, a knob's or button's frames, or a slider's handle and its slot
    int frames = 1;                     // one under the other
    bool vertical = true;               // a slider
    juce::String words;
    juce::Colour ink { 0xffffffff }, back { 0x00000000 };
    juce::Justification place { juce::Justification::centred };
    bool small = false;                 // the letters
    int cc = -1;
    std::vector<std::pair<juce::String, float>> choices;
};

struct Screen
{
    int width = 775, height = 335;
    std::vector<Part> parts;
};

// Without parts if the file cannot be read or no control is on it
Screen screen(const juce::File& gui);

} // namespace aria
