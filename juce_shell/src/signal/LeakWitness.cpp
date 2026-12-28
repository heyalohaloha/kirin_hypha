#include "LeakWitness.h"
#include "../live_compare/CallbackWallClock.h"
#include <algorithm>
namespace hypha::signal_product
{
bool LeakWitness::bind (Word serial) noexcept
{
    if (! serial || token.load() || writer.test_and_set()) return false;
    start.store (0); end.store (0); stamp.store (0); unsafeUntil.store (0);
    interval.store (0);
    relativeTick.store (0); hitEpoch.store (0); hitTick.store (0);
    heardTick.store (0);
    breakBits.store (0); breakGapMs.store (0); breakRender.store (0); breakPosition.store (0);
    peerRoute.store (0); peerPost.store (false);
    token.store (serial);
    writer.clear();
    return true;
}
void LeakWitness::unbind (Word serial) noexcept
{
    if (serial) token.compare_exchange_strong (serial, 0);
}
// Writer only. The first good block after an unusable one carries no cause of its own.
void LeakWitness::noteBreak (Word bits, const NativeBlockFacts& f, Word previous, std::int64_t renderDelta) noexcept
{
    namespace why = witness_why;
    if (f.transport != 1) bits |= why::transport;
    if (f.recording != 1) bits |= why::recording;
    if (f.busy) bits |= why::busy;
    if (f.offline) bits |= why::offline;
    if (f.bypass) bits |= why::bypass;
    if (! previous && ! (bits & (why::transport | why::recording | why::busy | why::offline
                                  | why::bypass | why::input | why::facts))) return;
    const auto gapNs = previous && f.tick > previous ? f.tick - previous : 0;
    if (gapNs >= 100000000) bits |= why::gap;
    const auto moved = previous ? f.position - stoppedAt : 0;
    if (moved) bits |= why::position;
    if (renderDelta) bits |= why::render;
    breakGapMs.store (gapNs / 1000000);
    breakRender.store (renderDelta);
    breakPosition.store (moved);
    breakBits.store (bits);
}
void LeakWitness::observe (Word serial, const NativeBlockFacts& f, WitnessObservation input) noexcept
{
    if (! serial || token.load() != serial) return;
    if (f.tick && input == WitnessObservation::heard) heardTick.store (f.tick);
    if (writer.test_and_set()) { collision.store (serial); return; }
    if (token.load() == serial)
    {
        version.fetch_add (1);
        // The relative clock belongs to another PRE/POST pair. Do not
        // compare its numeric intervals with this observer's positions.
        if (stoppedPairFormat (f.wrapper) && ! f.source)
        {
            const auto previous = relativeTick.load();
            const Word shape = f.rate | (Word (f.frames) << 20)
                | (Word (f.channels) << 40) | (Word (f.precision) << 48);
            const bool usableInput = (input == WitnessObservation::quiet || input == WitnessObservation::heard)
                && f.tick && f.prepare && f.positionValid == 1 && f.frames && f.frames <= 4096
                && f.rate >= 8000 && f.rate <= 384000 && f.channels && f.channels <= 2
                && (f.precision == 32 || f.precision == 64)
                && f.transport == 1 && f.recording == 1 && ! f.offline && ! f.bypass && ! f.busy;
            const bool interrupted = ! usableInput || ! previous || previous >= f.tick || shape != relativeShape
                || f.tick - previous >= 100000000 || f.prepare != preparation || f.position != stoppedAt;
            if (interrupted)
            {
                Word bits = input == WitnessObservation::invalid ? witness_why::input : 0;
                if (previous && shape != relativeShape) bits |= witness_why::shape;
                if (previous && f.prepare != preparation) bits |= witness_why::prepare;
                if (! usableInput && ! bits) bits = witness_why::facts;
                noteBreak (bits, f, previous, 0);
            }
            if (interrupted || input == WitnessObservation::heard)
            {
                if (interval.load() == UINT64_MAX) collision.store (serial);
                else interval.fetch_add (1);
            }
            if (usableInput && input == WitnessObservation::heard)
            {
                hitEpoch.store (interval.load());
                hitTick.store (f.tick);
            }
            relativeShape = shape;
            preparation = f.prepare;
            stoppedAt = f.position;
            source = 0;
            start.store (0); end.store (0); stamp.store (0); unsafeUntil.store (0);
            relativeTick.store (usableInput ? f.tick : 0);
            version.fetch_add (1);
            writer.clear();
            return;
        }
        relativeTick.store (0);
        const auto expectedSource = f.wrapper == 1 ? 2 : f.wrapper == 2 ? 1 : 3;
        const Word shape = f.rate | (Word (f.channels) << 40)
            | (Word (f.precision) << 48) | (Word (f.wrapper) << 56);
        const bool usable = (input == WitnessObservation::quiet || input == WitnessObservation::heard)
            && f.tick && f.prepare && f.positionValid == 1
            && f.wrapper >= 1 && f.wrapper <= 3 && f.source == expectedSource
            && f.rate >= 8000 && f.rate <= 384000 && (f.channels == 1 || f.channels == 2)
            && (f.precision == 32 || f.precision == 64)
            && f.frames && f.frames <= 4096 && f.render >= 0 && f.render <= INT64_MAX - f.frames
            && f.transport == 1 && f.recording == 1 && ! f.offline && ! f.bypass && ! f.busy;
        const auto first = static_cast<Word> (f.render), last = first + f.frames;
        const auto previous = stamp.load();
        // A later fresh timestamp must not heal a missed interval.
        const bool interrupted = ! usable || ! previous || previous >= f.tick || f.tick - previous >= 100000000
            || first != end.load() || f.prepare != preparation || f.source != source
            || shape != relativeShape || f.position != stoppedAt;
        if (interrupted)
        {
            Word bits = input == WitnessObservation::invalid ? witness_why::input : 0;
            if (previous && (shape != relativeShape || f.source != source)) bits |= witness_why::shape;
            if (previous && f.prepare != preparation) bits |= witness_why::prepare;
            const auto renderDelta = previous && f.render >= 0 ? static_cast<std::int64_t> (first - end.load()) : 0;
            if (! usable && ! bits && f.transport == 1 && f.recording == 1 && ! f.busy && ! f.offline && ! f.bypass)
                bits = witness_why::facts;
            noteBreak (bits, f, previous, renderDelta);
            // A rewind can cover the same numeric frame range again. Keep a
            // separate identity for each uninterrupted observation interval.
            start.store (usable ? first : 0);
            unsafeUntil.store (0);
        }
        // Keep a heard block visible to the readiness check even when
        // subsequent quiet samples arrive between two UI polls.
        if (interrupted || input == WitnessObservation::heard)
        {
            if (interval.load() == UINT64_MAX) collision.store (serial);
            else interval.fetch_add (1);
        }
        preparation = f.prepare;
        relativeShape = shape;
        source = f.source;
        stoppedAt = f.position;
        if (usable && input == WitnessObservation::heard)
        {
            unsafeUntil.store (last);
            hitEpoch.store (interval.load());
        }
        end.store (usable ? last : 0);
        stamp.store (usable ? f.tick : 0);
        version.fetch_add (1);
    }
    writer.clear();
}
Word LeakWitness::epoch (Word serial) const noexcept
{
    return stable (Word {}, [&] (Word v)
    {
        const auto e = interval.load();
        return serial && v && token.load() == serial && (stamp.load() || relativeTick.load())
            && collision.load() != serial ? e : Word {};
    });
}
bool WitnessBank::pin (Group& group) const noexcept
{
    for (const auto& key : group.observed)
    {
        if (key.first >= cells.size()) return false;
        const auto e = cells[key.first].epoch (key.second);
        auto& saved = group.epochs[key.first];
        if (! e || (saved && saved != e)) return false;
        saved = e;
    }
    const auto now = live_compare::callbackWallNanos();
    for (const auto& key : group.others)
        if (key.first < cells.size() && ! group.epochs[key.first] && ! cells[key.first].sounding (key.second, now))
            group.epochs[key.first] = now;
    return ! group.master || ! group.observed.empty();
}
void WitnessBank::addLate (Group& group, Key key, Word now) const
{
    if (key.first >= cells.size()) return;
    // The cell was free, so an older entry that used it is gone.
    const auto reused = [&] (const Key& old) { return old.first == key.first; };
    group.others.erase (std::remove_if (group.others.begin(), group.others.end(), reused), group.others.end());
    group.late.erase (std::remove_if (group.late.begin(), group.late.end(),
        [&] (const auto& old) { return reused (old.first); }), group.late.end());
    group.late.emplace_back (key, now);
    group.epochs[key.first] = 0;
}
void WitnessBank::settle (Group& group, Word firstSound, Word lastSound) const noexcept
{
    for (auto& [key, from] : group.late)
    {
        const auto heard = cells[key.first].lastHeard (key.second);
        if (heard < from) continue;
        // With its tail. Sound only while the PRE is quiet is the track's own.
        if (firstSound && heard >= firstSound && (heard <= lastSound || heard - lastSound < unreadableGraceNs))
            group.lateLeak = true, group.lateKey = key;
        from = heard + 1;
    }
}
bool WitnessBank::otherHeard (const Group& group) const noexcept
{
    if (group.lateLeak) return true;
    for (const auto& key : group.others)
        if (key.first < cells.size() && cells[key.first].heardFrom (key.second, group.epochs[key.first])) return true;
    return false;
}
// Synchronous observations require fresh, quiet input before a new command.
WitnessObservation LeakWitness::current (Word serial, Word now) const noexcept
{
    return stable (WitnessObservation::invalid, [&] (Word v)
    {
        const auto stop = end.load();
        if (! v || ! stop) return WitnessObservation::invalid;
        return observation (serial, stop - 1, stop, now);
    });
}
WitnessObservation LeakWitness::positiveOnly (Word serial, Word pinned, Word now) const noexcept
{
    using O = WitnessObservation;
    return stable (O::invalid, [&] (Word v)
    {
        const auto when = relativeTick.load(), seen = hitTick.load();
        const auto epochNow = interval.load(), hit = hitEpoch.load();
        const auto at = clockAfter (std::max (when, seen), now);
        if (! serial || token.load() != serial || ! v || collision.load() == serial || ! epochNow)
            return O::invalid;
        // Before a press, a new observation of sufficient duration may be
        // made after a hit. Once pinned a positive cannot be erased by quiet.
        if ((pinned && hit > pinned) || (seen && seen <= at && at - seen < 100000000))
            return O::heard;
        if (! when || when > at || at - when >= 100000000 || (pinned && epochNow != pinned))
            return O::invalid;
        return O::unsynchronised;
    });
}
WitnessDiagnosis LeakWitness::diagnose (Word serial, Word pinned, Word now, bool relative) const noexcept
{
    namespace why = witness_why;
    WitnessDiagnosis torn;
    torn.bits = why::torn;
    torn.route = peerRoute.load(); torn.post = peerPost.load();
    return stable (torn, [&] (Word)
    {
        auto d = torn;
        d.bits = 0;
        if (! serial || token.load() != serial) { d.bits = why::gone; return d; }
        if (collision.load() == serial) d.bits |= why::collision;
        const auto seen = hitTick.load();
        const auto written = relative ? relativeTick.load() : stamp.load();
        const auto at = clockAfter (std::max (written, seen), now);
        if (heardSince (serial, pinned)
            || (relative && seen && seen <= at && at - seen < 100000000)) d.bits |= why::heard;
        if (written > at) d.bits |= why::future;
        else if (! written || at - written >= 100000000)
        {
            d.bits |= why::stale;
            d.staleMs = written ? (at - written) / 1000000 : 0;
        }
        const auto e = interval.load();
        if (pinned && e != pinned) { d.bits |= why::interval; d.intervals = e - pinned; }
        if (d.bits)
        {
            d.bits |= breakBits.load();
            d.gapMs = breakGapMs.load();
            d.renderDelta = breakRender.load();
            d.positionDelta = breakPosition.load();
        }
        return d;
    });
}
WitnessObservation WitnessBank::current (const Group& group, Word now) const noexcept
{
    using O = WitnessObservation;
    if (! now || (group.master && group.observed.empty())) return O::invalid;
    if (otherHeard (group)) return O::heard;
    auto result = group.expected();
    for (const auto& key : group.observed)
    {
        if (key.first >= cells.size()) { result = O::invalid; continue; }
        if (group.relative)
        {
            const auto positive = cells[key.first].positiveOnly (key.second, group.epochs[key.first], now);
            if (positive == O::heard) return O::heard;
            if (positive != O::unsynchronised) result = O::invalid;
            continue;
        }
        if (cells[key.first].heardSince (key.second, group.epochs[key.first])) return O::heard;
        const auto reading = cells[key.first].current (key.second, now);
        if (reading == O::heard) return O::heard;
        if (reading != O::quiet || (group.epochs[key.first]
            && group.epochs[key.first] != cells[key.first].epoch (key.second))) result = O::invalid;
    }
    return result;
}
WitnessObservation LeakWitness::observation (Word serial, Word from, Word until, Word now) const noexcept
{
    using O = WitnessObservation;
    return stable (O::invalid, [&] (Word v)
    {
        const auto t = stamp.load();
        const auto at = clockAfter (t, now);
        if (! serial || token.load() != serial || ! v || ! t || t > at
            || at - t >= 100000000 || from >= until || start.load() > from || end.load() < until)
            return O::invalid;
        const auto unsafe = unsafeUntil.load();
        if (token.load() != serial || collision.load() == serial) return O::invalid;
        // Noise after the requested interval cannot establish a leak within it,
        // nor can we infer silence from an overwritten marker.
        if (unsafe > until) return O::invalid;
        return unsafe > from ? O::heard : O::quiet;
    });
}
std::optional<WitnessDiagnosis> WitnessBank::diagnose (const Group& group, Word now) const noexcept
{
    const auto named = [&] (const Key& key, const char* peer, Word pinned) -> std::optional<WitnessDiagnosis>
    {
        if (key.first >= cells.size()) return {};
        auto d = cells[key.first].diagnose (key.second, pinned, now, group.relative);
        d.peer = peer;
        return d;
    };
    const auto heardOnly = [] (std::optional<WitnessDiagnosis> d)
    { if (d) d->bits |= witness_why::heard; return d; };
    if (group.lateLeak) return heardOnly (named (group.lateKey, "late", 0));
    for (const auto& key : group.others)
        if (key.first < cells.size() && cells[key.first].heardFrom (key.second, group.epochs[key.first]))
            return heardOnly (named (key, "others", 0));
    for (const auto& key : group.observed)
    {
        const auto pinned = key.first < cells.size() ? group.epochs[key.first] : 0;
        if (const auto d = named (key, "observed", pinned); d && d->bits) return d;
    }
    return {};
}
std::uint32_t WitnessBank::install (Word serial, std::uint8_t route, bool post) noexcept
{
    for (std::uint32_t i = 0; i < cells.size(); ++i)
        if (cells[i].bind (serial)) { cells[i].describePeer (route, post); return i; }
    return missing;
}
void WitnessBank::remove (Key key) noexcept
{
    if (key.first < cells.size()) cells[key.first].unbind (key.second);
}
void WitnessBank::observe (Key key, const NativeBlockFacts& facts, WitnessObservation input) noexcept
{
    if (key.first < cells.size()) cells[key.first].observe (key.second, facts, input);
}
WitnessObservation WitnessBank::observation (const Group& group, Word from, Word until, Word now) const noexcept
{
    using O = WitnessObservation;
    if (from >= until || ! now || (group.master && group.observed.empty())) return O::invalid;
    if (otherHeard (group)) return O::heard;
    // Relative positions have no cross-instance meaning. End-to-end
    // coverage is required to be pinned and cannot establish silence.
    if (group.relative)
    {
        const auto reading = current (group, now);
        if (reading != O::unsynchronised) return reading;
        for (const auto& key : group.observed)
            if (key.first >= cells.size() || ! group.epochs[key.first]) return O::invalid;
        return reading;
    }
    // Even an unproven downstream route must honour every registered
    // observer. A lost observer is invalid, not a first run without one.
    auto result = group.master ? O::quiet : O::unobserved;
    for (const auto& key : group.observed)
    {
        if (key.first >= cells.size()) { result = O::invalid; continue; }
        if (cells[key.first].heardSince (key.second, group.epochs[key.first])) return O::heard;
        const auto value = cells[key.first].observation (key.second, from, until, now);
        if (value == O::heard) return O::heard;
        if (value != O::quiet || (group.epochs[key.first]
            && group.epochs[key.first] != cells[key.first].epoch (key.second))) result = O::invalid;
    }
    return result;
}
}
