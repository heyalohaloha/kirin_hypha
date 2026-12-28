#pragma once
// Included once inside ProductPair (ProductPair.h). Registry control path only.
    bool control (Word token, std::uint32_t command, Word generation, Word seq, Status& out) noexcept
    {
        // Only the registry asks for a stage, on this same thread: it cannot begin below.
        if (stageOwnsPair())
        {
            // A revoked one answers like any retiring pair, so POST lets go of its lease.
            if (! owns (token) || command != inspect || ! live()) return false;
            out = {}; out.generation = actionId(); out.available = lifetime->publishedTogether.load();
            out.started = true;
            out.owns = sides[1].ownsPostOutput(); out.tail = sides[1].waitingForRelease();
            return true;
        }
        std::lock_guard<std::mutex> lock (ownerService);
        drainLate();
        if (retiring.load() || ! owns (token)) return false;
        out = {};
        if (token == postToken && command == inspect && clock)
        {
            const auto& pair = prepared.pair;
            admission_diag::observeStoppedClock (pair.run, pair.take, pair.pre.host.clockSource,
                                                 pair.post.host.clockSource, clock->observedWorkers(),
                                                 clock->crossedWorkerBlocks());
        }
        out.generation = actionId();
        out.available = lifetime->publishedTogether.load();
        out.revoked = lifetime->detached.load() || action->closed.load();
        if (! kirin_hypha_product_stage (lifetime->owner.get(), &out.stage, &out.level)) return false;
        out.owns = sides[1].ownsPostOutput();
        out.tail = sides[1].waitingForRelease();
        out.started = pressSequence != 0;
        if (token == postToken)
        {
            const auto now = live_compare::callbackWallNanos();
            settleLate();
            const auto latest = bank.current (witnesses, now);
            const bool correct = latest == requiredObservation();
            if (! pressSequence)
                out.witnessTrip = correct ? previousTrip : latest;
            if (terminalTrip() != WitnessObservation::unobserved) out.witnessTrip = terminalTrip();
            if (! live() || ! freshCallbacks (now) || ! correct
                || pressSequence || ! sides[1].controlReady())
            {
                if (readySince && live() && ! pressSequence)
                    wait_cause::registryLatch.note (! freshCallbacks (now) ? WaitCause::callbackGap
                        : ! correct ? WaitCause::witness : WaitCause::preNotReady, oldestCallbackMs (now));
                readySince = 0;
                // Only a never-started, unqualified offer may restart
                // its observation timer after a break.
                if (! pressSequence && ! continuityBoundary) witnesses.epochs = {};
            }
            else
            {
                if (! readySince || readinessRestarts (now, readyLast))
                {
                    // Never short-circuit stop or tail release on a sampling race.
                    if (readySince) wait_cause::registryLatch.note (WaitCause::serviceGap, wait_cause::ageMs (now, readyLast));
                    readySince = bank.pin (witnesses) ? now : 0;
                }
                // A command may not bootstrap its own observation. The UI
                // also checks continuous visibility for this generation.
                out.ready = readySince && (command == inspect || now - readySince >= 1000000000);
                readyLast = now;
            }
        }
        if (token == preToken)
        {
            const auto now = live_compare::callbackWallNanos();
            const auto reading = sides[0].preReadout (now);
            if (reading.generation) { out.peak = reading.peak; out.reportStamp = now; }
        }
        if (command == inspect) return true;
        if (! generation || generation != out.generation) return false;
        using Action = signal_measure::NativeCallback::UserAction;
        if (command == stop) { userStopLocked(); return true; }
        if (token != postToken) return false;
        if (command == releaseTail) return sides[1].userAction (Action::releaseQuietTail, 0);
        if (command != press || ! seq) return false;
        if (! out.ready) { wait_cause::registryLatch.note (WaitCause::pressRefused); return false; }
        if (! bank.pin (witnesses) || ! currentWitness (live_compare::callbackWallNanos()))
        {
            // A positive between the readiness read and pin also changes
            // the epoch. A failed pin must not hide that cause.
            if (witnesses.relative && bank.current (witnesses, live_compare::callbackWallNanos())
                                      == WitnessObservation::heard)
                trip = WitnessObservation::heard;
            if (trip == WitnessObservation::unobserved) trip = WitnessObservation::invalid;
            revoke (WaitCause::witness);
            return false;
        }
        if (continuityBoundary && ! continuous (continuityBoundary)) { revoke (WaitCause::continuity); return false; }
        armWitness(); // before the start: the PRE may sound in its very next block
        if (! sides[1].userAction (Action::start, seq)) { revoke (WaitCause::pressRefused); return false; }
        pressSequence = seq;
        return true;
    }
    bool readCurrentPostItem (const EndpointLease& lease, CurrentPostItem& out)
    {
        if (stageOwnsPair()) return false; // the reader has the Rust owner; ask again next tick
        std::lock_guard<std::mutex> lock (ownerService);
        if (lease.serial != postToken || ! matches (lease) || retiring.load() || lifetime->reclaimed.load()
            || ! ownerCurrent (live_compare::callbackWallNanos()) || ! timing.hasCurrentPreWrite())
            return false;
        ProductCurrentItemV1 item;
        if (! kirin_hypha_product_current_item (lifetime->owner.get(), &item)) return false;
        const auto& exact = prepared.pair;
        if (! live() || retiring.load() || item.pair != exact.generation || item.plan != exact.plan
            || item.nativeRun != exact.run || item.take != exact.take
            || item.preparation != prepared.preparation || item.clock != exact.clock)
            return false;
        out = { prepared, item };
        return true;
    }
