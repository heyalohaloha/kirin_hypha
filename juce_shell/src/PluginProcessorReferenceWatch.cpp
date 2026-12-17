#include "PluginProcessor.h"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <utility>
#if ! KIRIN_HYPHA_PRE_DISPLAY
#include "reference_audition/ReferenceWatchMeters.h"
#include "reference_audition/ReferenceWatchBalance.h"
#include "reference_audition/ReferenceWatchVersion.h"
#include "HyphaReferenceComponent.h"
#include "HyphaReferenceStages.h"
#include "HyphaWatchReferenceMatch.h"
extern "C"
{
#if JUCE_MAC
__attribute__((visibility("hidden")))
#endif
void kirin_hypha_private_watch_reference_match_deadline (
    KirinHypha*, const KirinWatchReferenceMatchV1*, std::size_t, double, double (*)());
static double referenceWatchSourceClockMs() noexcept
{
    return juce::Time::getMillisecondCounterHiRes();
}
}
#endif

void KirinHyphaProcessorBase::clearReferenceWatchMetersLocked() noexcept
{
    auto& prior = referenceWatchMetersSent;
    if (prior.published && hyphaHandle != nullptr && prior.handle == hyphaHandle
        && prior.engine == analysisApplication.generation())
        kirin_hypha_watch_set_reference_meters (hyphaHandle, 0, nullptr, 0);
    prior.published = false;
}

#if ! KIRIN_HYPHA_PRE_DISPLAY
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

namespace
{
using hypha::reference_audition::Snapshot;
using WatchVersion = hypha::reference_audition::ReferenceWatchVersion;
constexpr auto maxWatchRevision = UINT64_C (9007199254740991);

juce::String seriesKey (const Snapshot& state)
{
    if (state.referenceEditorEpoch == 0 || state.blindPhase != hypha::reference_audition::BlindPhase::inactive
        || (state.comparisonSlot != 1 && state.comparisonSlot != 3)) return {};
    const bool version = state.comparisonSlot == 1;
    const auto& selection = version ? state.versionSelection : state.referenceSelection;
    if (!selection || selection->blindPhase != hypha::reference_audition::BlindPhase::inactive) return {};
    const auto field = [] (const juce::String& text) { return juce::String (text.length()) + ":" + text; };
    const auto count = [] (std::uint64_t n) { return juce::String (static_cast<juce::uint64> (n)) + ":"; };
    auto key = juce::String (state.comparisonSlot) + ":" + count (state.referenceEditorEpoch)
        + count (state.referenceRestoreEpoch) + count (state.referenceSafetyEpoch) + count (state.offlineRenderEpoch)
        + count (selection->selectionGeneration) + count (static_cast<std::uint64_t> (selection->manifestRevision))
        + field (selection->presetId) + field (selection->checkId) + field (selection->candidateId)
        + field (selection->cueId) + field (selection->playbackIdentity);
    if (version)
    {
        key += field (state.selectedVersionId);
        if (state.visualTimeline)
            key += field (state.visualTimeline->binding.key) + count (state.visualTimeline->pass);
    }
    else
    {
        key += field (state.selectedSongSetId) + field (state.selectedSongId);
        if (!state.visualPreferences) return {};
        const auto overlay = state.visualPreferences->overlay();
        if (!overlay.all) return {};
        key += juce::String (static_cast<int> (overlay.drawing)) + ":";
        for (const auto& line : overlay.lines)
            key += field (line.id) + juce::String (line.colour) + ":";
    }
    return key;
}
}
#endif

void KirinHyphaProcessorBase::clearReferenceWatchSeriesLocked() noexcept
{
    auto& prior = referenceWatchSeriesSent;
    if (hyphaHandle != nullptr && prior.handle == hyphaHandle && prior.engine == analysisApplication.generation())
    {
        if (prior.balance) kirin_hypha_watch_set_reference_balance (hyphaHandle, 0, nullptr, 0);
        if (prior.version) kirin_hypha_watch_set_reference_version (hyphaHandle, 0, nullptr, 0);
        kirin_hypha_watch_reference_version_state (hyphaHandle, nullptr, 0);
    }
    prior = {};
}

void KirinHyphaProcessorBase::clearReferenceWatchOutputsLocked() noexcept
{
    clearReferenceWatchMetersLocked();
    clearReferenceWatchSeriesLocked();
}

void KirinHyphaProcessorBase::stageReferenceSeriesWatch (const hypha::reference_ui::State* state,
    const hypha::reference_audition::Snapshot* snapshot, const void* editor, uint8_t versionGroup,
    const hypha::reference_audition::VisualViewChoice* selection, const KirinWatchReferenceVersionStateV1* versionState)
{
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    const auto* manager = juce::MessageManager::getInstanceWithoutCreating();
    if (manager == nullptr || !manager->isThisTheMessageThread() || role != Role::Post) return;
    auto& stage = referenceWatchSeriesStage;
    const auto invalidate = [&]
    {
        if (stage.editor != editor) return;
        stage = {};
        const juce::ScopedTryLock lock (handleLock);
        if (lock.isLocked()) clearReferenceWatchSeriesLocked();
    };
    if (editor == nullptr || state == nullptr || snapshot == nullptr || !referenceLuAllowed()
        || !state->libraryReceived || !state->separateComparisons || state->comparisonSlot != snapshot->comparisonSlot
        || state->osAccess != hypha::os_access::State::ready
        || hypha::reference_ui::isBlindSession (state->blindPhase))
    { invalidate(); return; }
    const auto key = seriesKey (*snapshot);
    if (key.isEmpty() || (state->comparisonSlot == 3 && !state->overlay.all)) { invalidate(); return; }

    const auto selectionKey = state->comparisonSlot == 1 && selection && selection->valid() && !selection->follow
        ? selection->sourceHash + ":" + juce::String (selection->start, 9) + ":" + juce::String (selection->end, 9)
        : juce::String {};
    const bool same = stage.editor == editor && stage.key == key && stage.selectionKey == selectionKey
        && stage.requestedGroup == versionGroup;
    const auto now = juce::Time::getMillisecondCounterHiRes();
    if (!std::isfinite (now) || now < 0) { invalidate(); return; }
    const auto age = now - stage.capturedAt;
    if (same && age >= 0.0 && age < 400.0) return;
    uint64_t engine = 0;
    {
        const juce::ScopedTryLock lock (handleLock);
        if (!lock.isLocked()) return;
        if (hyphaHandle != nullptr && analysisApplication.isReady()) engine = analysisApplication.generation();
        if (!same || stage.engine != engine) clearReferenceWatchSeriesLocked();
    }
    if (engine == 0 || referenceWatchSnapshot == maxWatchRevision) { invalidate(); return; }
    const auto groupStart = same && stage.engine == engine ? stage.groupStartedAt : now;
    auto next = ReferenceWatchSeriesStage {};
    next.editor = editor; next.engine = engine; next.key = key; next.selectionKey = selectionKey;
    next.observedAt = next.capturedAt = now; next.groupStartedAt = groupStart; next.requestedGroup = versionGroup;
    if (state->comparisonSlot == 3)
    {
        const auto& timeline = snapshot->visualTimeline;
        const bool fresh = timeline && timeline == state->visualTimeline && state->aKirin == timeline->aKirin
            && timeline->watchAEnd.fresh (now);
        next.balance = hypha::reference_audition::ReferenceWatchBalance::capture (*state, fresh);
        // When the packet contains live A, its lifetime belongs to that
        // observation, not to a repaint of the saved B curves.
        if (fresh && next.balance && ! next.balance->a.centers.empty())
            next.observedAt = timeline->watchAEnd.observedAtMs;
    }
    else if (state->comparisonSlot == 1 && selection != nullptr)
    {
        auto group = versionGroup <= WatchVersion::stereo ? static_cast<WatchVersion::Group> (versionGroup) : WatchVersion::whole;
        // WHOLE has two independent tables. Each receives an existing Watch
        // assembly interval before the next begins, without another timer.
        if (versionGroup == 6 && static_cast<uint64_t> (std::max (0.0, now - groupStart) / 3000.0) % 2 != 0)
            group = WatchVersion::wholeDetail;
        const auto& timeline = snapshot->visualTimeline;
        const auto step = state->versionStep;
        const auto alignment = timeline && timeline == state->visualTimeline && timeline->binding.aligned
            ? WatchVersion::aligned
            : hypha::reference_ui::kindOf (step) == hypha::reference_ui::StatusKind::waiting
                || step == hypha::reference_ui::SourceStep::ready ? WatchVersion::aligning : WatchVersion::notAligned;
        next.version = WatchVersion::capture (timeline.get(), *selection, group, alignment,
                                               getTotalNumInputChannels(), now);
        if (next.version && next.version->fields.group != WatchVersion::state)
            next.observedAt = next.version->observedAtMs;
    }
    if (state->comparisonSlot == 1 && versionState) next.versionState = *versionState;
    if (!next.balance && !next.version && !next.versionState) { invalidate(); return; }
    next.snapshot = ++referenceWatchSnapshot;
    stage = std::move (next);
   #else
    juce::ignoreUnused (state, snapshot, editor, versionGroup, selection, versionState);
   #endif
}

void KirinHyphaProcessorBase::stageReferenceWatchOutputsLocked (const juce::String& roleName,
    const hypha::reference_audition::Snapshot* runtime, std::uint64_t revision)
{
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    stageReferenceWatchMetersLocked (roleName == "C" ? runtime : nullptr, revision);
    if (hyphaHandle != nullptr && runtime != nullptr && referenceLuAllowed())
    {
        const auto state = hypha::watch_reference_state::capture (*runtime, roleName, revision);
        kirin_hypha_watch_reference_state (hyphaHandle, state.role ? &state : nullptr, state.role ? sizeof (state) : 0);
        const auto match = hypha::watch_reference_match::capture (*runtime, revision, heartbeatLive());
        if (match.role && match.handoff_phase == 3u)
            kirin_hypha_private_watch_reference_match_deadline (
                hyphaHandle, &match, sizeof (match), runtime->expiredCrossRoleWatchAtMs, referenceWatchSourceClockMs);
        else
            kirin_hypha_watch_reference_match (hyphaHandle, match.role ? &match : nullptr, match.role ? sizeof (match) : 0);
    }
    const auto& stage = referenceWatchSeriesStage;
    auto& prior = referenceWatchSeriesSent;
    const auto now = juce::Time::getMillisecondCounterHiRes();
    const auto age = now - stage.observedAt;
    const auto engine = analysisApplication.generation();
    const bool current = runtime != nullptr && hyphaHandle != nullptr && referenceLuAllowed()
        && stage.engine == engine && stage.snapshot != 0 && stage.key == seriesKey (*runtime);
    if (!current || (stage.balance && roleName != "B"))
    { clearReferenceWatchSeriesLocked(); return; }
    if (prior.handle != hyphaHandle || prior.engine != engine || prior.revision != revision || prior.key != stage.key)
        clearReferenceWatchSeriesLocked();
    const auto capturedAge = now - stage.capturedAt;
    if (stage.versionState && capturedAge >= 0.0 && capturedAge < 750.0)
    {
        auto version = *stage.versionState;
        version.revision = revision;
        if (version.media_remaining_ms != UINT32_MAX)
        {
            version.media_remaining_ms -= std::min (version.media_remaining_ms, static_cast<uint32_t> (capturedAge));
            if (version.media_remaining_ms == 0 && (version.media_state == 1 || version.media_state == 2))
            { version.media_state = 0; version.switching = 4u; }
        }
        kirin_hypha_watch_reference_version_state (hyphaHandle, &version, sizeof (version));
    }
    else kirin_hypha_watch_reference_version_state (hyphaHandle, nullptr, 0);
    // Expire the captured plots on their own clock; keep the separately
    // witnessed Version switching state above, which did not use this capture.
    if (!(age >= 0.0 && age < 1500.0))
    {
        if (prior.balance) kirin_hypha_watch_set_reference_balance (hyphaHandle, 0, nullptr, 0);
        if (prior.version) kirin_hypha_watch_set_reference_version (hyphaHandle, 0, nullptr, 0);
        prior = {};
        return;
    }
    // Rust owns the immutable packet after admission and rotates its parts
    // independently. Do not rebuild it or renew its age on a service repaint.
    if (prior.snapshot == stage.snapshot
        && (!stage.balance || prior.balance) && (!stage.version || prior.version)) return;
    const bool balance = stage.balance && stage.balance->submit (hyphaHandle, revision, stage.snapshot);
    const bool version = stage.version && stage.version->submit (hyphaHandle, revision, stage.snapshot);
    prior = { hyphaHandle, engine, revision, stage.snapshot, stage.key, balance, version };
   #else
    juce::ignoreUnused (roleName, runtime, revision);
   #endif
}
