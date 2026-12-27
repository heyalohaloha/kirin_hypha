#pragma once
#include "ProductSignalApi.h"
#include "AdmissionDiagnosticTransition.h"
#include "ProductWaitCause.h"
#include "ProductEvidenceGrace.h"
#include "../HyphaSignalNativeCallback.h"
#include "../live_compare/LiveCompareChainTiming.h"
#include <utility>
namespace hypha::signal_product
{
#if defined (KIRIN_HYPHA_STOPPED_EVIDENCE)
struct RelativeQualificationSnapshot
{
    Word opened {}, closed {}, preElapsed {}, postElapsed {};
    std::int64_t position {};
    Word workerTag {};
    bool continuous {}, eligible {}, sameWorker {}, sameProcessing {};
};
#endif
// A pair-local coordinate, NOT an audio render stamp. It carries no host
// stamp; NativeRenderAuthority::observe must use the dedicated pair tag.
// Only a measured first sync mark can establish a sample origin. Every
// preparation starts a new interval, regardless of the project position.
class StoppedPairWindow final
{
public:
    enum class State : std::uint8_t { gathering, relative, unknown };
    // `turn` names the block this push opened or closed (its end offset), 0 if none.
    struct Edge { State state { State::unknown }; Word offset {}, workerEvidence {}, turn {}; };

    explicit StoppedPairWindow (const PreparedRun& definition) noexcept
        : pre (definition.pair.pre.host), post (definition.pair.post.host),
          bound (definition.preparation && definition.pair.generation && definition.pair.clock
                 && definition.pair.run && definition.pair.take && definition.pair.plan
                 && ! definition.pair.pre.post && definition.pair.post.post == 1
                 && stoppedPairFormat (pre.wrapper) && post.wrapper == pre.wrapper && pre.prepare && post.prepare
                 && pre.clockSource == KIRIN_HYPHA_CLOCK_STOPPED_PAIR
                 && post.clockSource == KIRIN_HYPHA_CLOCK_STOPPED_PAIR && pre.clockEpoch && post.clockEpoch
                 && pre.rate == post.rate
                 && pre.rate >= 8000 && pre.rate <= 384000 && pre.frames == post.frames
                 && pre.frames && pre.frames <= 4096 && pre.channels == post.channels
                 && (pre.channels == 1 || pre.channels == 2) && pre.precision == post.precision
                 && (pre.precision == 32 || pre.precision == 64)) {}

    // Order, not thread identity. A host may call PRE and POST of one block on different
    // workers (Live 10 does). What must hold is that the other side's callback for the block
    // before this one has left: PRE of this block before POST closes it, POST of the last
    // block before PRE opens the next. Each side marks its own exit here, with release.
    void leave (bool closing, Word turn) noexcept
    { if (turn) left[closing].store (turn, std::memory_order_release); }
    bool finished (bool closing, Word turn) const noexcept
    { return left[closing].load (std::memory_order_acquire) == turn; }

    // One nonblocking try per callback. Overlap, re-entry or a skipped
    // peer invalidates this object permanently, including the in-flight turn.
    // `joining` is the first turn of a take that carries this window on. Both plug-ins
    // take the new lease on the DAW's window thread, so nobody observes the blocks in
    // between; each endpoint still does (a missing block, a moved position or another
    // format raises its own invalidation), and PRE is silent for the whole pause.
    // The last take may also end between PRE and POST of one such silent block. Nobody
    // closed it, so it is one more block in between, not a skipped peer of this take.
    Edge push (bool closing, const NativeBlockFacts& b, Word worker, bool joining = false) noexcept
    {
        const Word limit = joining ? inFlightGraceNs : 100000000;
        using Why = wait_cause::WindowEdge;
        if (broken.load()) return {};
        if (writing.test_and_set()) return reject (Why::reentry);
        struct Exit { std::atomic_flag& flag; ~Exit() { flag.clear(); } } exit { writing };
        const auto& h = closing ? post : pre;
        if (! bound || ! worker || b.source != 0 || b.wrapper != h.wrapper || b.positionValid != 1
            || b.transport != 1 || b.recording != 1 || b.offline || b.bypass || b.busy
            || b.prepare != h.prepare || b.frames != h.frames || b.rate != h.rate
            || b.channels != h.channels || b.precision != h.precision || ! b.tick)
            return reject (Why::shape);
        if (last && b.tick <= last) return reject (Why::tickBack);
        if ((last && b.tick - last >= limit) || (previous[closing] && b.tick - previous[closing] >= limit))
            return reject (Why::gap);
        if (last && position != b.position) return reject (Why::position);
        const Word begin = closed;
        if (begin > Word (INT64_MAX) - b.frames) return reject (Why::shape);
        Word workerDetail {};
        if (! closing)
        {
            if (opened != closed && ! joining) return reject (Why::sequence);
            if (closed && ! finished (true, closed)) return reject (Why::unfinished);
            // A mark left by an earlier block of the same number (a hand-over reopens the
            // block no POST closed) must not stand for this callback.
            left[0].store (0, std::memory_order_release);
            opened = begin + b.frames;
            preWorker = worker;
            preProcessing = b.processing;
        }
        else
        {
            workerDetail = stoppedDiagnosticWorker (begin, begin + b.frames, opened, worker == preWorker);
            // A host may render a stopped track ahead: POST clears the very block PRE
            // wrote, whenever it is played. One pair turn must still be one kind.
            if (opened != begin + b.frames || ! finished (false, opened) || b.processing != preProcessing)
            {
                reject (opened != begin + b.frames ? Why::sequence
                        : ! finished (false, opened) ? Why::unfinished : Why::processing);
                return { State::unknown, begin, workerDetail };
            }
            left[1].store (0, std::memory_order_release);
            closed = opened;
        }
        if (! last) position = b.position;
        last = b.tick;
        previous[closing] = last;
        if (! first[closing]) first[closing] = last;
        const bool enough = begin >= (h.rate + 1u) / 2u && last - first[closing] >= 500000000;
        if (! closing) preEnough = enough;
        // A PRE may not infer that POST has completed its observation
        // window merely because the first PRE began half a second ago.
        const bool ready = eligible;
        if (closing) eligible = preEnough && enough;
        return broken.load() ? Edge {} : Edge { ready ? State::relative : State::gathering, begin, workerDetail, begin + b.frames };
    }

    bool failed() const noexcept { return broken.load(); }
#if defined (KIRIN_HYPHA_STOPPED_EVIDENCE)
    // Called ONLY after the two endpoints' counted publication is retired,
    // and this window has no successor borrower. Reading these fields live
    // would race the callback; the reader must not acquire writing.
    RelativeQualificationSnapshot retiredEvidence() const noexcept
    {
        return { opened, closed,
                 previous[0] >= first[0] && first[0] ? previous[0] - first[0] : 0,
                 previous[1] >= first[1] && first[1] ? previous[1] - first[1] : 0,
                 position, 0,
                 bound && ! broken.load() && opened == closed,
                 eligible, false, false };
    }
#endif
private:
    Edge reject (wait_cause::WindowEdge why) noexcept
    {
        if (! broken.exchange (true)) wait_cause::windowEdge.store (static_cast<std::uint8_t> (why));
        return {};
    }
    const HostEvidence pre, post;
    const bool bound;
    std::atomic_flag writing = ATOMIC_FLAG_INIT;
    std::atomic<bool> broken { false };
    std::atomic<Word> left[2] {};
    static_assert (std::atomic<Word>::is_always_lock_free);
    Word opened {}, closed {}, preWorker {}, last {}, previous[2] {}, first[2] {};
    std::int64_t position {};
    std::uint8_t preProcessing {};
    bool eligible {}, preEnough {};
};

// PRE opens, POST closes the *observed* interval. A generated sequence number
// may discriminate owners but must never substitute for a render position.
class ProductRenderClock final : public signal_measure::NativeRenderAuthority
{
    const PreparedRun prepared;
    const std::shared_ptr<StoppedPairWindow> relative;
    StoppedPairWindow::Edge edges[2] {};
    std::atomic<bool> joined[2] {}; // this take's first turn of the carried window
    std::int64_t projects[2] {};
    mutable std::atomic<bool> pending[2] {};
    std::atomic<Word> opened {}, closed {}, workerObservation {}, crossed {};
    Word turns[2] {}; // the block this callback pushed; one serial writer & reader per role
    std::atomic<bool> fault {};
    bool drainingClock {};
    Word drainPrepare {}, drainEnd {}, drainTick {};
    std::uint32_t drainFrames {}, drainRate {};
    std::uint8_t recording[2] {}; // one serial writer & reader per role
public:
    explicit ProductRenderClock (const PreparedRun& definition,
                                 std::shared_ptr<StoppedPairWindow> carried = {})
        : prepared (definition),
          relative (definition.pair.pre.host.clockSource == KIRIN_HYPHA_CLOCK_STOPPED_PAIR
                    ? (carried ? std::move (carried) : std::make_shared<StoppedPairWindow> (definition))
                    : nullptr) {}
    // Ownership is passed directly to the validated adjacent node only.
    // Never restart the coordinate at zero between a pilot and its body.
    const auto& stoppedWindow() const noexcept { return relative; }
    Word observedWorkers() const noexcept { return workerObservation.load (std::memory_order_relaxed); }
    Word crossedWorkerBlocks() const noexcept { return crossed.load (std::memory_order_relaxed); }
    // Call when the callback that called accept() is done with its block.
    void leave (bool post) noexcept
    {
        if (relative) relative->leave (post, std::exchange (turns[post], 0));
    }
#if defined (KIRIN_HYPHA_STOPPED_EVIDENCE)
    // The sole control reader must already prove both callbacks have retired.
    // An earlier shared window cannot masquerade as this take's terminal span.
    bool retiredStoppedEvidence (RelativeQualificationSnapshot& out) const noexcept
    {
        if (! relative || relative.use_count() != 1 || fault.load()
            || ! joined[0].load() || ! joined[1].load()) return false;
        out = relative->retiredEvidence();
        const auto tag = observedWorkers();
        const auto frames = prepared.pair.post.host.frames;
        if (edges[0].state != StoppedPairWindow::State::relative
            || edges[1].state != StoppedPairWindow::State::relative
            || edges[0].offset != edges[1].offset
            || edges[1].offset + frames != out.closed) return false;
        out.workerTag = tag;
        out.sameWorker = (tag & 3u) == 1;
        // StoppedPairWindow::push only closes an interval when both its
        // processing kinds match; mismatch permanently poisons the window.
        out.sameProcessing = out.continuous;
        return true;
    }
#endif
    bool gathering (bool post) const noexcept
    {
        return relative && ! fault.load() && ! relative->failed()
            && edges[post].state == StoppedPairWindow::State::gathering;
    }
    bool accept (bool post, const NativeBlockFacts& b) noexcept
    {
        const auto& host = (post ? prepared.pair.post : prepared.pair.pre).host;
        recording[post] = b.recording;
        if (relative)
        {
            turns[post] = 0;
            pending[post].store (false);
            if (fault.load() || host.clockSource != KIRIN_HYPHA_CLOCK_STOPPED_PAIR) return fail();
            if (post && ! joined[0].load())
            {
                // The lease was completed between PRE and POST of one block.
                edges[1] = { StoppedPairWindow::State::gathering };
                return ! relative->failed() || fail();
            }
            edges[post] = relative->push (post, b, live_compare::callbackThread(), ! joined[post].load());
            joined[post].store (true);
            turns[post] = edges[post].turn;
            // This belongs to the exact ProductRenderClock take, not the
            // relative interval object carried forward to later takes.
            const auto detail = edges[post].workerEvidence;
            if (post && (detail & 3u) == 2) crossed.fetch_add (1, std::memory_order_relaxed);
            const auto seen = workerObservation.load (std::memory_order_relaxed); // POST alone writes
            if (post && detail && (! seen || ((detail & 3u) == 2 && (seen & 3u) != 2)))
                workerObservation.store (detail, std::memory_order_relaxed); // the first different block stays
            if (edges[post].state == StoppedPairWindow::State::unknown) return fail();
            projects[post] = b.position;
            pending[post].store (edges[post].state == StoppedPairWindow::State::relative);
            return true;
        }
        if (! host.clockSource || host.clockSource > 3) return fail();
        if (post)
        {
            // A revoked POST can establish fresh render continuity solely
            // for a quiet-release request. It cannot re-arm the old PRE.
            const bool usable = b.positionValid && b.source == host.clockSource && b.prepare
                && b.frames > 0 && b.frames <= 4096 && b.rate >= 8000 && b.rate <= 384000
                && b.channels == host.channels && b.precision == host.precision && b.wrapper == host.wrapper
                && b.render >= 0 && b.render <= INT64_MAX - b.frames && (b.transport == 1 || b.transport == 2)
                && b.recording == 1 && ! b.bypass && ! b.offline && ! b.busy;
            drainingClock = usable && drainPrepare == b.prepare && drainTick && b.tick > drainTick
                && drainFrames == b.frames && drainRate == b.rate
                && drainEnd == static_cast<Word> (b.render);
            drainFrames = usable ? b.frames : 0;
            drainRate = usable ? b.rate : 0;
            drainPrepare = usable ? b.prepare : 0;
            drainEnd = usable ? static_cast<Word> (b.render) + b.frames : 0;
            drainTick = usable ? b.tick : 0;
        }
        if (fault.load() || ! b.positionValid || b.source != host.clockSource || b.prepare != host.prepare
            || b.frames != host.frames || b.rate != host.rate || b.channels != host.channels
            || b.precision != host.precision || b.wrapper != host.wrapper || b.render < 0
            || b.render > INT64_MAX - b.frames || b.transport != 1 || b.recording != 1
            || b.bypass || b.offline || b.busy) return fail();
        const auto begin = static_cast<Word> (b.render), end = begin + b.frames;
        const auto a = opened.load(), z = closed.load();
        if (! post)
        {
            if (a != z || (z && z != begin)) return fail();
            opened.store (end);
        }
        else
        {
            if (! a && ! z) return true; // first render can straddle publication
            if (a != end || (z && z != begin)) return fail();
            closed.store (end);
        }
        return true;
    }
    // The block on the clock this take is bound to. A stopped host may give no render stamp at
    // all (REAPER); the pair's own count then names the one block PRE opened and POST closed.
    NativeBlockFacts onTakeClock (bool post, NativeBlockFacts b) const noexcept
    {
        if (! relative) return b;
        const auto& edge = edges[post];
        const bool counted = edge.state == StoppedPairWindow::State::relative;
        b.render = counted ? static_cast<std::int64_t> (edge.offset) : 0;
        b.source = counted ? KIRIN_HYPHA_CLOCK_STOPPED_PAIR : 0;
        return b;
    }
    bool observe (bool post, const HostProcessClock& clock, Facts& f) const noexcept override
    {
        const auto recordingOnly = [&] {
            if (! post || ! fault.load() || recording[1] != 1) return false;
            f = {}; // Not a native clock, epoch, position or an admission observation.
            f.recording = 1;
            return true;
        };
        if (relative)
        {
            if (! pending[post].exchange (false) || fault.load() || relative->failed()
                || clock.auxiliary.valid || clock.playing || ! clock.hasPosition
                || clock.clockSource != KIRIN_HYPHA_CLOCK_PROJECT_TIMELINE
                || clock.positionSamples != projects[post]) return recordingOnly();
            f.clockId = prepared.pair.clock;
            f.epoch = prepared.preparation;
            f.position = static_cast<std::int64_t> (edges[post].offset);
            f.source = KIRIN_HYPHA_CLOCK_STOPPED_PAIR;
            f.recording = recording[post];
            return true;
        }
        if (! clock.auxiliary.valid || (fault.load() && (! post || ! drainingClock))) return recordingOnly();
        f.clockId = prepared.pair.clock;
        f.epoch = fault.load() && post ? drainPrepare : prepared.preparation;
        f.position = clock.auxiliary.samples;
        f.source = KIRIN_HYPHA_CLOCK_AUDIO_RENDER_TIMELINE;
        f.recording = recording[post];
        return true;
    }
private:
    bool fail() noexcept { fault.store (true); return false; }
};
}
