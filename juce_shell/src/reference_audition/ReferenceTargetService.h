#pragma once
#include "ReferenceTargetMeasurement.h"
#include "ReferenceTargetFile.h"
#include "../HyphaThreadName.h"
#include "ReferenceTargetTypes.h"
#include "ReferenceTestCommitObserver.h"
#include <atomic>
#include <optional>
#include <deque>
#include <utility>

namespace hypha::reference_audition
{
// Only project facts are shared. The worker owns each decoder and its short-lived PCM buffers.
class TargetService final : private juce::Thread
{
public:
    using Clock = std::function<double()>;
    explicit TargetService (std::function<void()> changed = {}, std::function<void(bool)> selected = {},
                            Clock clock = juce::Time::getMillisecondCounterHiRes,
                            std::function<void (const juce::StringArray&, std::uint64_t)> added = {})
        : juce::Thread ("Reference target"), stateChanged (std::move (changed)), selectionChanged (std::move (selected)),
          nowMs (std::move (clock)), targetsAdded (std::move (added)) { startThread (juce::Thread::Priority::low); }
    ~TargetService() override { signalThreadShouldExit(); ++generation; notify(); stopThread (-1); }
    TargetSnapshot snapshot() const
    {
        const juce::ScopedLock guard (mutex);
        auto result = state;
        if (nowMs() >= issueUntilMs) result.issue.clear();
        result.waiting = static_cast<int> (waitingFiles.size()) + (waitingCapture ? 1 : 0);
        result.showingQueue = ! result.measuring && result.waiting > 0 && result.issue.isEmpty();
        if (result.showingQueue)
            result.issue = juce::String (result.waiting) + " QUEUED / REMOVE A TARGET TO CONTINUE";
        return result;
    }
    int cueBlocks() const
    {
        const juce::ScopedLock guard (mutex);
        const auto* target = state.collection.find (state.collection.selected);
        return target ? static_cast<int> (std::clamp (std::round (target->duration * 10.0), 30.0, 6000.0)) : 0;
    }
    bool waitUntilIdle (int timeoutMs) { return settled.wait (timeoutMs); }
   #if defined(KIRIN_REFERENCE_TEST_COMMIT_OBSERVER)
    void setBeforePublishForTest (std::function<void()> probe) { const juce::ScopedLock guard (mutex); beforePublish = std::move (probe); }
   #endif
    void restore (TargetCollection value)
    {
        const juce::ScopedLock guard (mutex);
        const auto epoch = state.restoreEpoch + 1;
        ++dropEpoch; ++generation; pending.reset(); waitingFiles.clear(); waitingCapture.reset(); state = {}; state.restoreEpoch = epoch; state.collection = std::move (value);
        publishSelection();
        if (! workerActive) settled.signal();
        notify();
    }
    bool importFiles (const juce::StringArray& files, std::uint64_t restoreEpoch = 0)
    {
        if (files.isEmpty()) return false;
        // A slow volume must not hold the service lock or revive a drop after CANCEL.
        std::uint64_t epoch;
        {
            const juce::ScopedLock guard (mutex);
            if (restoreEpoch != 0 && restoreEpoch != state.restoreEpoch) return false;
            epoch = dropEpoch;
        }
        std::vector<TargetFile> dropped;
        dropped.reserve (static_cast<size_t> (files.size()));
        for (const auto& path : files) dropped.emplace_back (path);
        const juce::ScopedLock guard (mutex);
        if (epoch != dropEpoch) return false;
        if (! isThreadRunning() && ! startThread (juce::Thread::Priority::low)) { setIssue ("MEASUREMENT DID NOT START"); return false; }
        // A song that already waits is not queued again; the newer drop replaces its revision.
        const auto queued = waitingFiles.size();
        for (auto& file : dropped)
        {
            const auto end = waitingFiles.begin() + static_cast<std::ptrdiff_t> (queued);
            const auto same = std::find_if (waitingFiles.begin(), end, [&] (const auto& item) { return item.file == file.file; });
            if (same != end) *same = std::move (file);
            else waitingFiles.push_back (std::move (file));
        }
        state.issue.clear();
        resume();
        return true;
    }
    bool cancel (std::uint64_t restoreEpoch = 0)
    {
        const juce::ScopedLock guard (mutex);
        if (restoreEpoch != 0 && restoreEpoch != state.restoreEpoch) return false;
        ++dropEpoch; ++generation; pending.reset(); waitingFiles.clear(); waitingCapture.reset(); state.measuring = false; state.progress = 0; state.issue.clear();
        if (! workerActive) settled.signal();
        notify(); return true;
    }
    bool add (MeasuredTarget target, std::uint64_t restoreEpoch = 0)
    {
        const juce::ScopedLock guard (mutex);
        if (restoreEpoch != 0 && restoreEpoch != state.restoreEpoch) return false;
        if (state.measuring) { setIssue ("MEASURING"); return false; }
        if (! target.valid()) { setIssue ("A SPAN UNAVAILABLE"); return false; }
        if (waitingCapture || ! waitingFiles.empty()) return false;
        if (state.collection.items.size() >= TargetCollection::capacity)
        {
            if (! isThreadRunning() && ! startThread (juce::Thread::Priority::low)) { setIssue ("MEASUREMENT DID NOT START"); return false; }
            waitingCapture = std::move (target);
        }
        else state.collection.items.push_back (std::move (target));
        ++state.revision; state.issue.clear(); return true;
    }
    bool select (const juce::String& id, std::uint64_t restoreEpoch = 0)
    {
        const juce::ScopedLock guard (mutex);
        if (restoreEpoch != 0 && restoreEpoch != state.restoreEpoch) return false;
        if (id.isNotEmpty() && ! state.collection.find (id)) return false;
        state.collection.selected = id; state.issue.clear(); publishSelection(); ++state.revision; return true;
    }
    bool remove (const juce::String& id, std::uint64_t restoreEpoch = 0)
    {
        const juce::ScopedLock guard (mutex);
        if (restoreEpoch != 0 && restoreEpoch != state.restoreEpoch) return false;
        if (! state.collection.find (id)) return false;
        auto& values = state.collection.items;
        values.erase (std::remove_if (values.begin(), values.end(), [&] (const auto& item) { return item.id == id; }), values.end());
        if (state.collection.selected == id) state.collection.selected.clear();
        publishSelection();
        ++state.revision; state.issue.clear(); resume(); return true;
    }
    void report (juce::String issue) { const juce::ScopedLock guard (mutex); setIssue (std::move (issue)); }

private:
    struct Job
    {
        std::uint64_t generation;
        std::vector<TargetFile> files;
        std::optional<MeasuredTarget> capture;
        juce::String firstFailure;
    };
    std::uint64_t dropEpoch = 0;
    std::deque<TargetFile> waitingFiles;
    std::optional<MeasuredTarget> waitingCapture;
    // Under mutex, after a drop, a removal or a worker commit. A removal during decoding
    // is picked up at commit. Never look at a later A window to fill an earlier request.
    void resume()
    {
        if (state.measuring || state.collection.items.size() >= TargetCollection::capacity
            || (! waitingCapture && waitingFiles.empty())) return;
        const auto slots = TargetCollection::capacity - state.collection.items.size();
        Job job { ++generation, {}, std::exchange (waitingCapture, std::nullopt), {} };
        for (size_t i = job.capture ? 1 : 0; i < slots && ! waitingFiles.empty(); ++i)
        {
            job.files.push_back (std::move (waitingFiles.front()));
            waitingFiles.pop_front();
        }
        settled.reset(); state.measuring = true; state.progress = 0.0;
        pending = std::move (job);
        notify();
    }
    mutable juce::CriticalSection mutex;
    TargetSnapshot state;
    std::optional<Job> pending;
    bool workerActive = false;
    std::atomic<std::uint64_t> generation { 0 };
    juce::WaitableEvent settled { true };
    const std::function<void()> stateChanged;
    const std::function<void(bool)> selectionChanged; // Atomic control publication only; no UI or Runtime locks under mutex.
    const Clock nowMs;
    const std::function<void (const juce::StringArray&, std::uint64_t)> targetsAdded;
    double issueUntilMs = 0.0;
    void setIssue (juce::String issue)
    {
        const auto reason = issue.fromLastOccurrenceOf (" / ", false, false);
        const bool failed = reason == "MEASUREMENT UNAVAILABLE" || reason == "MEASUREMENT DID NOT START" || reason == "The file ends early. Export it again."
                         || reason == "FILE UNREADABLE" || reason == "AUDIO INVALID";
        issueUntilMs = nowMs() + (failed ? 30000.0 : 5000.0);
        state.issue = std::move (issue);
    }
    void publishSelection() { if (selectionChanged) selectionChanged (state.collection.selected.isNotEmpty()); }
   #if defined(KIRIN_REFERENCE_TEST_COMMIT_OBSERVER)
    std::function<void()> beforePublish;
   #endif
    void run() override
    { ::hypha::nameThisThread ("hypha-ref-targt");
        while (! threadShouldExit())
        {
            std::optional<Job> job;
           #if defined(KIRIN_REFERENCE_TEST_COMMIT_OBSERVER)
            std::function<void()> probe;
           #endif
            { const juce::ScopedLock guard (mutex); job.swap (pending); workerActive = job.has_value();
             #if defined(KIRIN_REFERENCE_TEST_COMMIT_OBSERVER)
              probe = beforePublish;
             #endif
            }
            if (! job) { wait (-1); continue; }
            constexpr auto fileChanged = "Song file changed. Target skipped. Drop the song again.";
            constexpr auto fileUnconfirmed = "Song file not confirmed. Target skipped. Check access, then drop it again.";
            const auto lost = [&] (const TargetFile& source) {
                return source.check() == TargetFile::Check::changed ? fileChanged : fileUnconfirmed; };
            const auto cancelled = [&] { return threadShouldExit() || generation.load() != job->generation; };
            std::vector<TargetMeasurement> results;
            auto issue = std::move (job->firstFailure);
            try
            {
                results.reserve (job->files.size());
                for (const auto& source : job->files)
                {
                    if (cancelled()) break;
                    if (! source.unchanged())
                    {
                        results.push_back ({ {}, source.readable ? lost (source) : "FILE UNREADABLE" });
                        continue;
                    }
                    auto result = measureTargetFile (source.file, cancelled, [&] (double progress) {
                        { const juce::ScopedLock guard (mutex);
                          if (! cancelled()) state.progress = (double (results.size()) + progress) / double (job->files.size()); }
                        KIRIN_REFERENCE_COMMIT_FOR_TEST();
                    });
                    if (! cancelled() && (! source.unchanged() || result.issue == "FILE CHANGED"))
                        result = { {}, lost (source) };
                    results.push_back (std::move (result));
                }
            }
            catch (...) { if (issue.isEmpty()) issue = "MEASUREMENT UNAVAILABLE"; }
           #if defined(KIRIN_REFERENCE_TEST_COMMIT_OBSERVER)
            if (probe) probe();
           #endif
            // An earlier song can change while later songs in the batch are measured.
            try
            {
                for (size_t i = 0; i < results.size() && ! cancelled(); ++i)
                {
                    auto& result = results[i];
                    if (result.target.valid() && ! job->files[i].unchanged()) result = { {}, lost (job->files[i]) };
                    if (issue.isEmpty()) issue = result.issue;
                }
            }
            catch (...) { results.clear(); if (issue.isEmpty()) issue = "MEASUREMENT UNAVAILABLE"; }
            bool changed = false;
            juce::StringArray addedIds;
            std::uint64_t epoch = 0;
            {
                const juce::ScopedLock guard (mutex);
                if (generation.load() == job->generation)
                {
                    // Only this job can add items in this generation; remove can only create room.
                    const auto publish = [&] (MeasuredTarget& target) {
                        addedIds.add (target.id);
                        state.collection.items.push_back (std::move (target));
                        changed = true;
                    };
                    if (job->capture) publish (*job->capture);
                    for (auto& result : results)
                        if (result.target.valid()) publish (result.target);
                    ++state.revision;
                    state.measuring = false; state.progress = 0.0; epoch = state.restoreEpoch;
                    resume();
                    // A drop or selection can clear visible notices during the next decode.
                    // Keep an unseen failure with the job until progress releases the row.
                    if (pending) pending->firstFailure = std::move (issue);
                    else if (issue.isNotEmpty()) setIssue (std::move (issue));
                    else if (state.issue.isNotEmpty()) setIssue (state.issue);
                }
                workerActive = false;
            }
            if (changed && targetsAdded) targetsAdded (addedIds, epoch);
            if (changed && stateChanged) stateChanged();
            { const juce::ScopedLock guard (mutex); if (! pending && ! workerActive) settled.signal(); }
            KIRIN_REFERENCE_COMMIT_FOR_TEST();
        }
    }
};
}
