#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>
#include "PluginProcessor.h"
#include "infraeqnc/InfraeqncLookAndFeel.h"
#include "infraeqnc/ValueEntry.h"

using SliderAtt = juce::AudioProcessorValueTreeState::SliderAttachment;
using ButtonAtt = juce::AudioProcessorValueTreeState::ButtonAttachment;

//==============================================================================
class RcLookAndFeel final : public ix::LookAndFeel
{
public:
    RcLookAndFeel();
};

//==============================================================================
// Row of exclusive choices bound to a choice parameter (Comp/Duck/Ride, Full/3 Band)
class Segmented final : public juce::Component, public juce::SettableTooltipClient
{
public:
    Segmented (juce::RangedAudioParameter&, juce::StringArray labels);
    void setAccent (juce::Colour c) { accent = c; repaint(); }
    void setTips (juce::StringArray t) { tips = std::move (t); }   // one tip per button, shown for the button under the pointer
    juce::String getTooltip() override;
    int getIndex() const;
    void refresh();
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void enablementChanged() override { repaint(); }

private:
    juce::RangedAudioParameter& param;
    juce::StringArray labels, tips;
    juce::Colour accent;
    int shown = -1;
};

//==============================================================================
// Small numeric field: name on top, value below. Drag sideways to change, click to type.
class NumberField final : public juce::Component, public juce::SettableTooltipClient, private juce::Label::Listener
{
public:
    NumberField();
    void bind (juce::RangedAudioParameter*, const juce::String& name, const juce::String& tip);
    void setAccent (juce::Colour c) { accent = c; }
    void refresh();
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    void labelTextChanged (juce::Label*) override;

    juce::RangedAudioParameter* param = nullptr;
    juce::String name;
    juce::Label value;
    juce::Colour accent;
    float dragStart = 0.0f;
    bool dragged = false, rightClick = false;
};

//==============================================================================
// Horizontal meter with a draggable marker bound to a parameter (Threshold, Floor, Duck Thr, Target)
class MarkerMeter final : public juce::Component, public juce::SettableTooltipClient
{
public:
    enum class Shade { none, belowMarker, aboveMarker };

    MarkerMeter (float lo, float hi, bool centred);
    void bind (juce::RangedAudioParameter*, juce::Colour, Shade);
    void setCaption (const juce::String& c) { caption = c; }
    // a: main bar, b: second bar (key) drawn under it when showB
    void setValues (float a, bool aOk, float b, bool bOk, bool showB);

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;

private:
    juce::Rectangle<float> track() const;
    float xFor (float db) const;
    float dbFor (float x) const;
    void setFromX (float x);

    const float lo, hi;
    const bool centred;
    juce::RangedAudioParameter* param = nullptr;
    juce::Colour accent;
    Shade shade = Shade::none;
    juce::String caption;
    float va = -150, vb = -150;
    bool rightClick = false;
    bool aOk = false, bOk = false, showB = false;
};

//==============================================================================
// The band's static curve (display only): for the level the mode measures, how much the band turns down
// or up. Comp is drawn as input against output; Duck and Ride as the measured difference against the
// gain change. The white dot is where the sound is now.
class CurveGraph final : public juce::Component, public juce::SettableTooltipClient
{
public:
    CurveGraph() { setInterceptsMouseClicks (true, false); }
    void setColour (juce::Colour c) { colour = c; }
    // x: the measured value now (valid only when xOk)
    void update (const rc::BandParams&, double x, bool xOk, bool active);
    void paint (juce::Graphics&) override;

private:
    rc::BandParams p;
    juce::Colour colour;
    double x = 0;
    bool xOk = false, active = true;
};

//==============================================================================
// All knobs of one parameter set; the owner decides which are visible and where.
struct KnobSet
{
    struct Knob
    {
        juce::String id;
        ix::Slider slider;
        juce::Label label;
        std::unique_ptr<SliderAtt> att;
    };

    void create (juce::Component& parent, RelativeCompProcessor&, int set, juce::Colour);
    Knob* find (const juce::String& id) const;
    void hideAll();

    std::vector<std::unique_ptr<Knob>> knobs;
};

//==============================================================================
class SpectrumView final : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit SpectrumView (RelativeCompProcessor&);
    ~SpectrumView() override;

    // totalDb / on are indexed by parameter set (0 Full, 1 Low, 2 Mid, 3 High)
    void update (bool threeBand, bool linked, const std::array<float, 4>& totalDb, const std::array<bool, 4>& on);

    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;

private:
    friend struct PartMapAccess; // the snapshot tool's part map (Tests/Parts.h) reads the layout
    static constexpr int fftOrder = 12, fftSize = 1 << fftOrder, numPoints = 320;

    enum class Grab { none, divider, cut, boost, gain, filter, slope };   // filter/slope: index 0 = HPF, 1 = LPF
    struct Hit { Grab what = Grab::none; int index = -1; int set = 0; };

    juce::Rectangle<float> plotArea() const;
    float xForFreq (float f) const;
    float freqForX (float x) const;
    float gainY (float db) const;
    float dbAtY (float y) const;
    static float pointFreq (float p);
    juce::Range<float> regionX (int set) const;
    int paramSet (int set) const { return linked && set >= 2 ? 1 : set; }
    bool showsBoost (int set) const;
    float curveDbAt (float f, int skipFilter = -1) const;   // band gains through the crossover, plus the pass filters (except skipFilter)
    bool filterOn (int i) const;
    int filterOrder (int i) const;
    juce::Point<float> filterDot (int i) const;
    juce::Point<float> filterTip (int i) const;
    float slopeAngle (float dbPerOct) const;
    Hit grabAt (juce::Point<float>) const;
    juce::RangedAudioParameter* paramFor (const Hit&) const;
    void analyse (const std::vector<float>& ring, int pos, std::array<float, numPoints>& out);
    static float valueOf (juce::RangedAudioParameter* p) { return p->convertFrom0to1 (p->getValue()); }

    RelativeCompProcessor& proc;
    juce::RangedAudioParameter* xLowParam;
    juce::RangedAudioParameter* xHighParam;
    std::array<juce::RangedAudioParameter*, 4> gainP {}, cutP {}, boostP {}, modeP {};
    std::array<juce::RangedAudioParameter*, 2> passP {}, slopeP {};   // 0 = HPF, 1 = LPF
    std::array<double, 4> setGain { 1, 1, 1, 1 };                      // linear, by parameter set
    juce::dsp::FFT fft { fftOrder };
    juce::dsp::WindowingFunction<float> window { (size_t) fftSize, juce::dsp::WindowingFunction<float>::hann, false };

    std::vector<float> ringSelf, ringKey, ringOut, pullSelf, pullKey, pullOut, fftBuf;
    int ringPos = 0, outPos = 0;
    std::array<float, numPoints> selfDb {}, keyDb {}, outDb {}, gainDb {};

    bool threeBand = false, linked = false;
    float f1 = 120, f2 = 2500;
    std::array<bool, 4> bandOn { true, true, true, true };

    Hit drag;
    bool rightClick = false;
    float dragStartValue = 0, dragStartY = 0;
    juce::Point<float> tagPos;
};

//==============================================================================
// Output peak meter with the safety limiter: draggable ceiling, gain reduction, number field and On
class OutputStrip final : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit OutputStrip (RelativeCompProcessor&);
    void refresh();
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;

private:
    friend struct PartMapAccess; // the snapshot tool's part map (Tests/Parts.h) reads the layout
    static constexpr float topDb = 6.0f, bottomDb = -36.0f;
    float yFor (float db) const;
    bool limiterOn() const { return limitButton.getToggleState(); }

    RelativeCompProcessor& proc;
    juce::RangedAudioParameter* ceilingP;
    juce::ToggleButton limitButton { "Limit" };
    std::unique_ptr<ButtonAtt> limitAtt;
    NumberField ceilingField;
    juce::Rectangle<int> meterArea;
    float peakDb = -100.0f, grDb = 0.0f;
    bool rightClick = false;
};

//==============================================================================
class BandColumn final : public juce::Component
{
public:
    BandColumn (RelativeCompProcessor&, int setIndex);

    void refresh();                     // editor timer
    void setShowKnobs (bool);           // false while linked (shared knobs are shown instead)
    // Full: the knobs sit in their own panel under the band, like the shared knobs while linked
    static constexpr int topHeight = 266, knobGap = 8;
    void setParamSource (int set);      // which set the marker/number controls edit (Low while linked)
    int getMode() const   { return modeSel.getIndex(); }
    bool isOn() const     { return onButton.getToggleState(); }
    float getTotalDb() const { return totalDb; }

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    friend struct PartMapAccess; // the snapshot tool's part map (Tests/Parts.h) reads the layout
    void rebind();

    RelativeCompProcessor& proc;
    const int set;
    const juce::Colour colour;
    juce::ToggleButton onButton;          // the lamp and the band's name
    std::unique_ptr<ButtonAtt> onAtt;
    Segmented modeSel;
    CurveGraph curve;
    KnobSet knobs;
    MarkerMeter levelMeter { -90.0f, 0.0f, false }, diffMeter { -24.0f, 24.0f, true };
    NumberField levelField, diffField, gainField, cutField, boostField;

    int source;
    std::atomic<float>* gainParam = nullptr;
    bool showKnobs = true;
    int shownMode = -1;
    float totalDb = 0, mainDb = -150, keyDb = -150;
    std::array<float, 150> history {};
    int histPos = 0;
    juce::Rectangle<int> numberArea, histArea, topPanel, knobPanel;
};

//==============================================================================
// Knobs of the Low set, spanning all three bands while Link is on
class LinkedKnobs final : public juce::Component
{
public:
    explicit LinkedKnobs (RelativeCompProcessor&);
    void setModesInUse (const std::array<bool, 3>& used);
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    friend struct PartMapAccess; // the snapshot tool's part map (Tests/Parts.h) reads the layout
    KnobSet knobs;
    std::array<bool, 3> modes { true, false, false };
};

//==============================================================================
class RelativeCompEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit RelativeCompEditor (RelativeCompProcessor&);
    ~RelativeCompEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void tick() { timerCallback(); }     // used by the snapshot tool

private:
    friend struct PartMapAccess; // the snapshot tool's part map (Tests/Parts.h) reads the layout
    void timerCallback() override;

    RelativeCompProcessor& proc;
    RcLookAndFeel lnf;
    ix::ValueEntry valueEntry;
    juce::TooltipWindow tooltips { this, 500 };

    SpectrumView spectrum;
    OutputStrip outputStrip;
    std::array<std::unique_ptr<BandColumn>, RelativeCompProcessor::numSets> columns;
    LinkedKnobs linkedKnobs;

    Segmented bandMode;
    juce::ToggleButton linkButton { "Link" }, lookaheadButton { "Lookahead" }, weightingButton { "Ride Weighting" };
    std::unique_ptr<ButtonAtt> linkAtt, lookaheadAtt, weightingAtt;
    ix::Slider output;
    juce::Label outputLabel;
    juce::Rectangle<int> outputRule;
    std::unique_ptr<SliderAtt> outputAtt;

    bool shownThreeBand = false, shownLinked = false, layoutDone = false;
    bool keyConnected = false;
    int shownLatency = -1;
    juce::Rectangle<int> latencyArea, lampArea, header;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RelativeCompEditor)
};
