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
    PostAppSnapshot::DirectVolume note (Time stamp, float applied) const noexcept
    {
        using Note = PostAppSnapshot::DirectVolume;
        if (! handedOff.load()) return Note::none;
        const auto token = published.load();
        const auto current = scalar.load();
        return token && releasedRevision.load() == token
            && observedCompensation (current, validFrom.load(), validUntil.load(), stamp, applied)
            && token == published.load() && token == revision->load() ? Note::confirmed : Note::handedOff;
    }
};

struct Lease
{
    Record row;
    Target target;
    ComPtr<Events> events;
    bool watching {}, wrote {}, relinquished {};
    ~Lease()
    {
        if (watching) target.control->UnregisterAudioSessionNotification (events.Get());
    }
    bool prepare (Process root, const Key& key, const Target& current, Bridge& bridge)
    {
        target = current;
        row = { key, root, target.leaf, {} };
        events = Microsoft::WRL::Make<Events>();
        if (! events || CoCreateGuid (&events->ours) != S_OK) return false;
        events->revision = bridge.revision;
        if (! target.matches (key, true) || ! target.read (row.before)
            || ! eligible (true, true, true, row.before.mute != FALSE, row.before.level)) return false;
        events->last.store (row.before.level);
        watching = target.control->RegisterAudioSessionNotification (events.Get()) == S_OK;
        return watching;
    }
    template <class Stop>
    bool apply (Stop stop)
    {
        Reading current;
        if (! belongs (row.root, row.leaf, win_running::parentLinks()) || ! target.matches (row.key, true)
            || ! target.read (current) || current.mute || current.level != row.before.level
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
    bool recorded {}, userMoved {};
    Group (Journal& j, Bridge& b) : journal (j), bridge (b), watch (b.revision) {}
    ~Group() { release(); }

    bool release() noexcept
    {
        bridge.reset();
        if (! recorded) return true;
        recorded = false;
        bool ok = false;
        try
        {
            Records unresolved;
            unresolved.reserve (entries.size());
            for (auto& item : entries)
            {
                auto& lease = *item.second;
                if (lease.wrote && ! lease.relinquished && ! restore (lease.row, lease.target, lease.events.Get()))
                    unresolved.push_back (lease.row);
            }
            ok = journal.write (unresolved) && unresolved.empty();
        }
        catch (...) {} // the durable original still exists
        entries.clear();
        return ok;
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
    template <class Stop>
    bool start (Process source, const Targets& targets, Stop stop)
    {
        if (targets.empty() || targets.size() > 32 || userMoved) return false;
        Records records;
        for (const auto& item : targets)
        {
            auto& entry = entries[item.first];
            entry = std::make_unique<Lease>();
            if (! entry->prepare (source, item.first, item.second, bridge)) return false;
            records.push_back (entry->row);
        }
        if (stop() || ! journal.write (records)) return false;
        recorded = true;
        Targets fresh;
        if (! scan (source, fresh, nullptr, &watch) || watch.scope->changed.load() || ! same (fresh)) return false;
        const auto aborted = [&] { return stop() || watch.scope->changed.load(); };
        for (auto& item : entries)
            if (aborted() || ! item.second->apply (aborted)) return false;
        return true;
    }
    bool refresh()
    {
        const auto token = bridge.revision->load();
        float common {};
        bool valid = true, rewrite = false, allReleased = true;
        for (auto& item : entries)
        {
            auto& lease = *item.second;
            Reading current;
            DWORD pid {};
            if (lease.events->disconnected.load() || lease.target.control->GetProcessId (&pid) != S_OK
                || pid != lease.row.leaf.pid || ! lease.target.read (current)) return false;
            // The user owns any new slider position. Stop restoring that field
            // and follow readbacks; never turn it down again in this selection.
            if (! lease.relinquished && (lease.events->external.load() || current.level != reduced))
            {
                lease.relinquished = userMoved = rewrite = true;
                bridge.handedOff.store (true);
            }
            allReleased &= lease.relinquished;
            if (current.mute || (common != 0.f && common != current.level)) valid = false;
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
    std::atomic<bool> closing { false }, initialized { false };
    Bridge bridge;
    std::thread worker;
    bool stop() const noexcept { return cancelled.load() || closing.load(); }
    void watch()
    {
        Apartment apartment;
        if (FAILED (apartment.result)) return;
        Journal journal;
        if (! journal.acquire (false) || ! reconcile (journal)) return;
        Group group (journal, bridge);
        Time nextScan {};
        int retries = 0;
        while (! stop())
        {
            const auto now = GetTickCount64();
            if (! nextScan || now >= nextScan || group.watch.scope->changed.load())
            {
                Targets active;
                group.watch.scope->changed.store (false);
                group.watch.scope->unlisted = false;
                if (! scan (source, active, nullptr, &group.watch))
                {
                    bridge.reset();
                    // The callback can arrive before the list catches up.
                    if (! group.watch.scope->unlisted || ++retries > 5) return;
                    nextScan = 0;
                    Sleep (10);
                    continue;
                }
                retries = 0;
                if (group.watch.scope->changed.load()) { bridge.reset(); continue; }
                if (! group.same (active))
                {
                    if (! group.release()) return;
                    if (! active.empty() && ! group.start (source, active, [this] { return stop(); })) return;
                }
                nextScan = now + 200;
            }
            if (! group.entries.empty() && ! group.refresh()) return;
            initialized.store (true);
            Sleep (10);
        }
    }
public:
    Monitor (const WinAppSource& chosen, const std::atomic<bool>& cancel)
        : source { chosen.pid, chosen.birth100ns }, cancelled (cancel)
    {
        worker = std::thread ([this]
        {
            try { watch(); } catch (...) {}
            initialized.store (true);
        });
        // This is initialization on the producer, before MMCSS or Start.
        // A session may not yet exist when a running app is selected.
        for (int i = 0; i < 300 && ! initialized.load() && ! stop(); ++i) Sleep (1);
    }
    float factor (Time stamp) const noexcept { return bridge.factor (stamp); }
    PostAppSnapshot::DirectVolume note (Time stamp, float applied) const noexcept { return bridge.note (stamp, applied); }
    ~Monitor()
    {
        closing.store (true);
        if (worker.joinable()) worker.join();
    }
};
}
