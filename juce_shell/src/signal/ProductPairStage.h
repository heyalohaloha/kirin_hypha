#pragma once
// Included once inside ProductPair. One stage mailbox, one existing reader thread.
    struct StageResult
    {
        std::unique_ptr<ProductPair> successor;
        NativeResult result {};
        FilePart file;
        SignalFile signal;
        std::unique_ptr<NativeDenseSweep> dense;
        std::unique_ptr<NativeAddedPoints> added;
        bool hasResult {};
    };
    StageMailbox<StageResult> stage;
    // The sweep's added frequencies of the result just read (none for other kinds).
    void readAddedUnlocked (const NativeResult& read, std::unique_ptr<NativeAddedPoints>& added)
    {
        if ((read.kind != 23 && read.kind != 13) || ! read.session) return;
        std::unique_ptr<NativeAddedPoints> next (new (std::nothrow) NativeAddedPoints);
        if (next && kirin_hypha_product_added_points (lifetime->owner.get(), next.get(), 1, sizeof (*next))) added = std::move (next);
    }
    std::unique_ptr<KirinMeasureCancelToken,void(*)(KirinMeasureCancelToken*)> stageCancel{
        kirin_hypha_stage_cancel_create(),kirin_hypha_stage_cancel_destroy};
    struct LateOffer { WitnessBank::Key key; Word stamp; };
    std::array<LateOffer, 256> lateOffers {};
    std::atomic<unsigned> lateWrite {}, lateRead {};
    bool latePending() const noexcept { return lateWrite.load(std::memory_order_acquire) != lateRead.load(std::memory_order_acquire); }
    bool enqueueLate (WitnessBank::Key key, Word stamp) noexcept
    {
        const auto w=lateWrite.load(std::memory_order_relaxed), r=lateRead.load(std::memory_order_acquire);
        if (w-r >= lateOffers.size()) return false;
        lateOffers[w % lateOffers.size()]={key,stamp};
        lateWrite.store(w+1,std::memory_order_release);return true;
    }
    void drainLate (ProductPair* successor = nullptr) noexcept
    {
        for (auto r=lateRead.load(std::memory_order_relaxed), w=lateWrite.load(std::memory_order_acquire);r!=w;++r)
        {
            const auto e=lateOffers[r % lateOffers.size()];
            try { bank.addLate(witnesses,e.key,e.stamp); }
            catch (...) { peer_diag::book.add({false,false,false,false,false,0,peer_diag::Path::lateAlloc}); revoke(WaitCause::peersChanged); }
            if (successor && !successor->enqueueLate(e.key,e.stamp))
            { peer_diag::book.add({false,false,false,false,false,0,peer_diag::Path::lateFull}); revoke(WaitCause::peersChanged); }
            lateRead.store(r+1,std::memory_order_release);
        }
        settleLate();
    }
    bool stagePending() const noexcept { return stage.active(); }
    // True while the reader may be using this pair without the lock, or a result waits.
    bool stageOwnsPair() const noexcept
    {
        using Phase = StageMailbox<StageResult>::Phase;
        const auto p = stage.phase();
        return p != Phase::idle && p != Phase::discard;
    }
    // Cancelled while computing: it keeps its slot, but no new lease may name it.
    bool abandonedStage() const noexcept { return stagePending() && ! live(); }
    bool stageReady() const noexcept { return stage.ready() && !workerBusy.load() && !latePending(); }
    bool stageReserved (std::uint32_t i) const noexcept { return stage.reserved (i); }
    bool stageRequest (Word run, Word take, std::uint32_t slot) noexcept
    {
        if(!stageCancel || stage.active() || !live()) return false;
        kirin_hypha_stage_cancel_set(stageCancel.get(),0);
        if(!live()){kirin_hypha_stage_cancel_set(stageCancel.get(),1);return false;}
        return stage.request ({prepared.pair.run, prepared.pair.take, prepared.pair.generation,
                              prepared.preparation, run, take, slot});
    }
    const StageWork* stageWork() const noexcept { return stage.peek(); }
    bool discardStage() noexcept { return stage.discardReady(); }
    bool stageTake (const StageWork& work, std::unique_ptr<StageResult>& out) noexcept
    { return stage.take (work, out); }
    void stageFinish (std::unique_ptr<StageResult> out) noexcept { stage.finishTaken (std::move(out)); }
    bool stageCanPublish() noexcept
    {
        std::lock_guard<std::mutex> lock (ownerService);
        if (choiceReplaced()) revoke (WaitCause::hostChanged);
        else if (! currentWitness (live_compare::callbackWallNanos())) revoke (WaitCause::witness);
        return live();
    }
    void beginRetirement() noexcept { drainExit.store (true); }
    bool retirementFinished() const noexcept { return workerExited.load() || ! receiptReader.joinable(); }
    // Acquire the exclusive Rust-owner lease briefly. Its holder does not hold
    // ownerService while calculating, and registry calls refuse mutable access.
    void enterWorker() noexcept
    {
        std::lock_guard<std::mutex> lock (ownerService);
        workerBusy.store (true);
    }
    void leaveWorker() noexcept { workerBusy.store (false); }
    bool runStage() noexcept
    {
        if (! stage.active()) return false;
        if (stage.phase() == StageMailbox<StageResult>::Phase::taken) return true;
        if (stage.phase() == StageMailbox<StageResult>::Phase::ready)
        {
            bool reclaim = latePending();
#if defined (KIRIN_HYPHA_TEST_WALL_CLOCK)
            reclaim = reclaim || stageReclaimForTest.load();
#endif
            if (reclaim)
            {
                enterWorker();
                stage.maintainReady([this](StageResult* out) noexcept {
                    drainLate(out ? out->successor.get() : nullptr);
#if defined (KIRIN_HYPHA_TEST_WALL_CLOCK)
                    if (stageReclaimForTest.load()) stageReclaimedForTest.store (true);
                    while (stageReclaimForTest.load()) std::this_thread::yield();
#endif
                });
                leaveWorker();
            }
            return true;
        }
        if (stage.phase() == StageMailbox<StageResult>::Phase::discard)
        {
            // Destroys the rejected result only; the pair's own owner is not touched.
            stage.service ([] (const StageWork&) { return std::unique_ptr<StageResult>(); });
            return true;
        }
        enterWorker();
        drainLate();
        stage.service ([this] (const StageWork& w) {
            auto out = std::make_unique<StageResult>();
#if defined (KIRIN_HYPHA_TEST_WALL_CLOCK)
            const auto begin = std::chrono::steady_clock::now();
#endif
            if (live() && w.run == prepared.pair.run && w.take == prepared.pair.take
                && w.generation == prepared.pair.generation && w.epoch == prepared.preparation)
            {
                out->successor = nextStage (w.nextRun, w.nextTake, w.slot);
                drainLate(out->successor.get());
                if (live()) out->hasResult = readResultUnlocked (out->result, out->file, out->signal, out->dense);
                if (out->hasResult) readAddedUnlocked (out->result, out->added);
            }
#if defined (KIRIN_HYPHA_TEST_WALL_CLOCK)
            if (std::getenv("KIRIN_N1797_TIMING"))
            {
                const auto elapsed = std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-begin).count();
                std::printf("N1797_STAGE\t%u\t%llu\t%llu\t%llu\t%llu\t%u\t%u\t%d\t%.6f\n",
                    prepared.pair.post.host.rate,static_cast<unsigned long long>(w.run),static_cast<unsigned long long>(w.take),
                    static_cast<unsigned long long>(w.generation),static_cast<unsigned long long>(w.epoch),
                    static_cast<unsigned>(out->result.ordinal),static_cast<unsigned>(out->result.kind),int(out->hasResult),elapsed);
            }
#endif
            return out;
        });
        // The UI only marked Stop while the owner was exclusively borrowed.
        // Settle the first Rust stop once, on this same owner, before yielding.
        if(lifetime->detached.load()) applyNativeStopOnce();
        leaveWorker();
        return true;
    }

    // How late this take's callbacks came at worst, for the diagnostic only.
    Word widestCallbackMs() const noexcept
    { return std::max (widest[0].load(), widest[1].load()) / 1000000; }
