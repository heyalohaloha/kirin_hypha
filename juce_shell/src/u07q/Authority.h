#pragma once
#include "Calls.h"
#include "../HyphaSignalNativeCallback.h"

namespace hypha::u07q
{
// Called synchronously on the same serial callback as readHostProcessClock.
// A valid transport report is required separately from an auxiliary timestamp.
class Authority final : public signal_measure::NativeRenderAuthority
{
public:
    Authority (bool side, Word id, Word generation, Format observed,
               std::shared_ptr<Run> shared, const std::atomic<bool>& record,
               const std::atomic<bool>& transport)
        : isPost (side), clockId (id), epoch (generation), expected (observed),
          pin (std::move (shared)), run (*pin), recording (record), reported (transport) {}

   #if defined (KIRIN_HYPHA_U07Q)
    bool qualificationFence() const noexcept override
    {
        return run.needsInterruptedTail() || run.interruptedTail.pairLost.load();
    }

    bool permitsQualificationPass (Word time) const noexcept override
    {
        return isPost && ! run.releasedAt.load() && run.interruptedTail.canPass (time);
    }
   #endif

    bool observe (bool post, const HostProcessClock& clock, Facts& out) const noexcept override
    {
        // After quiet release POST no longer calls observe. A further PRE
        // callback before control reclamation must not open a new interval.
        if (run.releasedAt.load() || run.interruptedTail.pairLost.load()) return false;
        if (post != isPost || ! reported.load (std::memory_order_acquire))
        { run.abort(); return false; }
        // A revoked run may only furnish fresh facts for POST quiet release.
        if (run.relative.ticket)
        {
            const bool valid = run.relative.ticket == run.binding.run && run.relative.qualified.load()
                && clockId == run.binding.plan && epoch == run.binding.preparation && (post || ! run.failed.load());
            const bool tail = run.needsInterruptedTail();
            const bool stamped = valid && (tail
                ? post && run.interruptedTail.take (clock.callbackNanos, out.position)
                : run.relative.stamps[post ? 1 : 0].take (clock.callbackNanos, out.position));
            if (! stamped)
            { run.abort(); return false; }
           #if defined (KIRIN_HYPHA_U07Q)
            // Token for the *old* Rust POST admission, not the live epoch.
            // It can only drain the already-held old POST. The four actual
            // callback epochs have independently qualified this fresh block.
            if (tail) out.releasePrepareEpoch = expected.epoch;
           #endif
            out.source = KIRIN_HYPHA_CLOCK_STOPPED_PAIR;
        }
        else
        {
            if (! nativeClock (clock, expected)
                || (run.failed.load() ? ! post : ! run.clock.observe (post, clock, expected)))
            { run.abort(); return false; }
            out.position = clock.auxiliary.samples;
            out.source = KIRIN_HYPHA_CLOCK_AUDIO_RENDER_TIMELINE;
        }
        out.clockId = clockId;
        out.epoch = epoch;
        out.recording = recording.load (std::memory_order_acquire) ? 2 : 1;
        return true;
    }
private:
    bool isPost;
    Word clockId, epoch;
    Format expected;
    std::shared_ptr<Run> pin;
    Run& run;
    const std::atomic<bool>& recording;
    const std::atomic<bool>& reported;
};
}

#if defined (KIRIN_HYPHA_U07Q)
namespace hypha::signal_measure
{
// Only the original serial PRE callback may return the old Rust PRE.
// Native suspend/reprepare/revocation and replacement render instances
// alone must never count as a stop receipt.
inline void NativeCallback::acknowledgeInterruptedPre() noexcept
{
    commands.withRealtime ([] (NativeCommand& command) {
        if (! command.postSide && command.pre != nullptr && ! command.finished.load()
            && command.lifetime->publishedTogether.load (std::memory_order_acquire))
        {
            command.publishPreReadout (0);
            command.lifetime->detached.store (true, std::memory_order_seq_cst);
            command.nativeReceipts->revoke (native_receipts::Producer::pre, command.receiptWriter);
            kirin_hypha_signal_pre_rt_invalidate (command.pre);
        }
    });
}

inline bool NativeCallback::ownsQualificationRelease (const KirinSignalTrialOwner* owner, std::uint64_t run,
                                                       std::uint64_t generation) noexcept
{
    auto trial = commands.borrowControl();
    return owner && run && generation && trial != nullptr && trial->postSide
        && trial->uiGeneration == generation && trial->receiptBinding.run == run
        && trial->lifetime->owner.get() == owner
        && trial->lifetime->publishedTogether.load (std::memory_order_acquire);
}

inline bool NativeCallback::qualifyReleaseKey (const NativeRenderAuthority::Facts& render, bool oldPostFence,
                                                KirinSignalRtFacts& facts) noexcept
{
    if (render.releasePrepareEpoch == 0) return true;
    if (! oldPostFence) return false;
    // Re-use only the admission key of the existing POST tail. Actual
    // rate, geometry, transport and arm state have not been substituted.
    facts.prepare_epoch = render.releasePrepareEpoch;
    return true;
}

inline bool NativeCallback::holdQualificationFence (const NativeCommand& command,
                                                     const NativeRenderAuthority::Facts& render,
                                                     std::uint64_t time) noexcept
{
    // A provider returning passive cannot clear the fence after the
    // next actual POST has lost the fresh interrupted-release facts.
    return command.renderAuthority->qualificationFence()
        && (render.releasePrepareEpoch == 0 || ! command.renderAuthority->permitsQualificationPass (time));
}
}
#endif
