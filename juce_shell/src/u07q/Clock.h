#pragma once
#include "../HostProcessClock.h"
#include <array>
#include <atomic>
#include <memory>
#include <thread>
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

// REAPERD: one publisher, one observer. A full ring overwrites the oldest
// unread record, never the audio thread. Each payload word is atomic too:
// an overwrite racing the copy is detected by the two sequence reads.
template<std::size_t Capacity>
class ClockRing
{
    static_assert (Capacity > 0);
    struct Slot
    {
        std::atomic<Word> stamp { 0 }, host { 0 }, callback { 0 }, count { 0 },
                          length { 0 }, flags { 0 }, rate { 0 }, epoch { 0 };
        std::atomic<std::int64_t> project { 0 };
    };
    static_assert (std::atomic<std::int64_t>::is_always_lock_free);
    std::array<Slot, Capacity> slots {};
    std::atomic<Word> latest { 0 };
    Word localFrames = 0; // publisher only; not a shared origin
    Word consumed = 0, lost = 0; // reader only

public:
    struct Row
    {
        Word number, gap, dropped, local, length, callback, host, rate, epoch;
        std::int64_t project;
        bool hasPosition, playing, hasHost;
    };

    void publish (Format f, const HostProcessClock& clock, Word callback,
                  bool hasHost, Word host) noexcept
    {
        const auto number = latest.load() + 1;
        auto& s = slots[(number - 1) % Capacity];
        s.stamp.store (0);
        s.project.store (clock.hasPosition ? clock.positionSamples : 0);
        s.flags.store (Word (clock.hasPosition) | (Word (clock.playing) << 1) | (Word (hasHost) << 2));
        s.count.store (localFrames);
        s.length.store (f.frames);
        s.callback.store (callback);
        s.host.store (hasHost ? host : 0);
        s.rate.store (f.rate);
        s.epoch.store (f.epoch);
        localFrames += f.frames;
        s.stamp.store (number);
        latest.store (number);
    }

    bool take (Row& out) noexcept
    {
        const auto end = latest.load();
        if (end == consumed) return false;
        const auto gap = end - consumed > Capacity ? end - consumed - Capacity : Word (0);
        const auto next = consumed + gap + 1;
        const auto& s = slots[(next - 1) % Capacity];
        if (s.stamp.load() != next) return false;
        const auto flags = s.flags.load();
        const Row row { next, gap, lost + gap, s.count.load(), s.length.load(),
                        s.callback.load(), s.host.load(), s.rate.load(), s.epoch.load(),
                        s.project.load(), (flags & 1) != 0, (flags & 2) != 0, (flags & 4) != 0 };
        if (s.stamp.load() != next) return false; // retry next writer tick, no partial row
        consumed = next;
        lost += gap;
        out = row;
        return true;
    }
};

// Allocated once on the control thread, only for a dedicated REAPER trace.
// The writer never calls the processor. No trace data reaches PairedClock.
struct PassiveTrace
{
    using HostTime = bool (*) (const void*, const HostProcessClock&, Word&) noexcept;
    static constexpr std::size_t capacity = 2048;
    ClockRing<capacity> ring;
    const void* processor = nullptr;
    HostTime readTime = nullptr;
    std::atomic<bool> done { false }, cancelled { false };
    static_assert (std::atomic<bool>::is_always_lock_free);
    std::thread writer;
    ~PassiveTrace()
    {
        done.store (true);
        if (writer.joinable()) writer.join();
    }
    void observe (Format f, Word now, const HostProcessClock& clock) noexcept
    {
        Word nanos = 0;
        const auto valid = readTime (processor, clock, nanos);
        ring.publish (f, clock, now, valid, nanos);
    }
};

// Single callback writer. No spin or retry on either thread. A torn read
// simply cannot be used for the non-RT preparation.
struct Passive
{
    std::unique_ptr<PassiveTrace> trace; // never replaced after publication
    std::atomic<bool> tracing { false };
    bool checked = false; // control thread only
    std::atomic<Word> sequence { 0 }, shape { 0 }, epoch { 0 }, tick { 0 }, position { 0 };
    struct AuxReport
    {
        AuxiliaryClockSource source {};
        bool valid {}, inRange {}, missing {};
    };

    void publish (Format f, Word now, const HostProcessClock& clock) noexcept
    {
        sequence.fetch_add (1);
        epoch.store (f.epoch);
        tick.store (now);
        position.store (nativeClock (clock, f) ? static_cast<Word> (clock.auxiliary.samples) : UINT64_MAX);
        // The unused top byte travels with this same observation. It only
        // explains an invalid position; it never qualifies an alternate clock.
        const auto& aux = clock.auxiliary;
        const auto source = static_cast<Word> (aux.source);
        const auto inRange = aux.samples >= 0 && aux.samples <= std::numeric_limits<std::int64_t>::max() - f.frames;
        const Word diagnostic = (source < 64 ? source : 63) | (Word (aux.valid) << 6) | (Word (inRange) << 7);
        shape.store (! f.valid() ? 0 : f.rate | (Word (f.frames) << 20) | (Word (f.wrapper) << 36)
                                      | (Word (f.channels) << 40) | (Word (f.precision) << 48) | (diagnostic << 56));
        sequence.fetch_add (1);
        if (tracing.load() && f.wrapper == 2) trace->observe (f, now, clock);
    }

    bool read (Format& f, Word now, Word& render, AuxReport* report = nullptr) const noexcept
    {
        const auto before = sequence.load(), bits = shape.load(), when = tick.load();
        render = position.load();
        f = { epoch.load(), static_cast<std::uint32_t> (bits & 0xfffff),
              static_cast<std::uint32_t> ((bits >> 20) & 0xffff),
              static_cast<std::uint8_t> ((bits >> 36) & 15),
              static_cast<std::uint8_t> (bits >> 40), static_cast<std::uint8_t> (bits >> 48) };
        const bool fresh = before && !(before & 1) && sequence.load() == before && f.valid()
            && when && when <= now && now - when <= 500000000;
        if (fresh && report != nullptr)
            *report = { static_cast<AuxiliaryClockSource> ((bits >> 56) & 63),
                        (bits & (Word (1) << 62)) != 0, (bits & (Word (1) << 63)) != 0, render == UINT64_MAX };
        return fresh;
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
