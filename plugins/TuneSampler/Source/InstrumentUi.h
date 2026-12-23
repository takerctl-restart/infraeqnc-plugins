#pragma once

#include <juce_core/juce_core.h>
#include <juce_graphics/juce_graphics.h>
#include "AriaBank.h"
#include "Effects.h"
#include "KeyMap.h"
#include <optional>
#include <atomic>
#include <map>
#include <memory>
#include <vector>

// An instrument's own screen and what its controls move.
// DecentSampler: the <ui> (one screen), its bindings, the <effects> after the sound and the <midi> controllers.
// SFZ: the <control> header's image and the controllers it names (label_ccN, set_ccN), and those on the screen of
// an ARIA bank it belongs to.
// The settings the controls move inside the sound (volume, pan, tuning, the envelope, groups on and off, a group's
// filter) are written into the instrument's SFZ as controllers numbered from firstCC, which the model sets.
namespace instui {

constexpr int firstCC = 300;   // above the MIDI controllers and sfizz's own extended ones
constexpr int numSlots = 16;   // the host's "Instrument 1..16" parameters, given to the controls in order

enum class Kind { image, label, rect, line, knob, button, menu, xypad };

struct Binding
{
    juce::String type, level, parameter, identifier;   // type and level in lower case, parameter in upper case
    int position = 0, effectIndex = -1;
    enum Translation { linear, table, fixed } translation = linear;
    bool scaled = false;              // linear with an output range given (else the value passes as it is)
    double outMin = 0.0, outMax = 1.0;
    bool reversed = false;
    std::vector<std::pair<double, double>> points;
    double fixedValue = 0.0;
    bool triggerOnLoad = true;
    int target = -1;                  // into Model::targets for a setting carried into the SFZ

    // The value it gives for a control's value v (controls range inMin..inMax)
    double translate(double v, double inMin, double inMax) const;
};

struct Element
{
    Kind kind = Kind::label;
    juce::XmlElement xml { "element" };   // the attributes, for drawing
    juce::Rectangle<float> box;
    juce::Line<float> line;
    double minValue = 0.0, maxValue = 1.0, initial = 0.0;
    bool whole = false;                   // whole numbers only
    juce::StringArray choices;            // a button's states or a menu's options
    std::vector<std::vector<Binding>> bindings;   // a knob: [0]; a button or menu: one list per choice; an XY pad: [0] x, [1] y
    int slot = -1, slotY = -1;            // the host parameter for its value (and an XY pad's y)

    bool interactive() const { return kind == Kind::knob || kind == Kind::button || kind == Kind::menu || kind == Kind::xypad; }
};

// A setting written into the SFZ that a controller moves
struct Target
{
    enum Scope { inInstrument, inGroup, inTag } scope = inInstrument;
    juce::String parameter;   // AMP_VOLUME, PAN, ... or CC for an SFZ's own controller
    int group = -1, effect = -1;
    juce::String tag;
    int cc = 0;
    std::optional<double> first;   // its value before any control sets it; else the setting's neutral one
    double norm(double value) const;   // the controller's value (0..1) for a setting's value
};

struct KeyColour { int lo, hi; juce::Colour colour; };

class Model
{
public:
    bool generic = false;          // an SFZ's controllers: laid out by the editor, no screen of its own
    int width = 812, height = 375;
    juce::Colour background { 0xff000000 };
    juce::File folder, backgroundImage;
    std::vector<Element> elements;
    std::vector<Target> targets;
    std::map<int, std::vector<Binding>> midi;   // MIDI controller number: its bindings
    std::vector<KeyColour> keyColours;
    std::unique_ptr<fx::Chain> chain;
    aria::Screen ariaScreen;       // an SFZ's own screen in its ARIA bank, if it has one

    // For what is on that screen: a controller's value 0..1 as it is now, and moved through its control
    int elementForCc(int cc) const;                       // -1 without one
    double elementValue(int element, float ccValue) const;   // the control's value that gives it, or the nearest choice

    // Gives the elements their first values and fires their bindings (after the elements and targets are set)
    void start();

    // Any thread, without allocating: a control's value (axis 1 is an XY pad's y), and what it moves
    void set(int element, int axis, double value);
    double get(int element, int axis = 0) const;
    bool visible(int element) const { return flags[(size_t) element * 2].load(); }
    bool enabled(int element) const { return flags[(size_t) element * 2 + 1].load(); }
    void midiController(int number, int value);   // a MIDI controller that has bindings here
    bool listensTo(int number) const { return juce::isPositiveAndBelow(number, 128) && midiWanted[(size_t) number]; }
    float ccValue(int target) const { return ccOut[(size_t) target].load(); }

    // The host parameters: a control's value from a parameter's 0..1, and back
    double fromSlot(int element, int axis, float normalised) const;
    float toSlot(int element, int axis) const;
    int elementForSlot(int slot, int* axis) const;

private:
    // Controls may move other controls; left counts down the moves one may still set off, so a circle of them ends
    static constexpr int maxMoves = 512;
    void fire(const Binding&, double value, double inMin, double inMax, int& left);
    void setValue(int element, int axis, double value, int& left);
    std::unique_ptr<std::atomic<double>[]> values;
    std::unique_ptr<std::atomic<bool>[]> flags;
    std::unique_ptr<std::atomic<float>[]> ccOut;
    std::array<bool, 128> midiWanted {};
};

// A DecentSampler preset's screen; null without a <ui> and without effects or MIDI bindings.
// Group numbers count every <group>, the disabled ones too.
std::unique_ptr<Model> fromDecentSampler(const juce::XmlElement& root, const juce::File& folder);

// An SFZ's own controllers and image; null if it has none. The controls of its ARIA screen come first, in the
// screen's order, then the controllers only the SFZ names.
std::unique_ptr<Model> fromSfz(const keymap::Controls&, const std::vector<aria::Control>& = {}, aria::Screen = {});

} // namespace instui
