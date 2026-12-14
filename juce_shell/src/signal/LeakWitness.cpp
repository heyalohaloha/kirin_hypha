#include "LeakWitness.h"
namespace hypha::signal_product
{
bool LeakWitness::bind (Word serial) noexcept
{
    if (! serial || token.load() || writer.test_and_set()) return false;
    start.store (0); end.store (0); stamp.store (0); unsafeUntil.store (0);
    interval.store (0);
    token.store (serial);
    writer.clear();
    return true;
}
void LeakWitness::unbind (Word serial) noexcept
{
    if (serial) token.compare_exchange_strong (serial, 0);
}
void LeakWitness::observe (Word serial, const NativeBlockFacts& f, WitnessObservation input) noexcept
{
    if (! serial || token.load() != serial) return;
    if (writer.test_and_set()) { collision.store (serial); return; }
    if (token.load() == serial)
    {
        version.fetch_add (1);
        const bool usable = (input == WitnessObservation::quiet || input == WitnessObservation::heard)
            && f.tick && f.prepare && f.positionValid && f.source
            && f.frames && f.frames <= 4096 && f.render >= 0 && f.render <= INT64_MAX - f.frames
            && f.transport == 1 && f.recording == 1 && ! f.offline && ! f.bypass && ! f.busy;
        const auto first = static_cast<Word> (f.render), last = first + f.frames;
        const auto previous = stamp.load();
        // A later fresh timestamp must not heal a missed interval.
        const bool interrupted = ! usable || ! previous || previous >= f.tick || f.tick - previous >= 100000000
            || first != end.load() || f.prepare != preparation || f.source != source
            || f.position != stoppedAt;
        if (interrupted)
        {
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
        source = f.source;
        stoppedAt = f.position;
        if (usable && input == WitnessObservation::heard) unsafeUntil.store (last);
        end.store (usable ? last : 0);
        stamp.store (usable ? f.tick : 0);
        version.fetch_add (1);
    }
    writer.clear();
}
Word LeakWitness::epoch (Word serial) const noexcept
{
    const auto v = version.load(), e = interval.load();
    return serial && v && ! (v & 1) && token.load() == serial && stamp.load()
        && collision.load() != serial && version.load() == v ? e : 0;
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
    return ! group.master || ! group.observed.empty();
}
// Present observers must have fresh, quiet input before any new command.
WitnessObservation LeakWitness::current (Word serial, Word now) const noexcept
{
    const auto v = version.load(), stop = end.load();
    if (! v || (v & 1) || ! stop) return WitnessObservation::invalid;
    const auto reading = observation (serial, stop - 1, stop, now);
    return v == version.load() ? reading : WitnessObservation::invalid;
}
WitnessObservation WitnessBank::current (const Group& group, Word now) const noexcept
{
    using O = WitnessObservation;
    if (! now || (group.master && group.observed.empty())) return O::invalid;
    auto result = group.master ? O::quiet : O::unobserved;
    for (const auto& key : group.observed)
    {
        if (key.first >= cells.size()) { result = O::invalid; continue; }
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
    const auto v = version.load(), t = stamp.load();
    if (! serial || token.load() != serial || ! v || (v & 1) || ! t || t > now
        || now - t >= 100000000 || from >= until || start.load() > from || end.load() < until)
        return O::invalid;
    const auto unsafe = unsafeUntil.load();
    if (v != version.load() || token.load() != serial || collision.load() == serial) return O::invalid;
    // Noise after the requested interval cannot establish a leak within it,
    // nor can we infer silence from an overwritten marker.
    if (unsafe > until) return O::invalid;
    return unsafe > from ? O::heard : O::quiet;
}
std::uint32_t WitnessBank::install (Word serial) noexcept
{
    for (std::uint32_t i = 0; i < cells.size(); ++i)
        if (cells[i].bind (serial)) return i;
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
    // Even an unproven downstream route must honour every registered
    // observer. A lost observer is invalid, not a first run without one.
    auto result = group.master ? O::quiet : O::unobserved;
    for (const auto& key : group.observed)
    {
        if (key.first >= cells.size()) { result = O::invalid; continue; }
        const auto value = cells[key.first].observation (key.second, from, until, now);
        if (value == O::heard) return O::heard;
        if (value != O::quiet || (group.epochs[key.first]
            && group.epochs[key.first] != cells[key.first].epoch (key.second))) result = O::invalid;
    }
    return result;
}
}
