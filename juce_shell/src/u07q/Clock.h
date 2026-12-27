#pragma once
#include "../HostProcessClock.h"
#include "StoppedCadence.h"
#include <atomic>
#include <cstdint>
#include <limits>

namespace hypha::u07q
{
using Word = std::uint64_t;
static_assert (std::atomic<Word>::is_always_lock_free);

struct Format
{
    Word epoch = 0;
    std::uint32_t rate = 0, frames = 0;
    std::uint8_t wrapper = 0, channels = 0, precision = 0;
    bool valid() const noexcept
    {
        return epoch && rate >= 8000 && rate <= 384000 && frames && frames <= 4096
            && wrapper >= 1 && wrapper <= 3 && (channels == 1 || channels == 2)
            && (precision == 32 || precision == 64);
    }
    bool same (const Format& b) const noexcept
    {
        return rate == b.rate && frames == b.frames && wrapper == b.wrapper
            && channels == b.channels && precision == b.precision;
    }
};

inline bool nativeClock (const HostProcessClock& clock, const Format& f) noexcept
{
    const auto required = f.wrapper == 1 ? AuxiliaryClockSource::audioUnitRender
                        : f.wrapper == 2 ? AuxiliaryClockSource::vst3Continuous
                                         : AuxiliaryClockSource::aaxEngine;
    return f.valid() && clock.auxiliary.valid && clock.auxiliary.source == required
        && clock.auxiliary.samples >= 0
        && clock.auxiliary.samples <= std::numeric_limits<std::int64_t>::max() - f.frames;
}

enum class PassiveIssue { none, noCallback, changing, format, stale };

inline const char* passiveIssueText (PassiveIssue issue) noexcept
{
    switch (issue)
    {
        case PassiveIssue::noCallback: return "no stopped callback observed";
        case PassiveIssue::changing: return "callback snapshot changing";
        case PassiveIssue::format: return "invalid callback format";
        case PassiveIssue::stale: return "stopped callback is not current";
        default: return "";
    }
}

// Single callback writer. No spin or retry on either thread. A torn read
// simply cannot be used for the non-RT preparation.
struct PassiveObservation
{
    Word callbackNs {};
    Word render { UINT64_MAX };

};

struct Passive
{
    std::atomic<Word> sequence { 0 }, shape { 0 }, epoch { 0 }, tick { 0 }, position { 0 };
    std::atomic<Word> cadenceTime {}, cadenceSamples {}, cadenceBits {};
    StoppedCadence pacing; // sole audio writer; only the published tuple is read elsewhere
    void publish (Format f, Word now, const HostProcessClock& clock, bool validStopped = false) noexcept
    {
        sequence.fetch_add (1);
        if (f.wrapper == 2)
        {
            const auto& timing = clock.vst3BlockTiming;
            const auto window = pacing.observe (f.epoch, f.frames, f.rate, static_cast<Word> (clock.auxiliary.samples),
                clock.positionSamples, now, timing.processMode, timing.systemTimeNs, timing.systemTimeValid,
                validStopped && nativeClock (clock, f));
            cadenceTime.store (window.elapsedNs);
            cadenceSamples.store (window.samples);
            cadenceBits.store ((window.callbacks << 1) | (window.prefetch ? 1u : 0u));
        }
        else
        {
            // Qualification-only observation, not a new admission gate.
            const auto window = pacing.observe (f.epoch, f.frames, f.rate,
                static_cast<Word> (clock.auxiliary.samples), clock.positionSamples,
                now, 0, 0, false, validStopped && clock.hasPosition && nativeClock (clock, f));
            cadenceTime.store (window.elapsedNs);
            cadenceSamples.store (window.samples);
            cadenceBits.store (window.callbacks << 1);
        }
        epoch.store (f.epoch);
        tick.store (now);
        position.store (nativeClock (clock, f) ? static_cast<Word> (clock.auxiliary.samples) : UINT64_MAX);
        shape.store (! f.valid() ? 0 : f.rate | (Word (f.frames) << 20) | (Word (f.wrapper) << 36)
                                      | (Word (f.channels) << 40) | (Word (f.precision) << 48));
        sequence.fetch_add (1);
    }

    bool read (Format& f, Word now, Word& render, PassiveIssue* reason = nullptr,
               CadenceWindow* cadence = nullptr, PassiveObservation* observation = nullptr) const noexcept
    {
        const auto before = sequence.load(), bits = shape.load(), when = tick.load();
        render = position.load();
        if (cadence)
        {
            const auto flags = cadenceBits.load();
            *cadence = { cadenceTime.load(), cadenceSamples.load(), flags >> 1, (flags & 1) != 0 };
        }
        if (observation) *observation = { when, render };
        f = { epoch.load(), static_cast<std::uint32_t> (bits & 0xfffff),
              static_cast<std::uint32_t> ((bits >> 20) & 0xffff),
              static_cast<std::uint8_t> ((bits >> 36) & 15),
              static_cast<std::uint8_t> (bits >> 40), static_cast<std::uint8_t> (bits >> 48) };
        const auto issue = ! before ? PassiveIssue::noCallback
            : (before & 1) || sequence.load() != before ? PassiveIssue::changing
            : ! f.valid() ? PassiveIssue::format
            : ! when || when > now || now - when > 500000000 ? PassiveIssue::stale
            : PassiveIssue::none;
        if (reason) *reason = issue;
        return issue == PassiveIssue::none;
    }
};

// One process, exact selected pair and one serial chain. PRE opens a
// render interval, POST must close that same interval before the next PRE.
// A stationary transport, local counter or equal sample rates cannot do this.
struct PairedClock
{
    std::atomic<Word> opened { 0 }, closed { 0 };
    std::atomic<bool> fault { false };
    bool observe (bool post, const HostProcessClock& clock, Format f) noexcept
    {
        if (fault.load() || ! nativeClock (clock, f)) return fail();
        const auto start = static_cast<Word> (clock.auxiliary.samples);
        const auto end = start + f.frames;
        const auto a = opened.load(), b = closed.load();
        if (post)
        {
            // Publication can straddle a block. Do not mistake that first
            // unpaired POST for evidence; the next PRE begins the handshake.
            if (a == 0 && b == 0) return true;
            if (a != end || (b != 0 && b != start)) return fail();
            closed.store (end);
        }
        else
        {
            if (a != b || (a != 0 && start != a)) return fail();
            opened.store (end);
        }
        return true;
    }
    bool fail() noexcept { fault.store (true); return false; }
};
}
