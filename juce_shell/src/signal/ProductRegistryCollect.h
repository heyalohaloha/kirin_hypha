#pragma once
// Included inside the registry. Large operations run on the pair reader.
    bool reservedStageSlot (std::uint32_t index) const noexcept
    {
        for (const auto& s : slots) if (const auto* p = s.control(); p && p->stageReserved (index)) return true;
        return false;
    }
    void releaseCancelledStageAssignments()
    {
        for (auto& s : slots)
            if (auto* pair = s.control(); pair && pair->stagePending() && !pair->live())
            {
                const auto run=pair->prepared.pair.run;
                for(auto& member:members) if(member.second.assignment==run)
                { member.second.assignment=0; member.second.boundaryWaiting=0; }
                owner.advance(run,0,live_compare::callbackWallNanos());
            }
    }
    // Both ports are gone: nothing will read this result, and maybe nothing will call
    // the registry again. Let the reader stop by itself now.
    void retireOrphanedStages() noexcept
    {
        for (auto& s : slots)
            if (auto* p = s.control(); p && p->abandonedStage()
                && ! members.count (p->preToken) && ! members.count (p->postToken))
            { p->beginRetirement(); s.retire (false); }
    }
    void collectRetired()
    {
        expireOwner (live_compare::callbackWallNanos());
        releaseCancelledStageAssignments();
        for (auto& s : slots)
        {
            auto* pair = s.control();
            if (pair && pair->stagePending() && !pair->stageReady()) continue;
            if (pair && (pair->stageReady() || pair->service(members.count(pair->preToken) != 0)))
            {
                // A retired owner is already mute-released. Hold that owner
                // until POST has consumed the previous point: bounded storage,
                // no overlapping transitions, and no dropping earlier points.
                const auto receiver = members.find (pair->postToken);
                if (pair->live() && receiver != members.end() && receiver->second.recent.receipt) continue;
                const auto source = members.find (pair->preToken);
                if (pair->live() && source != members.end() && receiver != members.end())
                {
                    const auto run = pair->prepared.pair.run;
                    const bool ready = successorEvidenceReady (live_compare::callbackWallNanos(), source->second.hostEvidenceAt, receiver->second.hostEvidenceAt);
                    source->second.boundaryWaiting = receiver->second.boundaryWaiting = ready ? 0 : run;
                    if (! ready) continue;
                }
                Word nextRun {};
                std::unique_ptr<ProductPair::StageResult> stageResult;
                bool stageTaken = false;
                if (pair->stageReady())
                {
                    // The reader may have taken the result back for late evidence since the check.
#if defined (KIRIN_HYPHA_TEST_WALL_CLOCK)
                    const bool reclaimed = stageReclaimAfterReadyForTest.exchange (false);
                    if (reclaimed)
                    {
                        stageReclaimForTest.store (true);
                        while (! stageReclaimedForTest.load()) std::this_thread::yield();
                    }
#endif
                    const auto* w = pair->stageWork();
#if defined (KIRIN_HYPHA_TEST_WALL_CLOCK)
                    if (reclaimed) stageReclaimForTest.store (false);
#endif
                    if (!w) continue;
                    if (!pair->live() || source == members.end() || receiver == members.end()
                        || w->run != pair->prepared.pair.run || w->take != pair->prepared.pair.take
                        || w->generation != pair->prepared.pair.generation || w->epoch != pair->prepared.preparation
                        || source->second.assignment != w->run || receiver->second.assignment != w->run
                        || w->slot >= slots.size() || slots[w->slot].hasStorage())
                    { pair->revoke (WaitCause::continuity); pair->discardStage(); continue; }
                    if (!pair->stageCanPublish()) { pair->discardStage(); continue; }
                    const auto work = *w;
                    if (!pair->stageTake (work, stageResult)) continue;
                    stageTaken = true;
                    // The reader could not finish it (an exception). End with a reason.
                    if (!stageResult) pair->revoke (WaitCause::nextStage);
                    if (stageResult && stageResult->successor)
                    {
                        if (slots[work.slot].publish (std::move (stageResult->successor))) nextRun = work.nextRun;
                    }
                }
                else if (pair->live() && source != members.end() && receiver != members.end())
                {
                    for (std::uint32_t i = 0; i < slots.size(); ++i)
                    {
                        if (slots[i].hasStorage() || reservedStageSlot (i)) continue;
                        const auto run = fresh(), take = fresh();
                        pair->stageRequest (run, take, i);
                        break;
                    }
                    continue; // without a place it stays, and asks again: it has not ended
                }
                if (receiver != members.end() && receiver->second.assignment == pair->prepared.pair.run)
                    receiver->second.previousTrip = pair->terminalTrip();
                if (pair->live())
                {
                    const auto post = members.find (pair->postToken);
                    NativeResult result = stageResult ? stageResult->result : NativeResult {};
                    if (post != members.end() && post->second.assignment == pair->prepared.pair.run
                        && stageResult && stageResult->hasResult && result.run == post->second.assignment
                        && result.receipt == pair->prepared.pair.take && result.plan == pair->prepared.pair.plan
                        && result.generation == pair->prepared.pair.generation && pair->live())
                    {
                        auto& member = post->second;
                        member.recent = result;
                        member.recentFile = std::move (stageResult->file);
                        member.recentSignal = std::move (stageResult->signal); member.recentDense=std::move(stageResult->dense);
                        member.recentAdded = std::move (stageResult->added);
                        // A terminal AUTO report can only cross the handoff
                        // after the last safety stage and an uninterrupted
                        // verified route. A missing observation (CPU timing,
                        // independent control, etc.) is NOT a failed stage.
                        // Reject inconsistent counts; never grant a second
                        // explicit start or resurrect a closed action here.
                        const bool finishedAuto = member.lastRequest.automatic && result.session
                            && result.finished == 1 && result.total && result.total <= 16384u
                            && result.measured && result.measured <= result.total
                            && result.missing == result.total - result.measured;
                        // A SIGNAL record only exists for Schedule::Finished
                        // with this owner, recipe, route and exact last receipt.
                        // Never infer a pass from a missing/partial reading
                        // just because the three captures were delivered.
                        const auto k = result.kind;
                        const bool confirmed = (k == 3 && result.count == 1)
                            || (result.count == 3
                                && (k == 1 || k == 2 || k == 4 || k == 5 || k == 6 || k == 7
                                    || k == 9 || k == 11 || (k == 15 && result.qualifier)
                                    || k == 27 || k == 40 || k == 41 || k == 42));
                        const bool finishedSignal = ! member.lastRequest.automatic && ! result.session
                            && confirmed && result.count == member.lastRequest.program.repeats;
                        if (! nextRun && (finishedAuto || finishedSignal)
                            && pair->verifiedThrough() && pair->live() && ! stoppedProof (pair->actionId()))
                            member.passed = { pair->preToken, result.generation, result.plan,
                                              pair->verifiedThrough(), pair->actionId(), pair->proofEpochs() };
                    }
                }
                for (auto& member : members)
                    if (member.second.assignment == pair->prepared.pair.run)
                    { member.second.assignment = nextRun; member.second.boundaryWaiting = 0; }
                owner.advance (pair->prepared.pair.run, nextRun, live_compare::callbackWallNanos());
                if (stageTaken) pair->stageFinish (std::move(stageResult));
                pair->beginRetirement(); s.retire (false);
            }
        }
    }
