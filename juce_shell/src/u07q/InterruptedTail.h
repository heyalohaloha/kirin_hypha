#pragma once

// Private Bridge.h fragment. A fresh stopped interval can authorize only the
// already-muted POST of an interrupted run, never another capture or PRE.
struct InterruptedTail
{
    static constexpr Word freshness = 500000000;
    std::atomic<bool> preStopped { false }, pairLost { false };
    std::atomic<Word> usedPost { 0 };

    void invalidate() noexcept { revision.fetch_add (1); }

    static bool sameGeometry (Format actual, Format pinned, Word declared, Word original) noexcept
    {
        return actual.valid() && actual.same (pinned)
            && (actual.epoch == pinned.epoch || (original && declared == original));
    }

    void observe (Side side, const HostProcessClock& clock, Format f, Word time, bool quiet) noexcept
    {
        const auto id = callbackWorker();
        const auto& aux = clock.auxiliary;
        if (side >= count || ! preStopped.load() || pairLost.load() || ! id || ! time || clock.callbackNanos != time
            || ! f.valid() || f.wrapper != 2 || clock.playing || ! clock.hasPosition
            || clock.clockSource != KIRIN_HYPHA_CLOCK_PROJECT_TIMELINE || aux.valid
            || (aux.source != AuxiliaryClockSource::unavailable && aux.source != AuxiliaryClockSource::vst3Continuous)
            || (side == post && ! quiet) || writing.test_and_set())
        { invalidate(); return; }
        struct Guard { std::atomic_flag& flag; ~Guard() { flag.clear(); } } guard { writing };
        const auto version = revision.load();
        if (seen != version)
        {
            since = last = first = 0;
            lastByRole.fill (0);
            epochByRole.fill (0);
            next = pre;
            seen = version;
        }
        if (! last && side != pre) return; // a clean interval starts at PRE
        if (! last)
        {
            project = clock.positionSamples;
            since = time;
        }
        if (side != next || clock.positionSamples != project || (side != pre && worker != id)
            || (epochByRole[side] && f.epoch != epochByRole[side])
            || (last && (time <= last || time - last >= freshness))
            || (lastByRole[side] && time - lastByRole[side] >= freshness))
        { invalidate(); return; }
        if (side == pre)
        {
            worker = id;
            if (last) first += f.frames;
        }
        if (first > Word (INT64_MAX) - f.frames) { invalidate(); return; }
        // A later PRE has already closed each counted quartet. Both elapsed
        // real time and actual callback frames must cover the same half second.
        if (side == post && time - since >= freshness && first >= (Word (f.rate) + 1) / 2)
        {
            stamp.put (time, first);
            publishedAt.store (time);
            publishedRevision.store (version);
        }
        next = side == pre ? tapA : side == tapA ? post : side == post ? tapB : pre;
        epochByRole[side] = f.epoch;
        lastByRole[side] = last = time;
    }

    bool ready (Word now) const noexcept
    {
        const auto v = revision.load();
        const auto t = publishedAt.load();
        return preStopped.load() && ! pairLost.load() && t && now >= t && now - t < freshness
            && publishedRevision.load() == v && revision.load() == v;
    }

    bool request (Word now) noexcept
    {
        const auto v = revision.load();
        if (! ready (now) || revision.load() != v) return false;
        requestedRevision.store (v);
        return true;
    }

    void cancelRequest() noexcept { requestedRevision.store (0); }

    bool canPass (Word time) const noexcept
    {
        const auto v = revision.load();
        return time != 0 && requestedRevision.load() == v && usedPost.load() == time
            && ready (time) && revision.load() == v;
    }

    bool take (Word time, std::int64_t& frames) noexcept
    {
        const auto version = revision.load();
        if (! ready (time) || ! stamp.take (time, frames) || revision.load() != version || pairLost.load())
            return false;
        usedPost.store (time);
        return true;
    }

private:
    RelativeCycle::Stamp stamp;
    std::atomic_flag writing = ATOMIC_FLAG_INIT;
    std::atomic<Word> revision { 1 }, publishedRevision { 0 }, publishedAt { 0 }, requestedRevision { 0 };
    Word seen = 0, since = 0, last = 0, first = 0, worker = 0;
    std::int64_t project = 0;
    Side next = pre;
    std::array<Word, count> lastByRole {}, epochByRole {};
};
