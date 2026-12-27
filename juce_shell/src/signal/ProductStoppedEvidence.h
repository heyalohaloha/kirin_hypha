#pragma once
#if defined (KIRIN_HYPHA_STOPPED_EVIDENCE)
#include "ProductRenderClock.h"
#include "HyphaBuildIdentity.h"
#include "../AtomicFile.h"
#include "../HyphaJsonText.h"
#include <array>
#include <atomic>

namespace hypha::signal_product::stopped_evidence
{
struct Record
{
    PreparedRun prepared {};
    RelativeQualificationSnapshot snapshot {};
    bool retired {}, observed {};
};
// Only the retired ProductPair's serialized control destruction writes.
// A separate existing message-thread diagnostic service consumes. No RT call.
struct Queue
{
    std::array<Record,64> rows {};
    std::atomic<std::uint32_t> write {}, read {};
    std::atomic<bool> overflow {};
    std::atomic_flag draining = ATOMIC_FLAG_INIT;
};
inline Queue& queue() { static Queue value; return value; }

inline void enqueue (const PreparedRun& p, const RelativeQualificationSnapshot& snapshot,
                     bool retired, bool observed) noexcept
{
    auto& q = queue();
    const auto end = q.write.load (std::memory_order_relaxed);
    if (end - q.read.load (std::memory_order_acquire) >= q.rows.size())
    {
        q.overflow.store (true);
        return;
    }
    q.rows[end % q.rows.size()] = { p, snapshot, retired, observed };
    q.write.store (end + 1, std::memory_order_release);
}
inline juce::var observedRecord (const Record& r, bool overflow)
{
    auto* root = new juce::DynamicObject();
    juce::var result (root);
    root->setProperty ("qualification_trace_version", 2);
    root->setProperty ("route", "stopped_pair_relative");
    root->setProperty ("commit", HYPHA_SOURCE_COMMIT);
    root->setProperty ("source", HYPHA_SOURCE_STATE);
    const auto& p = r.prepared.pair;
    root->setProperty ("process", juce::int64 (p.post.process));
    root->setProperty ("pre_process", juce::int64 (p.pre.process));
    root->setProperty ("post_process", juce::int64 (p.post.process));
    root->setProperty ("run", juce::String (juce::uint64 (p.run)));
    root->setProperty ("take", juce::String (juce::uint64 (p.take)));
    root->setProperty ("plan", juce::String (juce::uint64 (p.plan)));
    root->setProperty ("pair_generation", juce::String (juce::uint64 (p.generation)));
    root->setProperty ("clock_id", juce::String (juce::uint64 (p.clock)));
    root->setProperty ("preparation", juce::String (juce::uint64 (r.prepared.preparation)));
    auto host = [] (const HostEvidence& h)
    {
        auto* d = new juce::DynamicObject();
        d->setProperty ("executable", juce::String::fromUTF8 (h.executable));
        d->setProperty ("host_version", juce::String::fromUTF8 (h.version));
        d->setProperty ("os_build", juce::String::fromUTF8 (h.os));
        d->setProperty ("architecture", juce::String::fromUTF8 (h.arch));
        d->setProperty ("wrapper", int (h.wrapper));
        d->setProperty ("rate_hz", int (h.rate));
        d->setProperty ("frames", int (h.frames));
        d->setProperty ("channels", int (h.channels));
        d->setProperty ("precision", int (h.precision));
        d->setProperty ("buffer_frames", int (h.buffer));
        d->setProperty ("clock_source", int (h.clockSource));
        d->setProperty ("prepare", juce::String (juce::uint64 (h.prepare)));
        d->setProperty ("clock_epoch", juce::String (juce::uint64 (h.clockEpoch)));
        return juce::var (d);
    };
    root->setProperty ("pre", host (p.pre.host));
    root->setProperty ("post", host (p.post.host));
    root->setProperty ("pin", host (p.post.host));
    const auto& s = r.snapshot;
    auto* d = new juce::DynamicObject();
    d->setProperty ("retired", r.retired);
    d->setProperty ("observed", r.observed);
    d->setProperty ("queue_overflow", overflow);
    if (r.observed)
    {
        d->setProperty ("opened", juce::String (juce::uint64 (s.opened)));
        d->setProperty ("closed", juce::String (juce::uint64 (s.closed)));
        d->setProperty ("pre_elapsed_ns", juce::String (juce::uint64 (s.preElapsed)));
        d->setProperty ("post_elapsed_ns", juce::String (juce::uint64 (s.postElapsed)));
        d->setProperty ("stopped_position", juce::int64 (s.position));
        d->setProperty ("worker_tag", juce::String (juce::uint64 (s.workerTag)));
        d->setProperty ("continuous", s.continuous);
        d->setProperty ("eligible", s.eligible);
        d->setProperty ("same_worker", s.sameWorker);
        d->setProperty ("same_processing", s.sameProcessing);
    }
    root->setProperty ("relative_observation", juce::var (d));
    // A route is not a DAW qualification; an independent reader checks it.
    root->setProperty ("status", r.observed && ! overflow ? "observation saved" : "incomplete");
    return result;
}
inline void flush() noexcept
{
    auto& q = queue();
    if (q.draining.test_and_set()) return;
    struct Leave { Queue& q; ~Leave() { q.draining.clear(); } } leave {q};
    try
    {
        const auto folder = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
            .getChildFile ("Kirin Hypha Stopped Evidence");
        // At most a few files per existing non-RT diagnostic service.
        for (unsigned i=0; i<8; ++i)
        {
            const auto begin = q.read.load (std::memory_order_relaxed);
            if (begin == q.write.load (std::memory_order_acquire)) break;
            const auto trial = folder.getChildFile (juce::Uuid().toString());
            const auto file = trial.getChildFile ("evidence.json");
            if (! storage::write_guard::permitMutation (file) || trial.exists()) break;
            if (! folder.createDirectory().wasOk() || ! trial.createDirectory().wasOk()) break;
            const auto json = hypha::json_text::toString (observedRecord (q.rows[begin % q.rows.size()], q.overflow.load()));
            if (! storage::writeText (file, json, false, false, "\n"))
            {
                (void) trial.deleteFile(); // only the just-created empty directory
                break;
            }
            q.read.store (begin + 1, std::memory_order_release);
        }
    }
    catch (...) {} // Diagnostic I/O failure cannot affect sound/admission.
}
}
#endif
