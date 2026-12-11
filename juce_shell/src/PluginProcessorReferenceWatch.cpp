#include "PluginProcessor.h"
#include "reference_audition/ReferenceWatchMeters.h"

void KirinHyphaProcessorBase::clearReferenceWatchMetersLocked() noexcept
{
    auto& prior = referenceWatchMetersSent;
    if (prior.published && hyphaHandle != nullptr && prior.handle == hyphaHandle
        && prior.engine == analysisApplication.generation())
        kirin_hypha_watch_set_reference_meters (hyphaHandle, 0, nullptr, 0);
    prior.published = false;
}

// Runs under the same message-thread, handle, and 2MIX gates as reference_lu.
void KirinHyphaProcessorBase::stageReferenceWatchMetersLocked (
    const hypha::reference_audition::Snapshot* runtime, std::uint64_t revision)
{
    const auto clear = [this] { clearReferenceWatchMetersLocked(); };
    if (runtime == nullptr || runtime->referenceEditorEpoch == 0 || runtime->comparisonSlot != 2
        || runtime->audibleComparisonSlot != 2 || runtime->followA
        || (runtime->visualPreferences && runtime->visualPreferences->checkSong())
        || ! runtime->visualTimeline || ! runtime->referenceWatchMeters
        || hyphaHandle == nullptr || referenceLuStamp.handle != hyphaHandle
        || referenceLuStamp.revision != revision || revision == 0)
    { clear(); return; }

    const auto& timeline = *runtime->visualTimeline;
    const auto& binding = timeline.binding;
    const auto& receipt = runtime->referenceWatchMeters;
    const auto age = juce::Time::getMillisecondCounterHiRes() - receipt->observedAtMs;
    if (receipt != timeline.watchMeters || binding.hidden || ! binding.boardGainQualified || ! binding.source
        || binding.boardRole != KIRIN_REF_BOARD_ROLE_C || receipt->summary.identity[5] != binding.boardMapping
        || ! (age >= 0.0 && age < 1500.0))
    { clear(); return; }

    auto& prior = referenceWatchMetersSent;
    const auto engine = analysisApplication.generation();
    if (receipt == prior.receipt)
    {
        if (prior.handle != hyphaHandle || prior.engine != engine || prior.revision != revision) clear();
        return; // A repaint, restart, or withdrawal cannot renew an old observation.
    }
    const auto sourceRate = binding.source->audio.sampleRateHz;
    using Timeline = hypha::reference_audition::VisualTimeline;
    const auto begin = Timeline::outputSample (binding.sourceCueStartSample, sourceRate, binding.hostRate);
    const auto end = Timeline::outputSample (binding.sourceCueEndSample, sourceRate, binding.hostRate);
    const auto wire = receipt->matchedCue (begin, end);
    if (! wire) { clear(); return; }
    const auto accepted = kirin_hypha_watch_set_reference_meters (hyphaHandle, revision, &*wire, sizeof (*wire));
    prior = { receipt, hyphaHandle, engine, revision, accepted == 1 };
}
