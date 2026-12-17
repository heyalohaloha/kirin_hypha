#pragma once
#include "ProductSignalApi.h"
#include "../HyphaSignalNativeCallback.h"
#include "../live_compare/LiveCompareChainTiming.h"
namespace hypha::signal_product
{
// A pair-local coordinate, NOT an audio render stamp. It carries no host
// stamp; NativeRenderAuthority::observe must use the dedicated pair tag.
// Only a measured first sync mark can establish a sample origin. Every
// preparation starts a new interval, regardless of the project position.
class StoppedPairWindow final
{
public:
    enum class State : std::uint8_t { gathering, relative, unknown };
    struct Edge { State state { State::unknown }; Word offset {}; };

    explicit StoppedPairWindow (const PreparedRun& definition) noexcept
        : pre (definition.pair.pre.host), post (definition.pair.post.host),
          bound (definition.preparation && definition.pair.generation && definition.pair.clock
                 && definition.pair.run && definition.pair.take && definition.pair.plan
                 && ! definition.pair.pre.post && definition.pair.post.post == 1
                 && pre.wrapper == 2 && post.wrapper == 2 && pre.prepare && post.prepare
                 && pre.clockSource == KIRIN_HYPHA_CLOCK_STOPPED_PAIR
                 && post.clockSource == KIRIN_HYPHA_CLOCK_STOPPED_PAIR && pre.clockEpoch && post.clockEpoch
                 && pre.rate == post.rate
                 && pre.rate >= 8000 && pre.rate <= 384000 && pre.frames == post.frames
                 && pre.frames && pre.frames <= 4096 && pre.channels == post.channels
                 && (pre.channels == 1 || pre.channels == 2) && pre.precision == post.precision
                 && (pre.precision == 32 || pre.precision == 64)) {}

    // One nonblocking try per callback. Overlap, re-entry or a skipped
    // peer invalidates this object permanently, including the in-flight turn.
    Edge push (bool closing, const NativeBlockFacts& b, Word worker) noexcept
    {
        if (broken.load() || writing.test_and_set()) return reject();
        struct Exit { std::atomic_flag& flag; ~Exit() { flag.clear(); } } exit { writing };
        const auto& h = closing ? post : pre;
        if (! bound || ! worker || b.source != 0 || b.wrapper != 2 || b.positionValid != 1
            || b.transport != 1 || b.recording != 1 || b.offline || b.bypass || b.busy
            || b.prepare != h.prepare || b.frames != h.frames || b.rate != h.rate
            || b.channels != h.channels || b.precision != h.precision || ! b.tick
            || (last && (b.tick <= last || b.tick - last >= 100000000 || position != b.position))
            || (previous[closing] && b.tick - previous[closing] >= 100000000))
            return reject();
        const Word begin = closed;
        if (begin > Word (INT64_MAX) - b.frames) return reject();
        if (! closing)
        {
            if (opened != closed) return reject();
            opened = begin + b.frames;
            preWorker = worker;
        }
        else
        {
            if (opened != begin + b.frames || worker != preWorker) return reject();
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
        return broken.load() ? Edge {} : Edge { ready ? State::relative : State::gathering, begin };
    }

    bool failed() const noexcept { return broken.load(); }
private:
    Edge reject() noexcept { broken.store (true); return {}; }
    const HostEvidence pre, post;
    const bool bound;
    std::atomic_flag writing = ATOMIC_FLAG_INIT;
    std::atomic<bool> broken { false };
    Word opened {}, closed {}, preWorker {}, last {}, previous[2] {}, first[2] {};
    std::int64_t position {};
    bool eligible {}, preEnough {};
};

// PRE opens, POST closes the *observed* interval. A generated sequence number
// may discriminate owners but must never substitute for a render position.
class ProductRenderClock final : public signal_measure::NativeRenderAuthority
{
    const PreparedRun prepared;
    const std::shared_ptr<StoppedPairWindow> relative;
    StoppedPairWindow::Edge edges[2] {};
    std::int64_t projects[2] {};
    mutable std::atomic<bool> pending[2] {};
    std::atomic<Word> opened {}, closed {};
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
            pending[post].store (false);
            if (fault.load() || host.clockSource != KIRIN_HYPHA_CLOCK_STOPPED_PAIR) return fail();
            edges[post] = relative->push (post, b, live_compare::callbackThread());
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
