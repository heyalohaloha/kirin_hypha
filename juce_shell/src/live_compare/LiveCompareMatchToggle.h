// Included once by PluginProcessorLiveCompare.cpp.
// MATCH on/off (INV-LC13, 2026-11-12). Message thread. Off returns PRE to its own level (50 ms ramp
// while PRE sounds) and POST to the level it had when this LISTEN began, rising as END and RETURN do;
// AUTO rests and BLIND does not count the MATCH. On restores what was on: the same gains, ceiling, TP
// LIMIT and approval, lowering POST again over 50 ms when MATCH lowered it. PRE may have changed while
// MATCH was off, so a kept boost is checked against PRE's true peak now (the latest window, as MATCH and
// AUTO measure it) and capped at the approved ceiling; the result says how much was left out. Without
// AUTO (following) a capped boost reads TP LIMIT. On is current for this playback, so AUTO resumes.
// A new MATCH, END, a new LISTEN, a restore and a pair change forget it.
hypha::live_compare::MatchToggle KirinHyphaProcessorBase::setLiveCompareMatchOn (bool on, bool following)
{
    using namespace hypha::live_compare;
    if (role != Role::Post || ! liveCompare.sessionActive.load (std::memory_order_acquire)
        || ! liveCompare.authority.permitted() || liveCompare.completion.pending()
        || liveCompare.blind.command().active() || liveCompare.blindStage != BlindStage::idle
        || on != liveCompare.matchOff.load (std::memory_order_acquire))
        return {};
    auto mapping = liveCompare.ring.borrowControl();
    if (mapping == nullptr || mapping->ring() == nullptr
        || mapping->ring()->header.ownerClosed.load (std::memory_order_acquire) != 0)
        return {};
    const auto session = liveCompare.sessionGeneration.load (std::memory_order_acquire);
    const auto playback = liveCompare.playbackRun.load (std::memory_order_acquire);
    const auto compensation = liveCompare.compensationState.load (std::memory_order_acquire);
    if (on && (compensation & 1u) != 0) return {};
    const auto identity = gainIdentity (*mapping->ring(), liveCompare.authority.ticket());
    mapping.reset(); // the identity is a value; do not hold a borrow across measureLiveCompare().
    const auto gains = readGainSnapshot (liveCompare);
    if (! gains.coherent) return {};
    auto& memory = liveCompare.matchMemory;
    const auto decibels = [] (float linear) { return 20.0 * std::log10 (static_cast<double> (linear)); };
    MatchToggle result;
    if (on)
    {
        if (! memory.identity.same (identity)) return {};
        const auto now = measureLiveCompare(); // before the lease: it reads only the history
        const double kept = decibels (memory.pre);
        if (! canRestoreListenGain (kept, now.ok(), now.prePeakDbtp))
        {
            result.needsFreshPeak = true;
            return result; // no gain mutation; keep MATCH off, let the user retry
        }
        result.peakDbtp = now.ok() && std::isfinite (now.prePeakDbtp)
            ? std::max (memory.peakDbtp, now.prePeakDbtp) : memory.peakDbtp;
        result.gainDb = ceilingCappedGainDb (kept, decibels (memory.ceiling), result.peakDbtp);
        result.shortDb = kept - result.gainDb;
    }
    if (! on && (! gains.retained || ! gains.identity.same (identity))) return {};
    const auto stillSelected = [&] {
        const auto current = liveCompare.ring.borrowControl();
        return current && current->ring() && current->ring()->header.ownerClosed.load (std::memory_order_acquire) == 0
            && liveCompare.authority.permitted() && liveCompare.sessionActive.load (std::memory_order_acquire)
            && ! liveCompare.completion.pending() && ! liveCompare.blind.command().active()
            && session == liveCompare.sessionGeneration.load (std::memory_order_acquire)
            && playback == liveCompare.playbackRun.load (std::memory_order_acquire)
            && (! on || (compensation == liveCompare.compensationState.load (std::memory_order_acquire)
                         && ! formatChangeHeld.load (std::memory_order_acquire)))
            && on == liveCompare.matchOff.load (std::memory_order_acquire)
            && identity.same (gainIdentity (*current->ring(), liveCompare.authority.ticket()));
    };
    const std::lock_guard<std::recursive_mutex> commitLock (liveCompare.matchCommitLock);
    if (! stillSelected()) return {};
    GainUpdate update (liveCompare.gainRevision, gains.revision);
    if (! update || ! stillSelected())
        return {}; // never apply an earlier peak/approval to a new output owner
    result.turned = true;
    if (! on)
    {
        memory = { gains.pre, gains.post, gains.ceiling, gains.limited, liveCompare.matchPeakDbtp, identity };
        liveCompare.matched.store (false, std::memory_order_release);
        liveCompare.matchRetained.store (false, std::memory_order_release);
        liveCompare.matchLimited.store (false, std::memory_order_release);
        liveCompare.gain.store (1.0f, std::memory_order_release);
        liveCompare.postTarget.store (std::max (gains.post, liveCompare.listenBasePost), std::memory_order_release);
        liveCompare.matchOff.store (true, std::memory_order_release);
        return result;
    }
    memory.peakDbtp = result.peakDbtp;
    liveCompare.matchPeakDbtp = result.peakDbtp;
    liveCompare.gainApproval.bind (identity);
    liveCompare.ceilingLinear.store (memory.ceiling, std::memory_order_release);
    liveCompare.gain.store (result.shortDb > 0.0 ? static_cast<float> (std::pow (10.0, result.gainDb / 20.0)) : memory.pre,
                            std::memory_order_release);
    liveCompare.postTarget.store (std::min (memory.post, gains.post), std::memory_order_release);
    liveCompare.matchRun.store (playback, std::memory_order_release);
    liveCompare.matchGeneration.store (session, std::memory_order_release);
    liveCompare.matchLimited.store (memory.limited || (! following && result.shortDb > 0.0), std::memory_order_release);
    liveCompare.matched.store (true, std::memory_order_release);
    liveCompare.matchRetained.store (true, std::memory_order_release);
    liveCompare.matchOff.store (false, std::memory_order_release);
    return result;
}
