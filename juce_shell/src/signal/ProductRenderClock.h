#pragma once
#include "ProductSignalApi.h"
#include "../HyphaSignalNativeCallback.h"
namespace hypha::signal_product
{
// PRE opens, POST closes the *observed* interval. A generated sequence number
// may discriminate owners but must never substitute for a render position.
class ProductRenderClock final : public signal_measure::NativeRenderAuthority
{
    const PreparedRun prepared;
    std::atomic<Word> opened {}, closed {};
    std::atomic<bool> fault {};
    bool drainingClock {};
    Word drainPrepare {}, drainEnd {}, drainTick {};
    std::uint8_t recording[2] {}; // one serial writer & reader per role
public:
    explicit ProductRenderClock (const PreparedRun& definition) : prepared (definition) {}
    bool accept (bool post, const NativeBlockFacts& b) noexcept
    {
        const auto& host = (post ? prepared.pair.post : prepared.pair.pre).host;
        recording[post] = b.recording;
        if (post)
        {
            // A revoked POST can establish fresh render continuity solely
            // for a quiet-release request. It cannot re-arm the old PRE.
            const bool usable = b.positionValid && b.source == host.clockSource && b.prepare
                && b.frames == host.frames && b.rate == host.rate && b.channels == host.channels
                && b.precision == host.precision && b.wrapper == host.wrapper
                && b.render >= 0 && b.render <= INT64_MAX - b.frames && b.transport == 1
                && b.recording == 1 && ! b.bypass && ! b.offline && ! b.busy;
            drainingClock = usable && drainPrepare == b.prepare && drainTick && b.tick > drainTick
                && drainEnd == static_cast<Word> (b.render);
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
        if (! clock.auxiliary.valid || (fault.load() && (! post || ! drainingClock))) return false;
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
