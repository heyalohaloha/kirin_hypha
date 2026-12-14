#pragma once
#include "../HostProcessClock.h"
#include "kirin_hypha_capture_clock.h"
#if defined (__APPLE__)
 #include <pthread.h>
#elif defined (_WIN32)
extern "C" __declspec (dllimport) unsigned long __stdcall GetCurrentThreadId (void);
#endif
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

// Hardware thread identity for the isolated qualification trace only. Do
// not hash std::thread::id or infer a worker from an identical host timestamp.
inline Word callbackWorker() noexcept
{
   #if defined (__APPLE__)
    Word tid = 0;
    return pthread_threadid_np (nullptr, &tid) == 0 ? tid : 0;
   #elif defined (_WIN32)
    return static_cast<Word> (::GetCurrentThreadId());
   #else
    return 0;
   #endif
}

// A stopped REAPER position alone has no sample origin. Capture only a
// bounded, non-audio observation on explicit Prepare. The control thread
// binds four participants to one ticket. It never touches data being written.
// No callback allocates, waits, acquires a mutex or writes to a file.
struct StopProbe
{
    struct Entry
    {
        Word tick {}, worker {}, local {};
        std::int64_t project {};
    };
    static constexpr unsigned capacity = 1024;
    std::array<Entry, capacity> rows {};
    std::atomic<Word> ticket { 0 };
    std::atomic<bool> writing { false }, overlap { false };
    static_assert (std::atomic<bool>::is_always_lock_free);
    // Only the control thread changes binding. Never reuse a ticket.
    Word id {}, since {};
    unsigned role {};
    Format pinned {};
    // Only the serial audio writer changes the following while armed.
    Word frames {};
    unsigned used {};
    const char* rejection = nullptr;

    bool available() const noexcept { return ! id && ! ticket.load() && ! writing.load(); }
    void open (Word trial, unsigned index, Format f, Word now) noexcept
    {
        id = trial; role = index; pinned = f; since = now;
        used = 0; frames = 0; rejection = nullptr; overlap.store (false);
        ticket.store (trial);
    }

    void publish (Format f, Word tick, Word worker, const HostProcessClock& clock, Word fault) noexcept
    {
        const auto t = ticket.load();
        if (! t) return;
        if (writing.exchange (true))
        {
            overlap.store (true);
            return;
        }
        // If control already closed the window, including between the two
        // reads, there is no access to the reused storage.
        if (ticket.load() == t && ! rejection)
        {
            // Keep even one invalid callback until the next explicit preparation.
            if (fault)
                rejection = "callback fault during preparation";
            else if (! f.valid() || f.epoch != pinned.epoch || ! f.same (pinned))
                rejection = "format or preparation changed";
            else if (f.wrapper != 2 || clock.auxiliary.valid
                     || (clock.auxiliary.source != AuxiliaryClockSource::unavailable
                         && clock.auxiliary.source != AuxiliaryClockSource::vst3Continuous))
                rejection = "clock changed";
            else if (clock.playing || ! clock.hasPosition
                     || clock.clockSource != KIRIN_HYPHA_CLOCK_PROJECT_TIMELINE)
                rejection = "transport or position";
            // A stopped host may move the whole chain to another worker
            // between callbacks. Only the four roles of one callback must
            // share a worker; StoppedOrder checks that per callback.
            else if (! worker)
                rejection = "thread: no worker id";
            else if (tick < since || (used && (tick <= rows[used-1].tick
                                          || tick - rows[used-1].tick >= 500000000)))
                rejection = "callback gap";
            else if (used && clock.positionSamples != rows[0].project)
                rejection = "position changed";
            else if (used == capacity)
                rejection = "trace full";
            else
            {
                rows[used++] = { tick, worker, frames, clock.positionSamples };
                frames += f.frames;
            }
        }
        writing.store (false);
    }
    void close() noexcept { ticket.store (0); }
    bool readable() const noexcept { return ! ticket.load() && ! writing.load(); }
    void release() noexcept { close(); id = 0; }
};

// The order of this array is the FX chain, NOT the numeric Side enum.
// A matched quartet is observational only. The following PRE closes the
// interval; neither its wall time nor a local count establishes render origin.
struct StoppedOrder
{
    using Chain = std::array<const StopProbe*, 4>;
    // This is a half-open span in *relative* observation frames. The final
    // PRE closes the preceding quartet; never count the unclosed last row.
    // Do not cast this to HostProcessClock or share it across preparations.
    struct RelativeSpan
    {
        Word ticket {}, end {};
        unsigned closed {};
        std::uint32_t frames {};
        bool interval (Word id, unsigned index, Word& first, Word& limit) const noexcept
        {
            first = limit = 0;
            if (! id || id != ticket || index >= closed || ! frames
                || end != Word (closed) * frames) return false;
            first = Word (index) * frames;
            limit = first + frames;
            return true;
        }
    };

    static const char* check (const Chain& chain, Word trial, Word now,
                              RelativeSpan* span = nullptr) noexcept
    {
        if (span) *span = {};
        if (! trial) return "no trial";
        for (const auto* p : chain)
            if (! p || p->id != trial || ! p->readable()) return "incomplete trial";
        const auto& first = *chain[0];
        for (unsigned k = 0; k < chain.size(); ++k)
        {
            const auto& p = *chain[k];
            if (p.overlap.load()) return "overlap";
            if (p.rejection) return p.rejection;
            if (p.role != k || p.since != first.since || ! p.since || ! p.pinned.valid()
                || ! p.pinned.same (first.pinned) || p.pinned.wrapper != 2) return "role or format";
            if (p.used < 2 || p.used != first.used || p.used > StopProbe::capacity)
                return "missing or repeated role";
            if (p.frames != Word (p.used) * p.pinned.frames) return "frame total";
            if (now < p.rows[p.used-1].tick || now - p.rows[p.used-1].tick >= 500000000)
                return "stale";
        }
        Word previous = 0;
        for (unsigned n = 0; n < first.used; ++n)
            for (const auto* p : chain)
            {
                const auto& v = p->rows[n];
                if (! v.worker) return "thread: no worker id";
                if (v.worker != first.rows[n].worker) return "thread: roles differ in one callback";
                if (v.project != first.rows[0].project) return "positions differ";
                if (! v.tick || v.tick <= previous || v.local != Word (n) * first.pinned.frames)
                    return "order or offset";
                previous = v.tick;
            }
        const auto closed = first.used - 1;
        if (first.rows[closed].tick - first.rows[0].tick < 500000000
            || Word (closed) * first.pinned.frames * 2 < first.pinned.rate)
            return "short stop";
        if (span) *span = { trial, first.rows[closed].local, closed, first.pinned.frames };
        return nullptr; // order candidate only; never a native clock
    }
};

// Classification of evidence, not a source of render positions. One per
// channel in the same prepared series. A is before the DUT, M before the
// mute, and B after it: seeing the pilot at B can never be a positive proof.
// A missing observation is NOT a measured absence of a correlation peak.
struct MarkerCheck
{
    enum class TapState { missing, exact, mismatch };
    enum class Arrival { missing, noPeak, ambiguous, unique };
    enum class Result { unknown, noPath, leak, consistent };

    struct Evidence
    {
        Word plan {}; // one fixed request and preparation set, not a take id
        unsigned stage {}; // zero-based
        TapState a {}, b {}; // exact: A matches PRE; B is continuously quiet
        Arrival m {};
        Word lag = UINT64_MAX; // integer peak offset, not a host sample index
    };

    static Result compare (Evidence current, const Evidence* previous) noexcept
    {
        if (current.b == TapState::mismatch || current.a == TapState::mismatch)
            return Result::leak;
        if (current.a != TapState::exact || current.b != TapState::exact || ! current.plan
            || current.stage >= 7 || (current.stage == 0) != (previous == nullptr))
            return Result::unknown;
        // Only a complete, adjacent observation in this preparation can
        // diagnose a missing path. Never reuse a stale or unproved pilot.
        if (previous && (previous->plan != current.plan || previous->stage != current.stage - 1
                         || previous->a != TapState::exact || previous->b != TapState::exact
                         || previous->m != Arrival::unique || previous->lag == UINT64_MAX))
            return Result::unknown;
        if (current.m == Arrival::noPeak)
            return current.lag == UINT64_MAX ? Result::noPath : Result::unknown;
        if (current.m != Arrival::unique || current.lag == UINT64_MAX
            || (previous && previous->lag != current.lag))
            return Result::unknown;
        return Result::consistent;
    }
};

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
                          length { 0 }, flags { 0 }, rate { 0 }, epoch { 0 }, worker { 0 };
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
        Word worker;
    };

    void publish (Format f, const HostProcessClock& clock, Word callback,
                  bool hasHost, Word host, Word worker = callbackWorker()) noexcept
    {
        const auto number = latest.load() + 1;
        auto& s = slots[(number - 1) % Capacity];
        s.stamp.store (0);
        s.project.store (clock.hasPosition ? clock.positionSamples : 0);
        s.flags.store (Word (clock.hasPosition) | (Word (clock.playing) << 1) | (Word (hasHost) << 2));
        s.count.store (localFrames);
        s.length.store (f.frames);
        s.callback.store (callback);
        s.worker.store (worker);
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
                        s.project.load(), (flags & 1) != 0, (flags & 2) != 0, (flags & 4) != 0, s.worker.load() };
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
    StopProbe study;
    std::unique_ptr<PassiveTrace> trace; // never replaced after publication
    std::atomic<bool> tracing { false };
    bool checked = false; // control thread only
    std::atomic<Word> sequence { 0 }, shape { 0 }, epoch { 0 }, tick { 0 }, position { 0 };
    struct AuxReport
    {
        AuxiliaryClockSource source {};
        bool valid {}, inRange {}, missing {};
    };

    void publish (Format f, Word now, const HostProcessClock& clock, Word fault) noexcept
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
        if (study.ticket.load()) study.publish (f, now, callbackWorker(), clock, fault);
        if (tracing.load() && f.wrapper == 2) trace->observe (f, now, clock);
    }

    // why names the first failed condition so 703 can say which one.
    // A block published after the caller took now is still fresh.
    bool read (Format& f, Word now, Word& render, AuxReport* report = nullptr,
               const char** why = nullptr) const noexcept
    {
        const auto before = sequence.load(), bits = shape.load(), when = tick.load();
        render = position.load();
        f = { epoch.load(), static_cast<std::uint32_t> (bits & 0xfffff),
              static_cast<std::uint32_t> ((bits >> 20) & 0xffff),
              static_cast<std::uint8_t> ((bits >> 36) & 15),
              static_cast<std::uint8_t> (bits >> 40), static_cast<std::uint8_t> (bits >> 48) };
        const char* failed = ! before ? "never processed"
            : (before & 1) || sequence.load() != before ? "update in progress"
            : ! f.valid() ? "format invalid"
            : ! when ? "no tick"
            : (when <= now ? now - when : when - now) > 500000000 ? "older than 0.5 s"
            : nullptr;
        if (why != nullptr) *why = failed;
        const bool fresh = failed == nullptr;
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
