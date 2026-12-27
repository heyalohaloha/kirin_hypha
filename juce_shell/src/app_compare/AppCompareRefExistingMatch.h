// Included inside RefOutput. Display and current-stream measurement only.
    // Display only. Read both accepted windows from one tick; a complete
    // window on either side is not a published gain or an observed output.
    struct Progress { std::uint8_t percent, dawTicks, appTicks; };
    // Display only. Return the initial pair from the same verified publication.
    struct InitialMatchDisplay
    {
        float shortfallDb = 0.f, baseGainDb = 0.f;
        bool known = false;
        float originalDawLufs = 0.f, originalAppLufs = 0.f;
        unsigned acceptedTicksPerSource = 0; // local, not a synchronized-song claim
    };
    // One non-RT producer publishes the matching worker's epoch-validated plan.
    // Render may only reduce this measured base; never substitute an unverified plan.
    // press: the rematch it was measured for. A press that was cancelled meanwhile publishes nothing.
    bool publishMatch (const MatchPlan& plan, unsigned press = 0) noexcept
    {
        const auto matchEpoch = epoch.load (std::memory_order_acquire);
        if (press != 0 && (! admissiblePlan (plan, matchEpoch) || ! existingMatch.finish (matchEpoch, press))) return false;
        matchFactRevision.fetch_add (1); // the sole match worker brackets one publication
        storePlan (plan, matchEpoch, true);
        matchFactRevision.fetch_add (1);
        return true;
    }
    // The same worker, while the match stands and no press is open: what both sides have played since then says
    // the level better than the first ten seconds did. Not a new match: nobody pressed, and the page keeps its state.
    // mayRaise: both sides were heard just now. Without that the App is only turned down.
    bool followMatch (const MatchPlan& plan, bool mayRaise) noexcept
    {
        const auto matchEpoch = epoch.load (std::memory_order_acquire);
        const auto turn = existingMatch.view (matchEpoch);
        if (turn.waiting() || turn.measuring() || mustRestartMatch() || ! productFrameAccepted (matchEpoch)
            || gain.load (std::memory_order_acquire) <= 0.f || ! admissiblePlan (plan, matchEpoch)
            || (! mayRaise && plan.targetDb >= standingDb)
            || (std::abs (plan.targetDb - standingDb) < matchToleranceLu
                && std::abs (plan.referenceLufs - standingReference) < matchToleranceLu)) return false;
        storePlan (plan, matchEpoch, false);
        return true;
    }
    // Even and moved since a control-thread mark: a match somebody asked for was published after that mark.
    std::uint64_t matchFactsRevision() const noexcept { return matchFactRevision.load (std::memory_order_acquire); }
    InitialMatchDisplay initialMatchDisplay (std::uint64_t candidate) const noexcept
    {
        // The worker replaces the numbers while the App plays; a reader in between looks again.
        for (int turn = 0; turn < 8; ++turn)
            if (const auto gate = factGate.load(); (gate & 1u) == 0)
                if (const auto seen = readMatchDisplay (candidate); factGate.load() == gate) return seen;
        return {};
    }
private:
    Progress windowsCollected() const noexcept
    {
        const auto pair = progress.load (std::memory_order_acquire);
        const auto dawTicks = pair & 0xffu, appTicks = (pair >> 8) & 0xffu;
        const auto percent = std::min (99u, (dawTicks + appTicks) / 2 * 100u / matchWindowTicks);
        return { static_cast<std::uint8_t> (percent), static_cast<std::uint8_t> (dawTicks), static_cast<std::uint8_t> (appTicks) };
    }
    // measured: the ten seconds of each side that the page calls the match, with the gain and the shortfall it gave
    // them. What follows changes what plays, never those four numbers: they say what the match was.
    void storePlan (const MatchPlan& plan, std::uint64_t matchEpoch, bool measured) noexcept
    {
        const auto scalar = admissiblePlan (plan, matchEpoch)
            ? static_cast<float> (std::pow (10.0, plan.targetDb * 0.05)) : -1.0f;
        const auto energy = scalar < 0 ? 0.f : static_cast<float> (std::pow (10.0, (plan.referenceLufs + 0.691) / 10));
        factGate.fetch_add (1);
        if (scalar < 0.f) matchDisplayEpoch.store (0, std::memory_order_release);
        if (measured || scalar < 0.f)
        {
            matchedReferenceLufs.store (scalar > 0.f ? static_cast<float> (plan.reference.lufs) : 0.f);
            matchedSourceLufs.store (scalar > 0.f ? static_cast<float> (plan.source.lufs) : 0.f);
            matchedGainDb.store (scalar > 0.f ? static_cast<float> (plan.targetDb) : 0.f);
            matchDeficit.store (scalar > 0.f ? static_cast<float> (plan.shortfallDb()) : 0.f, std::memory_order_release);
        }
        matchedEnergy.store (energy, std::memory_order_relaxed);
        capped.store (plan.status == MatchStatus::insufficientHeadroom, std::memory_order_relaxed);
        standingDb = plan.targetDb;
        standingReference = plan.referenceLufs;
        gain.store (scalar, std::memory_order_release);
        if (scalar > 0.f) matchDisplayEpoch.store (matchEpoch, std::memory_order_release);
        factGate.fetch_add (1);
    }
    InitialMatchDisplay readMatchDisplay (std::uint64_t candidate) const noexcept
    {
        if (! candidate || matchDisplayEpoch.load (std::memory_order_acquire) != candidate) return {};
        const auto revision = selectionRevision.load (std::memory_order_acquire);
        const auto reference = matchedReferenceLufs.load();
        const auto source = matchedSourceLufs.load();
        const auto deficit = matchDeficit.load (std::memory_order_acquire);
        const auto baseGainDb = matchedGainDb.load();
        const auto scalar = gain.load (std::memory_order_acquire);
        if (! armed() || mustRestartMatch() || nextArmOnly.load (std::memory_order_acquire) || scalar <= 0.f
            || selectionRevision.load (std::memory_order_acquire) != revision
            || matchDisplayEpoch.load (std::memory_order_acquire) != candidate) return {};
        return { deficit, baseGainDb, true, reference, source, matchWindowTicks };
    }
public:
    float matchShortfallDb (std::uint64_t candidate) const noexcept
    {
        return initialMatchDisplay (candidate).shortfallDb;
    }
    struct LossDisplay { float peakShortfallDb = 0.f; bool peakLossValid = false; AppLimitReason reason = AppLimitReason::none; };
    float peakShortfallDb (std::uint64_t candidate) const noexcept { return lossDisplay (candidate).peakShortfallDb; }
    LossDisplay lossDisplay (std::uint64_t candidate) const noexcept
    {
        const auto revision = selectionRevision.load (std::memory_order_acquire);
        if (! candidate || matchDisplayEpoch.load (std::memory_order_acquire) != candidate
            || observedOutputEpoch() != candidate || ! appSignal()) return {};
        const auto facts = AppLossFacts::unpack (peakFacts.load (std::memory_order_relaxed));
        if (selectionRevision.load (std::memory_order_acquire) != revision || observedOutputEpoch() != candidate) return {};
        return { facts.power > 0.f && facts.power < 1.f ? -10.f * std::log10 (facts.power) : 0.f,
                 facts.valid, facts.reason };
    }
    bool requestExistingMatch (std::uint64_t candidate, std::uint64_t nowNs) noexcept
    {
        const auto revision = selectionRevision.load (std::memory_order_acquire);
        return productFrameAccepted (candidate) && ! pendingTrackReturn() && ! matchViewHidden()
            && ! nextArmOnly.load (std::memory_order_acquire) && matchPercent() == 100
            && appSignal() && recentMatchInput.fresh (revision, nowNs) // one quiet DAW block does not refuse it
            && selectionRevision.load (std::memory_order_acquire) == revision
            && keepsPairs.load (std::memory_order_acquire) // the worker owns the queue itself: never touched here
            && productFrameAccepted (candidate) && existingMatch.begin (candidate);
    }

    // Pressed, and measured behind what is heard: the standing match plays until the new one is complete.
    bool inPlaceMatchIncomplete (std::uint64_t candidate) const noexcept
    {
        return productFrameAccepted (candidate) && existingMatch.view (candidate).measuring();
    }

    // Pressed, and the DAW has not given one accepted interval yet.
    bool rematchWaits (std::uint64_t candidate) const noexcept
    {
        return productFrameAccepted (candidate) && existingMatch.view (candidate).waiting();
    }

    // How far the newest press has come, in one read.
    ExistingMatchTurn::View rematchTurn (std::uint64_t candidate) const noexcept
    {
        return productFrameAccepted (candidate) ? existingMatch.view (candidate) : ExistingMatchTurn::View {};
    }

    // DAW pressed while the DAW is already heard: only the open press ends, nothing about the sound changes.
    bool cancelWaitingMatch (std::uint64_t candidate) noexcept
    {
        return productFrameAccepted (candidate) && existingMatch.cancel (candidate);
    }

    // Sole measurement worker, at that interval: counting starts. Nothing about the sound changes here.
    bool commitRematch (std::uint64_t candidate, unsigned press) noexcept
    {
        progress.store (0, std::memory_order_release); // not shown before the word below says measuring
        return existingMatch.commit (candidate, press);
    }
    // The new measurement alone; matchProgress() stays with the match that plays. 0 outside a measured press.
    Progress rematchProgress (std::uint64_t candidate) const noexcept
    { return inPlaceMatchIncomplete (candidate) ? windowsCollected() : Progress {}; }

private:
    RecentMatchInput recentMatchInput;
    std::atomic<std::uint64_t> factGate { 0 }; // odd while one plan is being written
    double standingDb = 0.0, standingReference = 0.0; // match worker only
    ExistingMatchTurn existingMatch;
    std::atomic<bool> keepsPairs { false }; // armed with a queue for the measurement
    static_assert (std::atomic<unsigned>::is_always_lock_free);
    // Age of the input signs, in samples the DAW has processed (no clock is read).
    std::atomic<std::uint64_t> heardFrames { 0 }, tickAt { 0 }, appAt { 0 }, staleFrames { 0 };
    bool recent (const std::atomic<std::uint64_t>& at) const noexcept
    {
        const auto since = at.load (std::memory_order_relaxed); // read before the running count
        return heardFrames.load (std::memory_order_relaxed) - since <= staleFrames.load (std::memory_order_relaxed);
    }
    std::atomic<std::uint64_t> peakFacts { AppLossFacts {}.pack() };
    void observePacket (const std::uint8_t* bytes, std::size_t size, Ingress stamp) noexcept
    {
        namespace wire = kirin::app_compare::wire;
        wire::Audio audio {};
        bool audible = false;
        if (wire::decodeAudio (bytes, size, audio) == wire::Error::none)
            for (std::size_t i = 0; i < audio.pcmBytes && ! audible; i += 4)
                audible = (wire::load32 (audio.pcm + i) & 0x7fffffffu) != 0;
        if (stamp.choice != choiceRevisionForWorker()) return;
        recentMatchInput.publish (stamp.revision, audible ? audio.captureNs : 0);
        appAt.store (heardFrames.load (std::memory_order_relaxed), std::memory_order_relaxed);
        appPresent.store (audible ? stamp.revision : 0, std::memory_order_release);
    }

public:
