#include "PluginProcessor.h"

// Plugin factory entry point for the POST target (B-070). Identical to PluginMainPRE.cpp
// except for the Role: POST drives enable_post_writes (post.json Δ via select_target_pre).
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new KirinHyphaProcessorBase (KirinHyphaProcessorBase::Role::Post);
}
