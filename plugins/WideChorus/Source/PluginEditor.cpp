#include "PluginEditor.h"

namespace
{
inline juce::String U (const char* s) { return juce::String (juce::CharPointer_UTF8 (s)); }

const char* tipWidth     = u8"広げる量です。スコープの中央から左右へドラッグして決めます。0 % で元の広がりのまま、100 % でいちばん広くなります。右クリックで数値を打ち込めます";
const char* tipWide      = u8"90° の位相差で左右に広げる処理をオンにします";
const char* tipMonoBelow = u8"これより低い音は広げずに中央に残します。低音がぼやけるのを防ぎます";
const char* tipSideTone  = u8"これより高い音は広げません。高い音がざらつくときに下げます";
const char* tipChorus    = u8"左右で逆向きに揺らすコーラスをオンにします。音像の中心は動きません";
const char* tipRate      = u8"揺れの速さです";
const char* tipDepth     = u8"揺れの深さです";
const char* tipDelay     = u8"コーラスの遅れの長さです。長いほど厚く、離れて聞こえます";
const char* tipMix       = u8"コーラスを元の音にどれだけ混ぜるかです";
const char* tipOutput    = u8"出力の音量です";

constexpr int pad = 16, leftW = 300, gap = 24;
constexpr int knobW = 101, dial = 64, textH = 18, labelH = 16;
} // namespace

WideChorusEditor::WideChorusEditor (WideChorusProcessor& proc)
    : AudioProcessorEditor (proc), processor (proc)
{
    setLookAndFeel (&lnf);
    auto& apvts = processor.apvts;
    addChildComponent (valueEntry);

    addAndMakeVisible (scope);
    scopeAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, "width", scope);
    if (auto* prm = apvts.getParameter ("width"))
        scope.setDoubleClickReturnValue (true, prm->convertFrom0to1 (prm->getDefaultValue()));
    scope.param = apvts.getParameter ("width");
    scope.setTooltip (U (tipWidth));
    wideButton.setTooltip (U (tipWide));
    chorusButton.setTooltip (U (tipChorus));

    addAndMakeVisible (wideButton);
    addAndMakeVisible (chorusButton);
    wideAtt   = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, "wideOn", wideButton);
    chorusAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, "chorusOn", chorusButton);

    setupKnob (monoBelow, "monoBelow", "Mono Below", tipMonoBelow);
    setupKnob (sideTone,  "sideTone",  "Side Tone",  tipSideTone);
    setupKnob (rate,  "rate",  "Rate",  tipRate);
    setupKnob (depth, "depth", "Depth", tipDepth);
    setupKnob (delay, "delay", "Delay", tipDelay);
    setupKnob (mix,   "mix",   "Mix",   tipMix);
    setupKnob (output, "output", "Output", tipOutput);

    setSize (760, 448);
    timerCallback(); // show what is already in the scope buffer
    startTimerHz (30);
}

WideChorusEditor::~WideChorusEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

void WideChorusEditor::setupKnob (Knob& k, const juce::String& paramId, const juce::String& name, const char* tip)
{
    addAndMakeVisible (k.slider); // first, so the text box is made by this editor's look and feel
    k.slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    k.slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, knobW, textH);
    k.attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (processor.apvts, paramId, k.slider);
    if (auto* prm = processor.apvts.getParameter (paramId))
        k.slider.setDoubleClickReturnValue (true, prm->convertFrom0to1 (prm->getDefaultValue()));
    k.slider.param = processor.apvts.getParameter (paramId);
    k.slider.setTooltip (U (tip) + U (u8"。右クリックで数値を打ち込めます"));

    k.label.setText (name, juce::dontSendNotification);
    k.label.setFont (juce::FontOptions (13.0f));
    k.label.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (k.label);
}

void WideChorusEditor::resized()
{
    auto area = getLocalBounds().reduced (pad, 0);
    header = area.removeFromTop (40);
    area.removeFromBottom (pad);

    // Left: the vectorscope (also the Width control) with the meters under it
    auto left = area.removeFromLeft (leftW);
    scope.setBounds (left.removeFromTop (leftW));
    left.removeFromTop (12);
    meterArea = left;

    // Right: section switches and knobs on a four-column grid
    area.removeFromLeft (gap);
    rightX = area.getX();
    auto place = [] (Knob& k, juce::Rectangle<int> cell)
    {
        k.label.setBounds (cell.removeFromTop (labelH));
        k.slider.setBounds (cell.removeFromTop (dial + textH));
    };
    auto row = [&] (juce::Rectangle<int> r, std::initializer_list<Knob*> knobs)
    {
        for (auto* k : knobs)
            place (*k, r.removeFromLeft (knobW));
    };
    const int sectionH = 24 + 8 + labelH + dial + textH;

    auto wide = area.removeFromTop (sectionH);
    wideButton.setBounds (wide.removeFromTop (24).withWidth (96));
    wide.removeFromTop (8);
    row (wide, { &monoBelow, &sideTone });

    area.removeFromTop (12);
    divider1 = area.getY();
    area.removeFromTop (12);

    auto chorus = area.removeFromTop (sectionH);
    chorusButton.setBounds (chorus.removeFromTop (24).withWidth (96));
    chorus.removeFromTop (8);
    row (chorus, { &rate, &depth, &delay, &mix });

    area.removeFromTop (12);
    divider2 = area.getY();
    area.removeFromTop (12);
    place (output, area.removeFromRight (knobW).removeFromTop (labelH + dial + textH));
}

void WideChorusEditor::paint (juce::Graphics& g)
{
    g.fillAll (ix::colour::face);
    ix::drawHeader (g, header, "WideChorus");

    g.setColour (ix::colour::faceLine);
    g.drawHorizontalLine (divider1, (float) rightX, (float) (getWidth() - pad));
    g.drawHorizontalLine (divider2, (float) rightX, (float) (getWidth() - pad));

    auto m = meterArea;
    const float c = juce::jlimit (-1.0f, 1.0f, shownCorrelation);
    ix::drawMeter (g, m.removeFromTop (44), "Correlation", juce::String (c, 2),
                   (c + 1.0f) * 0.5f, 0.5f, c >= 0.0f ? ix::colour::good : ix::colour::bad, { "-1", "0", "+1" });
    m.removeFromTop (6);
    // balanceDb is positive when L is louder; the bar points to the louder side (L on the left)
    const float bal = juce::jlimit (-6.0f, 6.0f, shownBalance);
    ix::drawMeter (g, m.removeFromTop (30), "L/R Balance",
                   std::abs (shownBalance) < 0.05f ? juce::String ("C")
                                                   : juce::String (std::abs (shownBalance), 1) + " dB " + (shownBalance > 0 ? "L" : "R"),
                   (6.0f - bal) / 12.0f, 0.5f, ix::colour::arcValue.withAlpha (0.6f));
}

void WideChorusEditor::timerCallback()
{
    shownCorrelation += 0.25f * (processor.correlation.load() - shownCorrelation);
    shownBalance     += 0.25f * (processor.balanceDb.load() - shownBalance);

    const bool wideOn = wideButton.getToggleState(), chorusOn = chorusButton.getToggleState();
    for (auto* k : { &monoBelow, &sideTone })
        k->slider.setAlpha (wideOn ? 1.0f : 0.45f);
    for (auto* k : { &rate, &depth, &delay, &mix })
        k->slider.setAlpha (chorusOn ? 1.0f : 0.45f);
    scope.setActive (wideOn);

    processor.scope.read (scopeL, scopeR, 2048);
    scope.setSamples (scopeL, scopeR);
    repaint (meterArea);
}
