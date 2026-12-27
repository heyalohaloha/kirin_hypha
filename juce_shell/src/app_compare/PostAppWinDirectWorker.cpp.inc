// Windows implementation fragment, included only from the owning .cpp file(s).
#pragma once
// Private fragment of PostAppWinCapture.cpp. This thread, not the audio or
// message thread, owns all session interfaces and the compensation journal.
namespace direct
{
inline Time now100ns() noexcept
{
    LARGE_INTEGER ticks {}, frequency {};
    if (! QueryPerformanceCounter (&ticks) || ! QueryPerformanceFrequency (&frequency)
        || ticks.QuadPart <= 0 || frequency.QuadPart <= 0) return 0;
    return static_cast<Time> (static_cast<long double> (ticks.QuadPart) * 10000000.0L / frequency.QuadPart);
}

struct Bridge
{
    const std::shared_ptr<std::atomic<Time>> revision = std::make_shared<std::atomic<Time>> (1);
    std::atomic<Time> published { 0 }, validFrom { 0 }, validUntil { 0 };
    std::atomic<float> scalar { 0.f };
    std::atomic<bool> handedOff { false };
    std::atomic<Time> releasedRevision { 0 };
    const std::shared_ptr<std::atomic<std::uint64_t>> userChanges = std::make_shared<std::atomic<std::uint64_t>> (0);

    void reset() noexcept { published.store (0); }
    void publish (float value, Time token) noexcept
    {
        const auto now = now100ns();
        if (! now || value < reduced || value > 1.f) return reset();
        if (published.load() != token || scalar.load() != value)
        {
            reset();
            scalar.store (value);
            validFrom.store (now + 300000); // allow 30 ms for mixer volume ramp
        }
        validUntil.store (now + 1000000); // never trust an unrefreshed gain indefinitely
        published.store (token);
    }
    float factor (Time stamp) const noexcept
    {
        const auto token = published.load();
        if (! token || token != revision->load() || stamp > validUntil.load()) return 1.f;
        const auto value = inverse (scalar.load(), false, validFrom.load(), stamp);
        return token == published.load() && token == revision->load() ? value : 1.f;
    }
    // The packet was corrected by the level that the session really had.
    bool confirms (Time stamp, float applied) const noexcept
    {
        const auto token = published.load();
        const auto current = scalar.load();
        return token && observedCompensation (current, validFrom.load(), validUntil.load(), stamp, applied)
            && token == published.load() && token == revision->load();
    }
    PostAppSnapshot::DirectVolume note (Time stamp, float applied) const noexcept
    {
        using Note = PostAppSnapshot::DirectVolume;
        if (! handedOff.load()) return Note::none;
        const auto token = published.load();
        return token && releasedRevision.load() == token && confirms (stamp, applied) && token == published.load()
            ? Note::confirmed : Note::handedOff;
    }
};

struct Lease
{
    Record row;
    Target target;
    ComPtr<Events> events;
    float started {};
    bool watching {}, wrote {}, relinquished {};
    ~Lease()
    {
        if (watching) target.control->UnregisterAudioSessionNotification (events.Get());
    }
    bool prepare (Process root, const Key& key, const Target& current, Bridge& bridge, const Journal& journal)
    {
        target = current;
        row = { key, root, target.leaf, {} };
        events = Microsoft::WRL::Make<Events>();
        if (! events || CoCreateGuid (&events->ours) != S_OK) return false;
        events->revision = bridge.revision;
        events->changes = bridge.userChanges;
        if (! target.matches (key, true) || ! target.read (row.before)) return false;
        started = row.before.level;
        // Our own earlier reduction, which Windows gave to this new session.
        if (started == reduced)
            if (const auto* known = journal.owedFor (key, target.leaf)) row.before.level = known->before.level;
        if (! eligible (true, true, true, row.before.mute != FALSE, row.before.level)) return false;
        row.written = fileTimeNow();
        events->last.store (started);
        watching = target.control->RegisterAudioSessionNotification (events.Get()) == S_OK;
        return watching;
    }
    template <class Stop>
    bool apply (Stop stop)
    {
        Reading current;
        if (! belongs (row.root, row.leaf, win_running::parentLinks()) || ! target.matches (row.key, true)
            || ! target.read (current) || current.mute || current.level != started
            || events->external.load() || events->disconnected.load() || stop()) return false;
        if (target.volume->SetMasterVolume (reduced, &events->ours) != S_OK) return false;
        wrote = true;
        return target.read (current) && ! current.mute && current.level == reduced
            && ! events->disconnected.load() && ! events->external.load();
    }
};

// One process-loopback stream has a single gain. A mixture of session gains
// cannot be inverted; apply only an agreed common value to the entire set.
struct Group
{
    Journal& journal;
    Bridge& bridge;
    Watch watch;
    std::map<Key, std::unique_ptr<Lease>> entries;
    bool recorded {}, userMoved {}, differing {};
    Group (Journal& j, Bridge& b) : journal (j), bridge (b), watch (b.revision) {}
    ~Group() { release(); }

    // Back to the level before, now or, when its session is gone, at its next start.
    void giveBack (Lease& lease)
    {
        if (! lease.wrote || lease.relinquished || restore (lease.row, lease.target, lease.events.Get())) return;
        journal.owe (lease.row);
    }
    void release() noexcept
    {
        bridge.reset();
        if (! recorded) return;
        recorded = false;
        try
        {
            for (auto& item : entries) giveBack (*item.second);
            journal.write ({});
        }
        catch (...) {} // the durable original still exists
        entries.clear();
    }
    bool same (const Targets& targets) const
    {
        if (targets.size() != entries.size()) return false;
        for (const auto& item : entries)
        {
            auto it = targets.find (item.first);
            if (it == targets.end() || ! it->second.leaf.same (item.second->row.leaf)) return false;
        }
        return true;
    }
    bool writeOwned()
    {
        Records rows;
        for (const auto& item : entries)
            if (item.second->wrote && ! item.second->relinquished) rows.push_back (item.second->row);
        return journal.write (rows);
    }
    // Audit 20: while one app is compared, the others still get their level back.
    void settleOthers (Process source)
    {
        Records others, kept;
        for (const auto& row : journal.owed)
        {
            const bool compared = row.root.same (source) || std::any_of (entries.begin(), entries.end(),
                [&] (const auto& item) { return sameRecordedApp (row, item.second->row); });
            (compared ? kept : others).push_back (row);
        }
        if (others.empty()) return;
        journal.owed = std::move (kept);
        settle (journal, others);
        writeOwned();
        recorded = recorded || ! entries.empty();
    }
    template <class Stop>
    bool update (Process source, const Targets& targets, Stop stop)
    {
        bridge.reset(); // mixed/unverified gain never authorizes an inverse
        if (targets.size() > 32) return false;
        for (auto it = entries.begin(); it != entries.end();)
        {
            const auto found = targets.find (it->first);
            auto& lease = *it->second;
            if (found != targets.end() && found->second.leaf.same (lease.row.leaf))
            {
                ++it; continue; // never lift a surviving lease merely to enumerate
            }
            giveBack (lease);
            it = entries.erase (it);
        }
        std::map<Key, std::unique_ptr<Lease>> additions;
        for (const auto& item : targets)
        {
            if (entries.find (item.first) != entries.end()) continue;
            if (userMoved) return false;
            auto lease = std::make_unique<Lease>();
            if (! lease->prepare (source, item.first, item.second, bridge, journal)) return false;
            additions.emplace (item.first, std::move (lease));
        }
        if (stop() || watch.scope->changed.load() || entries.size() + additions.size() > 32) return false;
        Records rows;
        for (const auto& item : entries) if (! item.second->relinquished) rows.push_back (item.second->row);
        for (const auto& item : additions) rows.push_back (item.second->row);
        if (! journal.write (rows)) return false;
        recorded = true; // journal precedes only the newly owned writes
        for (auto& item : additions)
        {
            const auto aborted = [&] { return stop() || watch.scope->changed.load(); };
            if (! item.second->apply (aborted))
            {
                // Undo only this attempted batch, not the retained set.
                for (auto& pending : additions)
                    if (! pending.second->wrote && pending.second->started == reduced) journal.owe (pending.second->row);
                for (auto& pending : additions)
                    if (pending.second->wrote && ! restore (pending.second->row, pending.second->target, pending.second->events.Get()))
                        entries.emplace (pending.first, std::move (pending.second));
                writeOwned(); // a failed journal update leaves previous recovery rows authoritative
                return false;
            }
        }
        entries.merge (additions);
        return true;
    }
    bool refresh()
    {
        const auto token = bridge.revision->load();
        float common {};
        bool valid = true, rewrite = false, allReleased = true;
        differing = false;
        for (auto& item : entries)
        {
            auto& lease = *item.second;
            const auto previous = lease.events->slider.beforeRead();
            Reading current;
            DWORD pid {};
            if (lease.events->disconnected.load() || ! namesOwner (lease.target.control->GetProcessId (&pid))
                || pid != lease.row.leaf.pid || ! lease.target.read (current)) return false;
            // The user owns any new slider position. Stop restoring that field
            // and follow readbacks; never turn it down again in this selection.
            if (! lease.relinquished && (lease.events->external.load() || current.level != reduced))
            {
                lease.relinquished = userMoved = rewrite = true;
                lease.events->external.store (true);
                bridge.handedOff.store (true);
            }
            // Other sessions can invalidate the common gain, but only this
            // slider's stamp can supersede its own volume observation.
            if (lease.relinquished)
                lease.events->slider.readback (previous, current.level, *bridge.userChanges);
            allReleased &= lease.relinquished;
            if (current.mute || (common != 0.f && common != current.level)) valid = false;
            if (common != 0.f && common != current.level) differing = true;
            if (current.level < reduced) valid = false;
            common = current.level;
        }
        if (rewrite)
        {
            Records owned;
            for (const auto& item : entries)
                if (! item.second->relinquished) owned.push_back (item.second->row);
            if (! journal.write (owned)) return false;
        }
        if (valid && ! watch.scope->changed.load() && token == bridge.revision->load())
        {
            bridge.publish (common, token);
            bridge.releasedRevision.store (allReleased ? token : 0);
        }
        else bridge.reset();
        return true;
    }
};

class Monitor
{
    const Process source;
    const std::atomic<bool>& cancelled;
    std::atomic<bool> closing { false }, initialized { false }, verified { false };
    std::atomic<bool> full { false }, levelsDiffer { false };
    Bridge bridge;
    std::thread worker;
    bool stop() const noexcept { return cancelled.load() || closing.load(); }
    void watch()
    {
        Apartment apartment;
        if (FAILED (apartment.result)) return;
        Journal journal;
        while (! stop() && ! journal.acquire (false)) // another POST, or a short recovery
        {
            initialized.store (true);
            Sleep (50);
        }
        if (stop() || ! reconcile (journal)) return;
        Group group (journal, bridge);
        Time nextScan {}, nextOthers {};
        win_direct::MixedGain mixed;
        while (! stop())
        {
            const auto now = GetTickCount64();
            if (! nextOthers) nextOthers = now + 3000;
            else if (now >= nextOthers) { nextOthers = now + 3000; group.settleOthers (source); }
            if (mixed.observe (now, group.differing)) levelsDiffer.store (true);
            if (! nextScan || now >= nextScan || group.watch.scope->changed.load())
            {
                Targets active;
                group.watch.scope->changed.store (false);
                group.watch.scope->unlisted = false;
                if (! scan (source, active, nullptr, &group.watch) || group.watch.scope->changed.load()
                    || (! group.same (active) && ! group.update (source, active, [this] { return stop(); })))
                {
                    if (journal.full) full.store (true);
                    verified.store (false);
                    bridge.reset();
                    nextScan = now + 100;
                    initialized.store (true);
                    Sleep (10);
                    continue; // retained sessions keep their exact attenuation
                }
                nextScan = now + 200;
                verified.store (! group.entries.empty());
            }
            if (verified.load() && ! group.refresh())
            {
                verified.store (false);
                bridge.reset();
                nextScan = 0;
            }
            initialized.store (true);
            Sleep (10);
        }
    }
public:
    Monitor (const WinAppSource& chosen, const std::atomic<bool>& cancel)
        : source { chosen.pid, chosen.birth100ns }, cancelled (cancel)
    {
        worker = std::thread ([this]
        { ::hypha::nameThisThread ("hypha-app-comp");
            try { watch(); } catch (...) {}
            initialized.store (true);
        });
        // This is initialization on the producer, before MMCSS or Start.
        // A session may not yet exist when a running app is selected.
        for (int i = 0; i < 300 && ! initialized.load() && ! stop(); ++i) Sleep (1);
    }
    bool recordsFull() const noexcept { return full.load(); }
    bool volumesDiffer() const noexcept { return levelsDiffer.load(); }
    bool gainVerified() const noexcept
    {
        const auto token = bridge.published.load();
        return verified.load() && token != 0 && token == bridge.revision->load();
    }
    float factor (Time stamp) const noexcept { return gainVerified() ? bridge.factor (stamp) : 1.f; }
    bool confirms (Time stamp, float applied) const noexcept { return gainVerified() && bridge.confirms (stamp, applied); }
    PostAppSnapshot::DirectVolume note (Time stamp, float applied) const noexcept { return bridge.note (stamp, applied); }
    std::uint64_t userVolumeChanges() const noexcept { return bridge.userChanges->load(); }
    ~Monitor()
    {
        closing.store (true);
        if (worker.joinable()) worker.join();
    }
};
}
