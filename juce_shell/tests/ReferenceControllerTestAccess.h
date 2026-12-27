#pragma once
#include "../src/reference_audition/ReferenceComparisonController.h"
#include <vector>
#include <chrono>
#include <stdexcept>
#include <thread>

// Test-only read access and a control-thread publication barrier; never fabricates readiness.
namespace hypha::tests::reference_control
{
using Comparison = reference_audition::ReferenceComparisonController;
using Runtime = reference_audition::RuntimeV2Controller;
struct RoleTag { int slot; };
Runtime& roleFor (Comparison&, RoleTag);
template <auto Version, auto Check, auto Reference> struct RolesAccess
{
    friend Runtime& roleFor (Comparison& c, RoleTag tag)
    { return tag.slot == 1 ? c.*Version : tag.slot == 3 ? c.*Reference : c.*Check; }
};
template struct RolesAccess<&Comparison::version, &Comparison::check, &Comparison::reference>;
struct SongCommitLockTag {};
juce::CriticalSection& lockForBChoice (Comparison&, SongCommitLockTag);
template <auto Member> struct SongCommitLockAccess
{ friend juce::CriticalSection& lockForBChoice (Comparison& c, SongCommitLockTag) { return c.*Member; } };
template struct SongCommitLockAccess<&Comparison::targetChoiceLock>;
struct LockTag {};
juce::CriticalSection& lockFor (Runtime&, LockTag);
template <auto Member> struct LockAccess
{ friend juce::CriticalSection& lockFor (Runtime& r, LockTag) { return r.*Member; } };
template struct LockAccess<&Runtime::stateLock>;
struct HostPositionTag {};
std::int64_t hostPositionFor (const Runtime&, HostPositionTag);
template <auto Member> struct HostPositionAccess
{ friend std::int64_t hostPositionFor (const Runtime& r, HostPositionTag) { return (r.*Member).load (std::memory_order_acquire); } };
template struct HostPositionAccess<&Runtime::latestHostPosition>;
struct EventFact
{
    juce::String instanceId, runId, startedId, completedId;
    std::int64_t startedAt = 0, completedAt = 0;
    bool startWritten = false, returnRequested = false;
};
// Seed the already-accepted deferred intent without taking ordinary queueAudition's Select A route.
struct PendingProbeTag {};
std::uint64_t pendingProbe (Comparison&, PendingProbeTag, bool seed);
template <auto Lock, auto Pending, auto Active> struct PendingProbeAccess
{
    friend std::uint64_t pendingProbe (Comparison& c, PendingProbeTag, bool seed)
    {
        const juce::ScopedLock lock (c.*Lock);
        if (seed)
        {
            auto& intent = c.*Pending;
            intent.view = { 3, reference_audition::PendingAuditionView::Stage::checking, "fixture-held-B" };
            intent.intentId = 73;
            (c.*Active).store (intent.intentId, std::memory_order_release);
        }
        return (c.*Active).load (std::memory_order_acquire);
    }
};
template struct PendingProbeAccess<&Comparison::selectionLock, &Comparison::pendingAudition, &Comparison::activePendingIntent>;
struct EventsTag {};
std::vector<EventFact> eventsFor (Runtime&, EventsTag);
template <auto Member> struct EventsAccess
{
    friend std::vector<EventFact> eventsFor (Runtime& r, EventsTag)
    {
        const juce::ScopedLock lock (lockFor (r, {}));
        std::vector<EventFact> result;
        for (const auto& s : r.*Member)
            result.push_back ({ s.context.identity.runtimeInstanceId, s.runId, s.startedEventId,
                                s.completedEventId, s.startedAtMs, s.completedAtMs,
                                s.startWritten, s.returnRequested });
        return result;
    }
};
template struct EventsAccess<&Runtime::auditionEventSessions>;
struct CaptureTag {};
const reference_audition::RuntimeACapture& captureFor (const Runtime&, CaptureTag);
template <auto Member> struct CaptureAccess
{ friend const reference_audition::RuntimeACapture& captureFor (const Runtime& r, CaptureTag) { return r.*Member; } };
template struct CaptureAccess<&Runtime::aCapture>;
struct CalibrationTag {};
reference_audition::RuntimeV2BlindSnapshot calibrationFor (const Runtime&, CalibrationTag);
template <auto Member> struct CalibrationAccess
{ friend reference_audition::RuntimeV2BlindSnapshot calibrationFor (const Runtime& r, CalibrationTag) { return (r.*Member).snapshot(); } };
template struct CalibrationAccess<&Runtime::blind>;
struct CaptureEnabledTag {};
bool captureEnabledFor (const reference_audition::RuntimeACapture&, CaptureEnabledTag);
template <auto Member> struct CaptureEnabledAccess
{ friend bool captureEnabledFor (const reference_audition::RuntimeACapture& c, CaptureEnabledTag) { return (c.*Member).load (std::memory_order_acquire); } };
template struct CaptureEnabledAccess<&reference_audition::RuntimeACapture::captureEnabled>;
struct BlindPublicationFacts
{
    reference_audition::Snapshot snapshot;
    std::uint64_t epoch = 0;
    bool ready = false;
    reference_audition::ReferenceSessionIdentity session;
};
struct BlindFactsTag {};
BlindPublicationFacts publicationFactsFor (Runtime&, BlindFactsTag);
template <auto Epoch, auto Ready, auto Blind> struct BlindFactsAccess
{
    friend BlindPublicationFacts publicationFactsFor (Runtime& r, BlindFactsTag)
    {
        const juce::ScopedLock lock (lockFor (r, {}));
        return { r.snapshot(), (r.*Epoch).load (std::memory_order_acquire),
                 (r.*Ready).load (std::memory_order_acquire), (r.*Blind).activeSessionIdentity() };
    }
};
template struct BlindFactsAccess<&Runtime::auditionEpoch, &Runtime::ready, &Runtime::blind>;
}

namespace hypha::tests::reference_control
{
using Deadline = std::chrono::steady_clock::time_point;
std::uint64_t commitSequence();
bool waitForCommitAfter (std::uint64_t, Deadline);
// Read the notification number BEFORE the predicate. No product lock is held
// while waiting, and no observer mutex is held while reading product state.
template <class Predicate, class Now> bool waitUntil (Deadline deadline, Predicate predicate, Now now)
{
    while (now() < deadline)
    {
        const auto sequence = commitSequence();
        if (now() >= deadline) return false;
        const bool ready = predicate();
        if (now() >= deadline) return false;
        if (ready) return true;
        if (! waitForCommitAfter (sequence, deadline)) return false;
    }
    return false;
}
template <class Predicate> bool waitUntil (Deadline deadline, Predicate predicate)
{ return waitUntil (deadline, predicate, [] { return std::chrono::steady_clock::now(); }); }
template <class Predicate> void await (Predicate predicate, const char* message = "Reference worker stopped making progress")
{
    if (! waitUntil (std::chrono::steady_clock::now() + std::chrono::minutes (5), predicate))
        throw std::runtime_error (message);
}
struct SourcePageTag {};
reference_audition::VisualObservation& sourceVisual (Comparison&, SourcePageTag);
template <auto Visual> struct SourceVisualAccess
{
    friend reference_audition::VisualObservation& sourceVisual (Comparison& c, SourcePageTag)
    { return c.*Visual; }
};
template struct SourceVisualAccess<&Comparison::visual>;

// With no paired source the display omits the empty timeline until A has
// supplied data. Wait for the observer's own publication before the first input.
inline void awaitAInput (Comparison& controller)
{
    auto& visual = sourceVisual (controller, {});
    await ([&] {
        const auto timeline = visual.snapshot();
        return timeline && timeline->observing && visual.inputGeneration() != 0;
    }, "the A observer did not accept input");
}

// The real host state, controller and poll are used; no output grant or DAW is created here.
inline void verifySavedBIdentityWhileRepreparing (const juce::File& root)
{
    const auto require = [] (bool ok, const char* why) { if (! ok) throw std::runtime_error (why); };
    Comparison comparison (root);
    comparison.configure ({"ref-save", {}, 42, true}, 48'000, 2);
    auto& b = roleFor (comparison, {3});
    await ([&] { return ! b.snapshot().songSets.empty(); }, "B catalog known without an editor default");
    const auto options = b.snapshot().songSets.front().songs;
    require (options.size() >= 2, "two test reference choices");
    bool defaultSkipped = false;
    {
        const juce::ScopedLock restore (lockForBChoice (comparison, {}));
        std::thread poll ([&] { defaultSkipped = comparison.snapshot().selectedSongId.isEmpty(); });
        poll.join();
    }
    require (defaultSkipped, "a contended passive poll does not mutate the controller");
    require (comparison.selectSong (options[1].id), "an explicit B wins after the unchanged poll");
    // Model the interval in which the current-format worker is reset before the project
    // has been reapplied. Only established preferences, not old runtime state, are saved.
    b.restoreChoice ({});
    juce::XmlElement xml ("KirinHyphaState");
    comparison.savedSettings().write (xml);
    const auto saved = reference_audition::ReferenceComparisonSettings::read (xml);
    require (saved.reference.target() == options[1].id && saved.reference.cueId.isEmpty(),
             "B saves the explicit choice, not the transient receiver");
    Comparison reopen (root);
    reopen.restoreSettings (saved);
    reopen.configure ({"ref-reopen", {}, 43, true}, 96'000, 1);
    const auto restored = reopen.snapshot();
    require (restored.selectedSongId == options[1].id && restored.audibleComparisonSlot == 0,
             "reopening and repreparing preserves the intended B identity but never starts it");
    auto missing = saved;
    missing.reference.candidateId = "99999999-5555-4999-8999-999999999998";
    reopen.restoreSettings (missing);
    const auto missingState = reopen.snapshot();
    require (missingState.selectedSongId == missing.reference.target() && ! missingState.referenceReady
             && missingState.audibleComparisonSlot == 0,
             "missing B stays a named unavailable preference and does not fall back to another title");
}

void verifyCommitWaitContract();
}
