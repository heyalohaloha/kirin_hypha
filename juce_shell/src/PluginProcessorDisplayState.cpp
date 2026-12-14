#include "PluginProcessor.h"
#include "HyphaObservatoryContract.h"
#include "HyphaObservatoryResizeContract.h"
#include "HyphaMetricReferenceZero.h"
#include "HyphaReferenceLuProjection.h"
#include "HyphaWatchReferenceLuDetail.h"
#if ! KIRIN_HYPHA_PRE_DISPLAY
 #include "HyphaReferenceCompareFacts.h"
 #include "HyphaReferenceComponent.h"
#endif
#include "kirin_hypha_vu_calibration_ffi.h"
#include "kirin_hypha_watch_metadata.h"
#include <algorithm>

void KirinHyphaProcessorBase::setObservatoryDomainPreference (uint8_t value)
{
    namespace obs = hypha::observatory;
    const auto domainRole = role == Role::Post ? obs::Role::post : obs::Role::pre;
    const auto bounded = obs::stateValue (obs::domainFromState (domainRole, value));
    if (preferredObservatoryDomain.exchange (bounded, std::memory_order_acq_rel) != bounded)
        updateHostDisplay (ChangeDetails {}.withNonParameterStateChanged (true));
}

void KirinHyphaProcessorBase::setObservatoryTargetPreference (uint8_t value)
{
    const uint8_t bounded = value < 2u ? value : uint8_t { 0 };
    if (preferredObservatoryTarget.exchange (bounded, std::memory_order_acq_rel) != bounded)
        updateHostDisplay (ChangeDetails {}.withNonParameterStateChanged (true));
}

void KirinHyphaProcessorBase::setObservatoryTimeRangePreference (uint8_t value)
{
    const uint8_t bounded = value < 5u ? value : uint8_t { 0 };
    if (preferredObservatoryTimeRange.exchange (bounded, std::memory_order_acq_rel) != bounded)
        updateHostDisplay (ChangeDetails {}.withNonParameterStateChanged (true));
}

void KirinHyphaProcessorBase::setMeasureModePreference (uint8_t mode)
{
    if (role == Role::Post && mode <= 2u
        && preferredMeasureMode.exchange (mode, std::memory_order_acq_rel) != mode)
    {
        signalMeasureCallback.invalidateForNativeRelease();
        updateHostDisplay (ChangeDetails {}.withNonParameterStateChanged (true));
    }
}

void KirinHyphaProcessorBase::setMeterContextPreference (
    hypha::meter_context::MeterContext value, bool notifyHost)
{
    const auto encoded = hypha::meter_context::stateValue (value);
    if (! hypha::meter_context::drumAttackAvailable (value)
        && hypha::analysis::isAttack (requestedAnalysisDemand()))
        releaseAnalysisDemand (analysisDemandOwner.currentOwner());
    const bool changed = preferredMeterContext.exchange (encoded, std::memory_order_acq_rel) != encoded;
   #if defined (KIRIN_HYPHA_APP_REF_TRIAL) && ! KIRIN_HYPHA_PRE_DISPLAY
    if (changed && role == Role::Post && value != hypha::meter_context::MeterContext::twoMix)
    {
        // TRACK is an immediate DAW selection, even between two callbacks.
        // Discard only unfinished matches; a published match remains reusable.
        appRefOutput.chooseApp (false);
        appRefOutput.returnForTrack();
    }
   #endif
    if (changed)
    {
        {
            const juce::ScopedLock lock (handleLock);
            if (hyphaHandle != nullptr)
                kirin_hypha_watch_set_measurement (hyphaHandle,
                    hypha::meter_context::watchContextCode (meterContextPreference()));
        }
        // The explicit context chooses the Blind gain policy. Never continue a prepared or active
        // trial under a newly selected context.
        localBlindProductSession.invalidate();
        if (localBlindProductSession.needsService())
            requestServiceTimer();
    }
    if (changed && notifyHost)
        updateHostDisplay (ChangeDetails {}.withNonParameterStateChanged (true));
}

void KirinHyphaProcessorBase::setScaleModePreference (
    hypha::meter_context::ScaleMode value)
{
    const auto encoded = hypha::meter_context::stateValue (value);
    if (preferredScaleMode.exchange (encoded, std::memory_order_acq_rel) != encoded)
        updateHostDisplay (ChangeDetails {}.withNonParameterStateChanged (true));
}

void KirinHyphaProcessorBase::setHybridVuOnRecordPreference (bool enabled)
{
    if (preferredHybridVuOnRecord.exchange (enabled, std::memory_order_acq_rel) != enabled)
        updateHostDisplay (ChangeDetails {}.withNonParameterStateChanged (true));
}

bool KirinHyphaProcessorBase::hybridVuOnRecordPreference() const noexcept
{
    return preferredHybridVuOnRecord.load (std::memory_order_acquire);
}

bool KirinHyphaProcessorBase::manualHybridVuSelection() const noexcept
{
    return manualHybridVuSelected.load (std::memory_order_acquire);
}

void KirinHyphaProcessorBase::setManualHybridVuSelection (bool visible) noexcept
{
    manualHybridVuSelected.store (visible, std::memory_order_release);
}

juce::String KirinHyphaProcessorBase::hybridVuCalibrationScope() const
{
    const juce::ScopedLock lock (handleLock);
    if (! writesEnabled.load (std::memory_order_acquire) || hyphaHandle == nullptr) return {};
    std::array<char, 65> project {}, instance {}; // full legal 64 bytes plus the NUL
    if (! kirin_hypha_get_vu_calibration_locator (hyphaHandle,
            project.data(), project.size(), instance.data(), instance.size())) return {};
    return hypha::vu_calibration::scopeKey (juce::String::fromUTF8 (project.data()),
                                          juce::String::fromUTF8 (instance.data()));
}

int KirinHyphaProcessorBase::refreshHybridVuCalibration()
{
    jassert (juce::MessageManager::getInstance()->isThisTheMessageThread());
    return hybridVuCalibration.read (hybridVuCalibrationScope(),
                                    juce::Time::getApproximateMillisecondCounter());
}

bool KirinHyphaProcessorBase::setHybridVuCalibration (int value, const juce::String& expectedScope)
{
    jassert (juce::MessageManager::getInstance()->isThisTheMessageThread());
    const auto scope = hybridVuCalibrationScope();
    return scope.isNotEmpty() && scope == expectedScope && hybridVuCalibration.set (
        scope, value, juce::Time::getApproximateMillisecondCounter());
}

void KirinHyphaProcessorBase::setLuChoicePreference (uint8_t packed)
{
    if (preferredLuChoice.exchange (packed, std::memory_order_acq_rel) != packed)
        updateHostDisplay (ChangeDetails {}.withNonParameterStateChanged (true));
}

void KirinHyphaProcessorBase::shareLuZero (const hypha::lu_needle::Facts& facts)
{
    jassert (juce::MessageManager::getInstance()->isThisTheMessageThread());
    const auto scope = hybridVuCalibrationScope();
    luSharedZero.publish (scope, facts, metricChainDemand.currentOwnership (scope));
}

hypha::lu_needle::Facts KirinHyphaProcessorBase::sharedLuZero()
{
    jassert (juce::MessageManager::getInstance()->isThisTheMessageThread());
    return luSharedZero.read (hybridVuCalibrationScope(), juce::Time::currentTimeMillis());
}

bool KirinHyphaProcessorBase::setObservatoryEditorSizePreference (int width, int height)
{
    if (! hypha::observatory::validEditorSize (width, height))
        return false;
    const auto packed = hypha::observatory::packEditorSize ({ width, height });
    return preferredEditorSize.exchange (packed, std::memory_order_acq_rel) != packed;
}

void KirinHyphaProcessorBase::notifyObservatoryEditorSizeChanged()
{
    updateHostDisplay (ChangeDetails {}.withNonParameterStateChanged (true));
}

void KirinHyphaProcessorBase::setSpectrumAveragePreference (hypha::spectrum_average::Choice value)
{
    if (spectrumAverage.set (value))
        updateHostDisplay (ChangeDetails {}.withNonParameterStateChanged (true));
}

void KirinHyphaProcessorBase::setDisplaySettingsPreference (hypha::display_settings::Values value)
{
    if (displaySettings.set (value))
        updateHostDisplay (ChangeDetails {}.withNonParameterStateChanged (true));
}

// B の Balance の重ね比べ（ONE／ALL・描き方・出した線）。保存する表示の選択なので、ほかの表示の選択と並べる。
bool KirinHyphaProcessorBase::setReferenceOverlay (const hypha::reference_audition::BalanceOverlay& overlay)
{
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    return referenceAuditionController != nullptr && referenceAuditionController->setOverlay (overlay);
   #else
    juce::ignoreUnused (overlay);
    return false;
   #endif
}

// C の画面の CUE／SONG（比べる値）。保存する表示の選択なので、重ね比べと並べる。
bool KirinHyphaProcessorBase::setReferenceCheckSong (bool song)
{
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    return referenceAuditionController != nullptr && referenceAuditionController->setCheckSong (song);
   #else
    juce::ignoreUnused (song);
    return false;
   #endif
}

hypha::metric_needle::Face KirinHyphaProcessorBase::metricFacePreference() const noexcept
{
    const auto saved = preferredMetricFace.load (std::memory_order_acquire);
    return hypha::metric_needle::restoredFace (saved == 255 ? std::nullopt : std::optional<int> (saved), luChoicePreference());
}
void KirinHyphaProcessorBase::setMetricFacePreference (hypha::metric_needle::Face face)
{
    const auto saved = static_cast<uint8_t> (hypha::metric_needle::normaliseFace (static_cast<int> (face)));
    if (preferredMetricFace.exchange (saved, std::memory_order_acq_rel) != saved)
        updateHostDisplay (ChangeDetails {}.withNonParameterStateChanged (true));
}

void KirinHyphaProcessorBase::setReferenceMetricObservationEnabled (bool enabled)
{
    // Editor close withdraws only its demand. Another PRE window may still need
    // the POST-owned Reference job and its processor-lifetime publication.
    if (metricChainDemand.local() == enabled) return;
    metricChainDemand.local (enabled);
    if (role == Role::Pre && !enabled) metricChainDemand.withdraw();
    requestServiceTimer();
}

#if ! KIRIN_HYPHA_PRE_DISPLAY
namespace
{
juce::String referenceCompareKey (const hypha::reference_audition::Snapshot& snapshot)
{
    const auto& c = snapshot.checkSelection ? *snapshot.checkSelection : snapshot;
    const auto field = [] (const juce::String& text)
    { return juce::String (text.length()) + ":" + text; };
    const auto windows = snapshot.visualPreferences ? snapshot.visualPreferences->aWindows()
                                                     : hypha::reference_audition::AWindowChoices {};
    const auto song = snapshot.visualPreferences && snapshot.visualPreferences->checkSong();
    const auto pass = snapshot.visualTimeline ? snapshot.visualTimeline->pass : 0;
    // Match the Check receipt used by CheckMenuChoice: a preset or accepted
    // playback can change without renaming the visible Check, song or Cue.
    return field (snapshot.selectedSongSetId) + field (snapshot.selectedSongId)
        + field (c.presetId) + field (c.checkId) + field (c.candidateId) + field (c.cueId)
        + field (c.playbackIdentity)
        + field (juce::String (static_cast<juce::uint64> (snapshot.referenceRestoreEpoch)))
        + field (juce::String (static_cast<juce::uint64> (c.selectionGeneration)))
        + field (juce::String (static_cast<juce::int64> (c.manifestRevision)))
        + field (juce::String (static_cast<juce::uint64> (pass)))
        + field (snapshot.comparisonMode) + ":" + juce::String (static_cast<int> (windows.of (2)))
        + ":" + juce::String (windows.secondsOf (2)) + (song ? ":song" : ":cue");
}
}
#endif

void KirinHyphaProcessorBase::clearReferenceCompareWatch()
{
    const juce::ScopedTryLock guard (handleLock);
    if (!guard.isLocked()) return;
    if (hyphaHandle != nullptr && referenceLuStamp.handle == hyphaHandle
        && referenceLuStamp.engine == analysisApplication.generation())
        kirin_hypha_watch_set_reference_compare (hyphaHandle, 0, 0, 0, nullptr, 0);
    referenceComparePendingClear = false;
}

void KirinHyphaProcessorBase::stageReferenceCompareWatch (
    const hypha::reference_ui::State* state, const hypha::reference_audition::Snapshot* snapshot,
    const void* editor)
{
#if ! KIRIN_HYPHA_PRE_DISPLAY
    const auto* manager = juce::MessageManager::getInstanceWithoutCreating();
    if (manager == nullptr || !manager->isThisTheMessageThread() || role != Role::Post) return;
    const auto invalidate = [&]
    {
        if (referenceCompareStage.editor != editor) return;
        referenceCompareStage = {};
        referenceComparePendingClear = true;
        clearReferenceCompareWatch();
    };
    if (editor == nullptr || state == nullptr || snapshot == nullptr || !referenceLuAllowed()
        || !state->libraryReceived || !state->separateComparisons || state->comparisonSlot != 2
        || snapshot->blindPhase != hypha::reference_audition::BlindPhase::inactive
        || !state->visualTimeline || state->visualTimeline != snapshot->visualTimeline)
    { invalidate(); return; }

    const auto& c = snapshot->checkSelection ? *snapshot->checkSelection : *snapshot;
    const auto& binding = state->visualTimeline->binding;
    if (binding.hidden || binding.source == nullptr || c.checkId.isEmpty()
        || binding.checkId != c.checkId || binding.presetId != c.presetId)
    { invalidate(); return; }
    const auto key = referenceCompareKey (*snapshot);
    const auto now = juce::Time::getMillisecondCounterHiRes();
    if (referenceCompareStage.key != key)
    {
        referenceCompareStage = {};
        referenceComparePendingClear = true;
        clearReferenceCompareWatch();
    }
    if (referenceCompareStage.editor == editor && now - referenceCompareStage.stagedAtMs < 500.0) return;
    std::uint64_t engine = 0;
    {
        const juce::ScopedTryLock guard (handleLock);
        if (!guard.isLocked()) return;
        engine = hyphaHandle && analysisApplication.isReady() ? analysisApplication.generation() : 0;
    }
    if (engine == 0) { invalidate(); return; }
    const auto facts = hypha::reference_ui::watchCompareFacts (*state);
    referenceCompareStage = { editor, key, now, engine, facts.scope, facts.level, facts.values };
    if (facts.scope == 0 || facts.level == 0)
    {
        referenceComparePendingClear = true;
        clearReferenceCompareWatch();
    }
#else
    juce::ignoreUnused (state, snapshot, editor);
#endif
}

void KirinHyphaProcessorBase::serviceReferenceMetrics()
{
    if (!metricChainDemand.serviceDue()) return;
    const auto scope = hybridVuCalibrationScope();
    const auto sampleRate = getSampleRate();
    const auto rate = std::isfinite (sampleRate) && sampleRate >= 8000 && sampleRate <= 384000
        && std::floor (sampleRate) == sampleRate ? static_cast<std::uint32_t> (sampleRate) : 0u;
    const auto channels = static_cast<std::uint32_t> (getTotalNumInputChannels());
    const bool permitted = stereoWorkflowsSupported() && licenseIsOs();
    if (role == Role::Pre)
    { metricChainDemand.request (scope, rate, channels, permitted && metricChainDemand.local()); return; }
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    std::shared_ptr<hypha::reference_audition::ReferenceComparisonController> controller;
    std::uint64_t engine = 0;
    {
        const juce::ScopedLock lock (handleLock);
        controller = referenceAuditionController;
        engine = analysisApplication.isReady() ? analysisApplication.generation() : 0;
    }
    const auto retirePublishedMetricZeros = [&]
    {
        if (!metricChainDemand.currentOwnership (scope)) return;
        for (std::size_t i = 0; i < 3; ++i)
            shareMetricZero (scope, hypha::metric_needle::referenceZero ({}, false, sampleRate, channels, i), true);
    };
    if (!controller)
    {
        shareLuZero ({});
        retirePublishedMetricZeros();
        serviceReferenceLu (nullptr);
        metricChainDemand.selectionOwnership (scope, false, false);
        return;
    }
    const auto selection = controller->snapshot();
    const bool selected = permitted && selection.libraryReceived && hypha::lu_needle::zeroRole (selection) != nullptr;
    if (!selected)
    {
        // Revoke admission/publication first. Worker-held leases keep the lock
        // alive until cancellation completes, even after this processor yields.
        controller->setMetricObservationEnabled (false);
        controller->setMetricOwnershipLease ({});
        retirePublishedMetricZeros();
        // An unselected POST may publish availability only while no selected
        // owner holds the common lease. Release immediately, never monopolise it.
        const auto lease = metricChainDemand.ownership (scope);
        if (lease) shareLuZero (hypha::lu_needle::referenceFacts (selection,
            permitted && selection.libraryReceived, hypha::lu_needle::Window::integrated));
        metricChainDemand.selectionOwnership (scope, false, false);
        serviceReferenceLu (nullptr);
        return;
    }
    // Only a selected Reference can serve PRE demand; do not scan the peer directory otherwise.
    const bool wanted = metricChainDemand.local() || metricChainDemand.requested (scope, rate, channels);
    const auto ownership = metricChainDemand.selectionOwnership (scope, selected, true);
    controller->setMetricOwnershipLease (wanted ? ownership : nullptr);
    controller->setMetricObservationEnabled (wanted && ownership != nullptr);
    if (!ownership) { serviceReferenceLu (nullptr); return; }
    const auto runtime = controller->snapshot();
    if (scope != hybridVuCalibrationScope()) { serviceReferenceLu (nullptr); return; }
    const bool readable = permitted && runtime.libraryReceived;
    const auto facts = hypha::lu_needle::referenceFacts (runtime, readable, hypha::lu_needle::Window::integrated);
    shareLuZero (facts);
    serviceReferenceLu (facts.readable ? &facts : nullptr, scope, engine, referenceCompareKey (runtime), &runtime);
    if (!wanted) return; // LU zero never starts a metric analysis worker.
    for (std::size_t i = 0; i < 3; ++i)
        shareMetricZero (scope, hypha::metric_needle::referenceZero (runtime, readable, sampleRate, channels, i));
   #endif
}

bool KirinHyphaProcessorBase::referenceLuAllowed() const
{
#if KIRIN_HYPHA_PRE_DISPLAY
    return false;
#else
    if (role != Role::Post || isNonRealtime() || liveCompare.authority.restoring()
        || meterContextPreference() != hypha::meter_context::MeterContext::twoMix)
        return false;
    using hypha::output_owner::State;
    using hypha::output_owner::bit;
    const auto blind = bit (State::liveBlind) | bit (State::localBlind) | bit (State::versionBlind);
    return (outputStates() & blind) == 0;
#endif
}

void KirinHyphaProcessorBase::serviceReferenceLu (const hypha::lu_needle::Facts* facts,
                                                  const juce::String& scope, std::uint64_t engine,
                                                  const juce::String& comparisonKey,
                                                  const hypha::reference_audition::Snapshot* runtime)
{
    const auto* manager = juce::MessageManager::getInstanceWithoutCreating();
    if (manager == nullptr || ! manager->isThisTheMessageThread() || role != Role::Post) return;
    namespace rlu = hypha::reference_lu_projection;
    const bool allowed = facts != nullptr && engine != 0 && scope.isNotEmpty() && referenceLuAllowed();
    if (!allowed) referenceLuRetirePending = true;
    const juce::ScopedTryLock ownership (handleLock);
    if (!ownership.isLocked()) return;
    const auto generation = analysisApplication.generation();
    const bool same = hyphaHandle != nullptr && referenceLuStamp.handle == hyphaHandle
        && referenceLuStamp.engine == generation;
    if (!same) { clearReferenceWatchOutputsLocked(); referenceLuStamp = {}; }
    const auto retire = [&]
    {
        if (referenceLuStamp.handle != nullptr)
        {
            kirin_hypha_watch_set_reference_lu (hyphaHandle, 2u, 0u, rlu::missing, rlu::missing, 0u, nullptr, 0u);
            kirin_hypha_watch_set_reference_compare (hyphaHandle, 0, 0, 0, nullptr, 0);
        }
        clearReferenceWatchOutputsLocked();
        referenceLuStamp = {};
        referenceLuRetirePending = false;
    };
    if (referenceLuRetirePending) retire();
    if (!allowed || !referenceLuAllowed() || !analysisApplication.isReady() || generation != engine || hyphaHandle == nullptr)
    {
        retire();
        return;
    }
    const auto field = [] (const juce::String& value) { return juce::String (value.length()) + ":" + value; };
    const auto selectionKey = [&] (const auto* selected)
    {
        if (selected == nullptr) return juce::String ("0:");
        return field (selected->presetId) + field (selected->checkId) + field (selected->candidateId)
            + field (selected->cueId) + field (selected->playbackIdentity)
            + field (juce::String (static_cast<juce::uint64> (selected->selectionGeneration)));
    };
    const auto key = field (scope) + field (facts->song) + field (facts->role)
        + field (juce::String (static_cast<int> (facts->zero))) + field (comparisonKey)
        + (runtime == nullptr ? juce::String {} : field (juce::String (runtime->comparisonSlot))
            + field (runtime->selectedVersionId) + field (selectionKey (hypha::lu_needle::zeroRole (*runtime)))
            + field (selectionKey (runtime->versionSelection.get())));
    if (referenceLuStamp.key != key && referenceLuRevision == rlu::maxExactRevision)
    {
        retire();
        referenceLuRevision = 0;
    }
    const auto revision = referenceLuStamp.key == key ? referenceLuStamp.revision : ++referenceLuRevision;
    const rlu::Gate gate { true, true, true, true, true, referenceLuStamp.handle != nullptr };
    const rlu::Observation observation { true, rlu::Window::integrated, static_cast<rlu::Zero> (facts->zero),
                                         revision, facts->zeroLufs, std::nullopt };
    const auto projected = rlu::project (gate, observation);
    if (projected.action == rlu::Action::retire) { retire(); return; }
    if (projected.action != rlu::Action::publish) return;
    const auto utf8 = facts->song.toUTF8();
    const auto* bytes = reinterpret_cast<const std::uint8_t*> (utf8.getAddress());
    const auto size = static_cast<std::size_t> (facts->song.getNumBytesAsUTF8());
    auto count = std::min (size, std::size_t { 320 });
    while (count > 0 && count < size && (bytes[count] & 0xc0u) == 0x80u) --count;
    kirin_hypha_watch_set_reference_lu (hyphaHandle, static_cast<std::uint8_t> (projected.window),
        static_cast<std::uint8_t> (projected.zero), projected.deltaLu, projected.zeroLufs,
        projected.revision, count == 0 ? nullptr : bytes, count);
    referenceLuStamp = { generation, revision, hyphaHandle, key };
    if (runtime != nullptr && hypha::lu_needle::packedLuFace (luChoicePreference()))
    {
        const auto detail = hypha::watch_reference_lu_detail::capture (*runtime, *facts, revision,
            hypha::lu_needle::packedWindow (luChoicePreference()));
        kirin_hypha_watch_reference_lu_detail (hyphaHandle, &detail, sizeof (detail));
    }
    else kirin_hypha_watch_reference_lu_detail (hyphaHandle, nullptr, 0);
    stageReferenceWatchOutputsLocked (facts->role, runtime, revision);
    const auto& comparison = referenceCompareStage;
    const auto ageMs = juce::Time::getMillisecondCounterHiRes() - comparison.stagedAtMs;
    if (!referenceComparePendingClear && comparison.editor != nullptr && comparison.engine == generation
        && comparison.key == comparisonKey && ageMs >= 0.0 && ageMs < 1500.0
        && comparison.scope != 0 && comparison.level != 0)
        kirin_hypha_watch_set_reference_compare (hyphaHandle, revision, comparison.scope, comparison.level,
                                                   comparison.values.data(), comparison.values.size());
    else
        kirin_hypha_watch_set_reference_compare (hyphaHandle, 0, 0, 0, nullptr, 0);
    referenceComparePendingClear = false;
}

void KirinHyphaProcessorBase::shareMetricZero (const juce::String& scope,
    const hypha::metric_needle::SharedReferenceZero& zero, bool retiring)
{
    jassert (juce::MessageManager::getInstance()->isThisTheMessageThread());
    const auto ownership = metricChainDemand.currentOwnership (scope);
    if (!ownership) return;
    // B/C have independent selection counters. The shared writer owns one
    // monotonic publication sequence so switching roles cannot go backwards.
    if (sharedMetricRevision == std::numeric_limits<std::uint64_t>::max()) return;
    auto sequenced = zero;
    sequenced.generation = ++sharedMetricRevision;
    metricSharedZero.publish (scope, sequenced, juce::Time::currentTimeMillis(), retiring);
}
hypha::metric_needle::SharedReferenceZero KirinHyphaProcessorBase::sharedMetricZero (hypha::metric_needle::Face face, bool readable)
{
    jassert (juce::MessageManager::getInstance()->isThisTheMessageThread());
    const auto rate = getSampleRate();
    return metricSharedZero.read (hybridVuCalibrationScope(), face,
        std::isfinite (rate) && rate >= 8000 && rate <= 384000 ? static_cast<std::uint32_t> (rate) : 0u,
        static_cast<std::uint32_t> (getTotalNumInputChannels()), readable && stereoWorkflowsSupported());
}
