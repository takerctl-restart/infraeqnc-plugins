#pragma once
#include <juce_audio_processors/juce_audio_processors.h>

namespace ix
{
// Restores saved plugin state into an AudioProcessorValueTreeState.
//
// replaceState() alone can leave a parameter at its current value: a bool parameter set by the host to, say, 0.79
// reads back 0.79 but is stored in the tree as 1, so restoring a tree that also says 1 is seen as "no change".
// Writing every parameter from the restored tree makes the result independent of the values before the call.
// upgrade, when given, can rewrite state saved by an older version before it is applied.
inline void restoreState (juce::AudioProcessorValueTreeState& apvts, const void* data, int sizeInBytes,
                          const std::function<void (juce::XmlElement&)>& upgrade = {})
{
    auto xml = juce::AudioProcessor::getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr || ! xml->hasTagName (apvts.state.getType()))
        return;
    if (upgrade) upgrade (*xml);

    apvts.replaceState (juce::ValueTree::fromXml (*xml));

    for (auto* p : apvts.processor.getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (p))
            if (auto* v = apvts.getRawParameterValue (rp->paramID))
            {
                // A damaged file can hold "nan"; the parameter then goes back to its default
                const float x = v->load();
                rp->setValueNotifyingHost (std::isfinite (x) ? rp->convertTo0to1 (x) : rp->getDefaultValue());
            }
}
} // namespace ix
