    // Included by the source-verification service; these are non-audio observations.
    std::optional<VerifiedDevice> readVerifiedDevice (const RuntimeSource& source)
    {
        const std::lock_guard<std::mutex> l (mutex);
        const auto it = entries.find (keyFor (source));
        if (it == entries.end()) return {};
        const auto& e = it->second;
        if (!verifiedNow (e)) return {};
        return VerifiedDevice {e.lastVerified, e.deviceGeneration,
            e.authority->invalidation.load (std::memory_order_acquire), e.authority};
    }
    // The last look that finished was refused by macOS, whether or not the next one runs already: nothing new is
    // known. A look that opened the file (and found it being rewritten, say) is an answer of its own and ends this.
    bool stillRefused (const RuntimeSource& source)
    {
        const std::lock_guard<std::mutex> l (mutex);
        const auto it = entries.find (keyFor (source));
        return it != entries.end() && it->second.authority->lookRefused.load (std::memory_order_acquire);
    }
    // Non-RT, in-memory readback only. Busy, pending or unavailable is not permission.
    bool tryMatchesVerifiedDevice (const RuntimeSource& source, const VerifiedDevice& expected)
    {
        return withVerifiedDevice (source, expected, [] { return true; });
    }

    template<class Publish>
    bool withVerifiedDevice (const RuntimeSource& source, const VerifiedDevice& expected, Publish publish)
    {
        const std::unique_lock<std::mutex> lock (mutex, std::try_to_lock);
        if (!lock.owns_lock()) return false;
        const auto it = entries.find (keyFor (source));
        if (it == entries.end()) return false;
        const auto& e = it->second;
        return !e.queued && verifiedNow (e) && e.authority == expected.authority
            && e.deviceGeneration == expected.generation && equal (e.lastVerified, expected.revision)
            && e.authority->invalidation.load (std::memory_order_acquire) == expected.invalidation && publish();
    }

    bool enqueuePrivateReattach (std::function<void()> task)
    {
        const std::lock_guard<std::mutex> lock (mutex);
        if (stopping || jobs.size() >= 16 || !startWorkers()) return false;
        Job job;
        job.reattach = std::move (task);
        jobs.push_back (std::move (job));
        wake.notify_one();
        return true;
    }
    static void invalidatePrivateReattachStamp (Entry& e) noexcept
    {
        static std::atomic<std::uint64_t> sequence {0};
        e.reattachStamp = sequence.fetch_add (1, std::memory_order_relaxed) + 1;
    }
    std::uint64_t capturePrivateReattach (const RuntimeSource& source)
    {
        const std::lock_guard<std::mutex> lock (mutex);
        auto& e = entries[keyFor (source)];
        if (!e.reattachStamp) invalidatePrivateReattachStamp (e);
        return e.reattachStamp;
    }
    enum class PrivateProof { stale, monitoring, current };
    PrivateProof privateReattachProof (const RuntimeSource& source, std::uint64_t stamp)
    {
        const std::lock_guard<std::mutex> lock (mutex);
        const auto it = entries.find (keyFor (source));
        if (it == entries.end() || it->second.reattachStamp != stamp) return PrivateProof::stale;
        return it->second.queued ? PrivateProof::monitoring
            : verifiedNow (it->second) ? PrivateProof::current : PrivateProof::stale;
    }
    std::uint64_t publishPrivateReattach (const RuntimeSource& source, const PrivateReattachCopy& result,
                                          std::uint64_t expectedStamp)
    {
        std::shared_ptr<SourceSnapshot> retired;
        const std::lock_guard<std::mutex> lock (mutex);
        const auto it = entries.find (keyFor (source));
        // A proof retired while its detached copy was loading must not recreate the entry.
        if (it == entries.end()) return 0;
        auto& e = it->second;
        if (!expectedStamp || e.reattachStamp != expectedStamp || e.queued || !result.snapshot
            || !result.snapshot->hasPrivateCopy() || !snapshots.publishChecked (source, result.snapshot, retired)) return 0;
        e.revision = result.revision; e.complete = true; e.failure.clear(); e.transientFailure.clear();
        e.auditAtMs = monotonicMs() + auditIntervalMs;
        e.nextMonitorMs = monotonicMs() + 1000;
        recordVerifiedDevice (e, result.revision);
        markAvailable (e);
        return e.reattachStamp;
    }
