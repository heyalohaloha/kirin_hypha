#pragma once
#include "LeakWitness.h"
#include "ProductEvidenceGrace.h"

namespace hypha::signal_product
{
// A live POST can warn about a leak before its device buffer or host
// name is confirmed. It cannot issue a run or prove a quiet master.
inline bool monitorOnly (const EndpointIdentity& id) noexcept
{
    const auto& h = id.host;
    return id.post == 1 && ! h.buffer && ! id.route && ! id.topology
        && h.prepare && h.clockEpoch && h.wrapper >= 1 && h.wrapper <= 3
        && h.frames && h.frames <= 4096 && h.rate >= 8000 && h.rate <= 384000
        && (h.channels == 1 || h.channels == 2) && (h.precision == 32 || h.precision == 64);
}

// Serialized by ProductSignalRegistry::mutex. Passive offers may coexist.
// Only the current run can transfer a reservation to its successor.
class StoppedOwner
{
    Word current {}, last {};
public:
    bool blocks (Word run) const noexcept { return current && current != run; }
    bool holds (Word run) const noexcept { return run && current == run; }
    template<class Start>
    bool press (Word run, Word now, Start start)
    {
        if (!run || !now || blocks (run) || !start()) return false;
        current = run;
        last = now;
        return true;
    }
    void advance (Word run, Word next, Word now) noexcept
    {
        if (run && current == run) { current = next; last = now; }
    }
    template<class Revoke>
    void expire (Word now, Revoke revoke)
    {
        // The thread that calls this is the one that renews it: a stalled DAW window
        // comes back here first, with its own reservation looking old.
        if (current && (now < last || evidenceExpired (now, last, inFlightGraceNs)))
        {
            revoke (current);
            current = 0;
        }
    }
};

inline void addStoppedObserver (WitnessBank::Group& group, const EndpointIdentity& pre,
    const EndpointIdentity& post, Word measuring, const EndpointIdentity& witness, WitnessBank::Key key,
    Word source = 0)
{
    if (key.second == measuring || key.second == source || witness.process != pre.process) return;
    // Hyphas saved with this pair must stay observable to the end. A session can
    // hold many other POSTs, idle or with their own sound: they only report a leak.
    if (std::strcmp (witness.project, pre.project) && std::strcmp (witness.project, post.project))
    {
        if (! witness.post) return;
        group.others.push_back (key);
        if (! (witness.route == 2 && pre.route == 1 && post.route == 1 && witness.topology
               && witness.topology == pre.topology && witness.topology == post.topology)) return;
        group.others.pop_back(); // the proven downstream master is a required observer
    }
    group.observed.push_back (key);
    // Every positive counts. A quiet observation can prove the downstream
    // route only with independent topology and matching clock/format.
    if (witness.post && witness.route == 2 && pre.route == 1 && post.route == 1 && witness.topology
        && witness.topology == pre.topology && witness.topology == post.topology
        && sameHost (pre.host, witness.host))
        group.master = true;
}

// A new endpoint that changes what this pair must see: a POST saved with it or its
// downstream master. Any other new one is added to the watch without stopping the run.
inline bool requiresRequalification (const EndpointIdentity& pre, const EndpointIdentity& post,
    const EndpointIdentity& fresh) noexcept
{
    if (! fresh.post) return false;
    if (! std::strcmp (fresh.project, pre.project) || ! std::strcmp (fresh.project, post.project)) return true;
    return fresh.route == 2 && pre.route == 1 && post.route == 1 && fresh.topology
        && fresh.topology == pre.topology && fresh.topology == post.topology;
}
}
