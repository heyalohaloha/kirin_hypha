// Included by LiveCompareCorrespondence.h: Linear/loop join reading under its existing seqlock.
    // A linear PRE run has one project origin, checked at EVERY publish, so one anchor is
    // sufficient. No backwards descriptor scan, even for a long delay or a small host buffer.
    static bool joinCandidate (const RingHeader& h, const BlockClock& block, std::int64_t runStart,
                               std::int64_t& candidate, std::uint32_t& preReport, std::uint64_t& prePublication) noexcept
    {
        const auto seq = h.seq.load (std::memory_order_acquire);
        if ((seq & 1u) != 0) return false;
        const auto flags = h.anchorFlags.load (std::memory_order_relaxed);
        const auto project = h.runProject.load (std::memory_order_relaxed);
        const auto end = h.writeEnd.load (std::memory_order_relaxed);
        preReport = h.reportWord.load (std::memory_order_relaxed);
        const auto pre = runStart + (block.project - project);
        std::atomic_thread_fence (std::memory_order_acquire);
        if (h.seq.load (std::memory_order_relaxed) != seq || flags != 1u
            || pre < runStart || pre + block.frames > end || end - pre > ringCapacityFrames) return false;
        candidate = block.clock - pre;
        prePublication = seq;
        return true;
    }

    // Validate known K against the PRE run's constant-tempo loop anchor. Musical coordinates
    // corroborate the address, never choose it. Publisher advances the run on any unexplained
    // position change, missing data, tempo/range edit, clock reset or callback gap.
    static bool loopJoin (const RingHeader& h, const BlockClock& block, std::int64_t start,
                          double rate, BlockClock& verified) noexcept
    {
        if (! block.loop.usable (rate)) return false;
        const auto seq = h.seq.load (std::memory_order_acquire);
        if ((seq & 1u) != 0) return false;
        const auto flags = h.anchorFlags.load (std::memory_order_relaxed);
        const auto anchorClock = h.loopClock.load (std::memory_order_relaxed);
        const auto project = h.loopProject.load (std::memory_order_relaxed);
        const auto runStart = h.runStart.load (std::memory_order_relaxed);
        const auto runProject = h.runProject.load (std::memory_order_relaxed);
        const auto generation = h.timingGeneration.load (std::memory_order_relaxed);
        const LoopContext context { true, (flags & 2u) != 0,
            h.loopPpq.load (std::memory_order_relaxed), h.loopStart.load (std::memory_order_relaxed),
            h.loopEnd.load (std::memory_order_relaxed), h.loopBpm.load (std::memory_order_relaxed) };
        std::atomic_thread_fence (std::memory_order_acquire);
        if (h.seq.load (std::memory_order_relaxed) != seq) return false;
        LoopAnchor anchor { (flags & 1u) != 0, (flags & 2u) != 0,
            runStart, runProject, anchorClock, project, 0, context, {} };
        // At the start of the range, PRE's own report also tells the start from the last sample of a tail.
        const bool plain = corroborateLoop (anchor, block, start, rate, verified);
        if (plain && ! LoopContext::identical (block.loop.ppq, block.loop.start)) return true;
        // Only the exceptional boundary needs the separate clock snapshot. Normal blocks
        // keep the cheap PCM-anchor path; the snapshot must belong to this exact PCM run.
        TimingSnapshot timing;
        if (! readTiming (h.timing, timing) || ! timing.active || timing.generation != generation
            || ! timing.anchor.loopKnown || ! timing.anchor.loop.sameRange (context)) return plain;
        // Clock observation may predate the first demanded PCM. Its earlier same-generation
        // anchor can corroborate a delayed tail without claiming those samples were written;
        // read() still rejects every frame before the independently checked PCM runStart.
        const bool matches = corroborateLoop (timing.anchor, block, start, rate, verified, &timing.block);
        return (matches || plain) && h.seq.load (std::memory_order_acquire) == seq;
    }
