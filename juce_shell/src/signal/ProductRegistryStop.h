#pragma once
// Included in the registry. A physical Stop never waits for the map mutex.
// The serialized map consumes these action-ID tombstones before any new proof
// can be used. A slot still holding the old action keeps the tombstone alive.
    static_assert(std::atomic<Word>::is_always_lock_free);
    std::array<std::atomic<Word>, 256> stoppedProofs {};
    bool markStoppedProof (Word action) noexcept
    {
        if (!action) return false;
        for (auto& value : stoppedProofs) if (value.load() == action) return true;
        for (auto& value : stoppedProofs)
        {
            Word empty {};
            if (value.compare_exchange_strong (empty, action) || empty == action) return true;
        }
        return false; // physical revoke still occurs; synchronous cleanup fallback preserves the proof
    }
    bool stoppedProof (Word action) const noexcept
    {
        if (!action) return false;
        for (const auto& value : stoppedProofs) if (value.load() == action) return true;
        return false;
    }
    void clearStoppedProofs() noexcept
    {
        for (auto& value : stoppedProofs)
        {
            const auto action = value.load();
            if (!action) continue;
            for (auto& member : members)
                if (member.second.passed.action == action) member.second.passed = {};
            bool active = false;
            for (auto& slot : slots) if (auto* p = slot.control(); p && p->actionId() == action) { active = true; break; }
            if (!active) { auto same = action; value.compare_exchange_strong (same, 0); }
        }
    }
