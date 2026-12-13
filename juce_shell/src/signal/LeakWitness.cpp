#include "LeakWitness.h"
namespace hypha::signal_product
{
bool LeakWitness::bind (Word serial) noexcept
{
    if (! serial || token.load() || writer.test_and_set()) return false;
    start.store (0); end.store (0); stamp.store (0); unsafeUntil.store (0);
    token.store (serial);
    writer.clear();
    return true;
}
void LeakWitness::unbind (Word serial) noexcept
{
    if (serial) token.compare_exchange_strong (serial, 0);
}
void LeakWitness::observe (Word serial, const NativeBlockFacts& f, bool quiet) noexcept
{
    if (! serial || token.load() != serial || writer.test_and_set()) return;
    if (token.load() == serial)
    {
        version.fetch_add (1);
        const bool usable = f.tick && f.prepare && f.positionValid && f.source
            && f.frames && f.frames <= 4096 && f.render >= 0 && f.render <= INT64_MAX - f.frames
            && f.transport == 1 && f.recording == 1 && ! f.offline && ! f.bypass && ! f.busy;
        const auto first = static_cast<Word> (f.render), last = first + f.frames;
        if (! usable || ! stamp.load() || stamp.load() >= f.tick || first != end.load())
        {
            start.store (usable ? first : 0);
            unsafeUntil.store (0);
        }
        if (usable && ! quiet) unsafeUntil.store (last);
        end.store (usable ? last : 0);
        stamp.store (usable ? f.tick : 0);
        version.fetch_add (1);
    }
    writer.clear();
}
bool LeakWitness::provesQuiet (Word serial, Word from, Word until, Word now) const noexcept
{
    const auto v = version.load(), t = stamp.load();
    return serial && token.load() == serial && v && ! (v & 1) && t && t <= now
        && now - t < 100000000 && from < until && start.load() <= from
        && end.load() >= until && unsafeUntil.load() <= from
        && v == version.load() && token.load() == serial;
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
void WitnessBank::observe (Key key, const NativeBlockFacts& facts, bool quiet) noexcept
{
    if (key.first < cells.size()) cells[key.first].observe (key.second, facts, quiet);
}
bool WitnessBank::provesQuiet (const Group& group, Word from, Word until, Word now) const noexcept
{
    if (! group.master || group.observed.empty()) return false;
    for (const auto& key : group.observed)
        if (key.first >= cells.size() || ! cells[key.first].provesQuiet (key.second, from, until, now))
            return false;
    return true;
}
}
