#pragma once
// Included once inside ProductPair (ProductPair.h). Registry service, never the audio callback.
    bool service (bool exactPreRegistered) noexcept
    {
        if (stageOwnsPair()) return false;
        std::lock_guard<std::mutex> lock (ownerService);
        drainLate();
        if (retiring.load()) return true;
        if (! exactPreRegistered) { preGone = true; revoke (WaitCause::detached); }
        noteRustEnd();
        if (action->closed.load()) revoke (WaitCause::ownerClosed);
        else if (choiceReplaced()) revoke (WaitCause::hostChanged);
        else if (continuityBoundary && ! continuous (continuityBoundary)) revoke (WaitCause::continuity);
        else if (pressSequence && ! (witnesses.observed.empty() && witnesses.others.empty() && witnesses.late.empty())
                 && ! currentWitness (live_compare::callbackWallNanos()))
            revoke (WaitCause::witness);
        // PRE stopped inside its program, or the capture was lost: this take can never
        // be read. Say so now, not when takeOutputLimit has passed with POST muted.
        if (live() && sides[1].ownsPostOutput() && ! lifetime->reclaimed.load())
        {
            const auto lost = kirin_hypha_product_withdrawn (lifetime->owner.get());
            chainSounds.store (lost == 3); // read, but the chain has not fallen quiet
            if (lost == 1 || lost == 2)
                revoke (lost == 1 ? WaitCause::preWithheld
                        : kirin_hypha_signal_trial_missing_return (lifetime->owner.get()) ? WaitCause::signalNotReturned
                                                                                           : WaitCause::captureLost,
                        widestCallbackMs());
        }
        if (lifetime->detached.load())
        {
            applyNativeStopOnce();
            // A gone or suspended PRE returns no stopped receipt, and without it POST
            // can never release. Serialize against its callback; a revoked PRE is silent.
            bool free = false;
            const auto now = live_compare::callbackWallNanos(), last = ticks[0].load();
            // POST is gone and PRE's own receipt has not come within a second.
            const auto goneAt = postGoneAt.load();
            const bool postWaited = postGone && goneAt && now >= goneAt && now - goneAt >= 1000000000;
            const bool preAway = preGone || postWaited || (now > last && now - last >= 1000000000);
            if (preAway && ! forcedPreStop && entered[0].compare_exchange_strong (free, true))
            {
                kirin_hypha_signal_pre_rt_invalidate (kirin_hypha_signal_trial_pre (lifetime->owner.get()));
                forcedPreStop = true; // old PRE revoked and its serial callback exclusively fenced
                entered[0].store (false);
                // Reclaim the exact PRE stop receipt before the next POST
                // callback or a registry decision. No new capture is granted.
                sides[1].serviceOwner();
            }
            // Whichever of the two came first, the mute this run left behind learns that
            // its PRE is silent for good, also when POST itself is already gone.
            const bool preSilent = forcedPreStop || kirin_hypha_signal_trial_pre_stopped (lifetime->owner.get()) != 0;
            if (preSilent) (void) kirin_hypha_post_hold_prove_pre_gone (prepared.pair.run);
            // A PRE-only detach does not retire a muted POST lease. Keep
            // the exact revoked owner reachable for proof, playback and press.
            // A callback that began before the withdrawal is over, or it is seen in one of the two.
            const bool postStillFenced = entered[1].load() || sides[1].ownsPostOutput();
            // On project-close, both detach orders can occur. A disappeared POST
            // keeps this registry slot only until PRE's silence is recorded: at
            // most one second, and then the one PRE block that may be running.
            const bool goneDone = postGone && (preSilent || ! postStillFenced);
            // POST is suspended and never muted for this run, or not any more. After the
            // withdrawal no callback mutes for it, so it needs no place and no return of its port.
            const auto heard = ticks[1].load();
            const bool postIdle = preSilent && ! postStillFenced && now > heard && now - heard >= 1000000000;
            if (! lifetime->publishedTogether.load() || goneDone || postIdle
                || (! postStillFenced && ! pressSequence))
                retiring.store (true);
        }
        if (! retiring.load())
        {
            if (lifetime->reclaimed.load() && ! sides[1].ownsPostOutput()) retiring.store (true);
        }
        return retiring.load();
    }
