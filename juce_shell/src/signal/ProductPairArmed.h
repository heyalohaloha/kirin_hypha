#pragma once
// Included once inside ProductPair (ProductPair.h). What a press stands on, copied into storage
// that the PRE callback can read: the observers, their generations and pinned intervals. The
// registry checks them between its polls; the PRE checks them again in every block. Before the
// first sound of its take an observer that no longer answers refuses it too; from then on sound
// that one of them heard ends the take in the very next block. A lapse is terminal.
    struct Armed { std::atomic<std::uint32_t> cell {}; std::atomic<Word> serial {}, from {}; std::atomic<bool> leakOnly {}; };
    std::array<Armed, 256> armedWitnesses {};
    std::atomic<unsigned> armedCount {};
    std::atomic<Word> armedAt {};
    std::atomic<bool> armedRelative {};
    std::atomic<std::uint8_t> lapsed {}; // WitnessObservation the PRE refused on (0: none)
    // Control thread, under ownerService or before publication, once the intervals are pinned.
    void armWitness() noexcept
    {
        if (witnesses.observed.empty() && witnesses.others.empty()) return;
        armedCount.store (0, std::memory_order_release);
        armedRelative.store (witnesses.relative);
        armedAt.store (live_compare::callbackWallNanos());
        unsigned n = 0;
        const auto add = [&] (const WitnessBank::Key& key, bool leakOnly)
        {
            if (key.first >= witnesses.epochs.size() || n >= armedWitnesses.size()) return;
            auto& entry = armedWitnesses[n++];
            entry.cell.store (key.first); entry.serial.store (key.second);
            entry.from.store (witnesses.epochs[key.first]); entry.leakOnly.store (leakOnly);
        };
        for (const auto& key : witnesses.observed) add (key, false);
        for (const auto& key : witnesses.others) add (key, true);
        armedCount.store (n, std::memory_order_release);
    }
    // PRE callback. No lock, allocation or wait.
    bool armedWitnessHolds (Word now, bool sounding) noexcept
    {
        const auto n = armedCount.load (std::memory_order_acquire);
        for (unsigned i = 0; i < n; ++i)
        {
            const auto& entry = armedWitnesses[i];
            const WitnessBank::Key key { entry.cell.load(), entry.serial.load() };
            const auto from = entry.from.load();
            const bool leakOnly = entry.leakOnly.load();
            // What it heard counts even in a block whose position or shape could not be read.
            const auto seen = bank.leaked (key, leakOnly ? from : armedAt.load()) ? WitnessObservation::heard
                : leakOnly ? WitnessObservation::quiet : bank.lapse (key, from, now, armedRelative.load());
            if (seen == WitnessObservation::quiet || (sounding && seen != WitnessObservation::heard)) continue;
            lapsed.store (static_cast<std::uint8_t> (seen));
            return false;
        }
        return true;
    }
