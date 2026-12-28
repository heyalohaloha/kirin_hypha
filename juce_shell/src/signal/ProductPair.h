#pragma once
#include "ProductRenderClock.h"
#include "../HyphaThreadName.h"
#if defined (KIRIN_HYPHA_STOPPED_EVIDENCE)
 #include "ProductStoppedEvidence.h"
#endif
#include "ProductBlockMessage.h"
#include "ProductAdmissionDiag.h"
#include "ProductFile.h"
#include "ProductLoadWindow.h"
#include "StoppedMeasurementScope.h"
#include "ProductPeerDiag.h"
#include "ProductWaitCause.h"
#include "ProductEvidenceGrace.h"
#include "ProductStageMailbox.h"
#include "ProductPairCalls.h"
#include <new>
#include "ConfirmedDeviceBuffer.h"
#include "CallbackFresh.h"
#include "../live_compare/CallbackWallClock.h"
#include <array>
#include <memory>
#include <thread>
#include <chrono>
#include <mutex>
#if defined (KIRIN_HYPHA_TEST_WALL_CLOCK)
 #include <cstdio>
 #include <cstdlib>
#endif

namespace hypha::signal_product
{
extern "C" {
    struct KirinMeasureCancelToken;
    KirinMeasureCancelToken* kirin_hypha_stage_cancel_create();
    void kirin_hypha_stage_cancel_set(KirinMeasureCancelToken*,std::uint8_t);
    void kirin_hypha_stage_cancel_destroy(KirinMeasureCancelToken*);
    KirinSignalTrialOwner* kirin_hypha_product_next_cancelable(KirinSignalTrialOwner*,const PreparedRun*,std::uint32_t,std::uint8_t,const KirinMeasureCancelToken*);
}

namespace receipts = signal_measure::native_receipts;
using WaitCause = wait_cause::Cause;
// This class exists only inside POST. Both PRE and POST audio entry points
// borrow the same instance through the registry's counted publication.
class ProductPair final
{
    std::shared_ptr<signal_measure::NativeTrialLifetime> lifetime;
    std::shared_ptr<ProductRenderClock> clock;
    std::shared_ptr<receipts::Exchange> exchange;
    signal_measure::NativeCallback sides[2];
    std::atomic<bool> retiring {}, acquired[2] {}, entered[2] {};
    std::atomic<bool> drainExit {};
    std::thread receiptReader;
    std::mutex ownerService; // never acquired by render
    std::atomic<bool> postGone {}, preGone {}, workerBusy {}, workerExited {};
    bool forcedPreStop {};
    std::atomic<Word> postGoneAt {};
    std::atomic<bool> nativeStopServiced {};
#if defined (KIRIN_HYPHA_TEST_WALL_CLOCK)
    bool testDelayedStage {}; // reader writes, destructor reads after join
    bool testHeldStage {}; // reader only
#endif
    std::atomic<Word> pressSequence {};
    Word readySince {}, readyLast {};
    Word continuityBoundary {}, lastVerifiedBoundary {};
    std::atomic<bool> chainSounds {};
    // One ProductPair per issued take; only the serialized PRE callback owns this timestamp.
    Word firstSentTick {};
    static constexpr Word takeOutputLimit = 23000000000ULL;
    std::atomic<Word> ticks[2] {}, widest[2] {};
    std::atomic<std::int64_t> positions[2] {};
    bool freshCallbacks (Word now) const noexcept { return callbacksFresh (ticks, now); }
    Word oldestCallbackMs (Word now) const noexcept
    { return wait_cause::ageMs (now, juce::jmin (ticks[0].load(), ticks[1].load())); }
    WitnessObservation requiredObservation() const noexcept
    { return witnesses.expected(); }
    // Registry control path only. Preserve the reason across owner
    // retirement without treating a new offer as the old command.
    WitnessObservation trip {}, previousTrip {};
    // Callers hold ownerService. Judges Hyphas that appeared during the run.
    void settleLate() noexcept
    {
        if (witnesses.late.empty() || ! action) return;
        const auto first = action->firstSound.load(); // PRE stores the last one first
        bank.settle (witnesses, first, action->lastSound.load());
    }
    // The device-buffer confirmation this pair stands on (0: the host reports its own).
    const Word choice;
    bool choiceReplaced() const noexcept { return choice && choice != confirmed_buffer::published.load(); }
    bool currentWitness (Word now) noexcept
    {
        settleLate();
        const auto status = bank.current (witnesses, now);
        if (status == requiredObservation()) return true;
        trip = status == WitnessObservation::heard ? status : WitnessObservation::invalid;
        noteWitnessTrip (now);
        return false;
    }
    void noteWitnessTrip (Word now) const
    { if (const auto d = bank.diagnose (witnesses, now)) witnessLatch.note (*d, now); }
    bool continuous (Word until) noexcept
    {
        const auto now = live_compare::callbackWallNanos();
        if (until && bank.observation (witnesses, until - 1, until, now) == requiredObservation()) return true;
        trip = bank.current (witnesses, now) == WitnessObservation::heard
            ? WitnessObservation::heard : WitnessObservation::invalid;
        noteWitnessTrip (now);
        return false;
    }
    // One cancellation chain per press. The next offer also checks its predecessor.
    ProductLoadWindow timing;
    struct SharedStopReason final {
        std::atomic<std::uint8_t> cause{};
        std::uint8_t first(std::uint8_t requested) noexcept {
            std::uint8_t empty=0;
            cause.compare_exchange_strong(empty,requested,std::memory_order_acq_rel);
            return cause.load(std::memory_order_acquire);
        }
    };
    struct ActionChain {
        const Word id;
        std::atomic<bool> closed {};
        std::shared_ptr<SharedStopReason> firstStop = std::make_shared<SharedStopReason>();
        LoadSummary currentLoad {}; // never read or written on RT
        std::atomic<Word> firstSound {}, lastSound {}; // PRE wrote its test signal
        explicit ActionChain (Word run) : id (run) {}
    };
    std::shared_ptr<ActionChain> action;
    std::shared_ptr<SharedStopReason> predecessorStop;
    bool predecessorCurrent() const noexcept { return ! predecessorStop || ! predecessorStop->cause.load (std::memory_order_acquire); }
    const WitnessBank& bank;
    WitnessBank::Group witnesses; // control lease or exclusive receiptReader, never RT mutation
public:
    const PreparedRun prepared;
    const Word preToken, postToken;
    const std::uint32_t index;
    ProductPair (PreparedRun r, Word pre, Word post, std::uint32_t slot,
                 const WitnessBank& source, WitnessBank::Group group)
        : choice (confirmed_buffer::relied (r.pair.pre.host, r.pair.post.host)),
          bank (source), witnesses (std::move (group)), prepared (r),
          preToken (pre), postToken (post), index (slot) {}
    ProductPair (const ProductPair&) = delete;
    ProductPair& operator= (const ProductPair&) = delete;
    ~ProductPair()
    {
        stage.cancel();
        kirin_hypha_stage_cancel_set(stageCancel.get(),1);
        drainExit.store (true);
        if (receiptReader.joinable()) receiptReader.join();
#if defined (KIRIN_HYPHA_STOPPED_EVIDENCE)
        // RtPublicationSlot destroys retired storage only with zero counted
        // readers. A successor sharing the window makes evidence unavailable.
        if (clock && prepared.pair.pre.host.clockSource == KIRIN_HYPHA_CLOCK_STOPPED_PAIR)
        {
            RelativeQualificationSnapshot snapshot {};
            const bool retired = retiring.load() && lifetime && lifetime->reclaimed.load()
                && ! entered[0].load() && ! entered[1].load() && ! sides[1].ownsPostOutput();
            const bool observed = retired && clock->retiredStoppedEvidence (snapshot);
            stopped_evidence::enqueue (prepared, snapshot, retired, observed);
        }
#endif
#if defined (KIRIN_HYPHA_TEST_WALL_CLOCK)
        if(testDelayedStage) stageDelayJoinedForTest.store(true);
#endif
    }
    Word actionId() const noexcept { return action->id; }
    bool sameAction (const EndpointLease& l) const noexcept
    { return owns (l.serial) && l.action != 0 && l.action == actionId(); }
    bool prepareBoth (std::shared_ptr<KirinSignalTrialOwner> owner, std::shared_ptr<ActionChain> previous = {},
                      std::shared_ptr<StoppedPairWindow> carried = {})
    {
        if (! owner) return false;
        const auto& p = prepared.pair;
        lifetime = std::make_shared<signal_measure::NativeTrialLifetime>();
        lifetime->owner = std::move (owner);
        pressSequence = kirin_hypha_product_continuation (lifetime->owner.get());
        if (previous) predecessorStop = previous->firstStop;
        if (pressSequence) armWitness(); // a level the press already covers: its PRE may sound unasked
        action = pressSequence ? std::move (previous) : std::make_shared<ActionChain> (p.run);
        if (! action || action->closed.load() || ! predecessorCurrent()) return false;
        clock = std::make_shared<ProductRenderClock> (prepared, std::move (carried));
        const receipts::Binding b { p.plan, prepared.preparation, p.generation, p.run,
                                    p.clock, prepared.preparation };
        exchange = std::make_shared<receipts::Exchange> (p.pre.process, b);
        if (! exchange->claim (receipts::Producer::pre, preToken, p.pre.process, b)
            || ! exchange->claim (receipts::Producer::post, postToken, p.post.process, b)) return false;
        for (unsigned i = 0; i < 2; ++i)
        {
            auto c = std::make_unique<signal_measure::NativeCommand>();
            c->lifetime = lifetime;
            c->renderAuthority = clock;
            const auto& h = (i ? p.post : p.pre).host;
            c->expectedHost = { juce::String::fromUTF8 (h.os), juce::String::fromUTF8 (h.arch),
                                juce::String::fromUTF8 (h.executable), juce::String::fromUTF8 (h.version) };
            c->postSide = i == 1;
            c->plan = b.plan; c->preparation = b.preparation; c->exactPair = b.pair;
            c->nativeReceipts = exchange; c->receiptBinding = b;
            c->receiptWriter = i ? postToken : preToken;
            c->confirmedBufferFrames = h.buffer;
            if (! sides[i].publishPrepared (std::move (c), h.wrapper == 3)) return false;
        }
        // No UI timer dependency for receipt consumption. Discontinuities are
        // terminal. The queue reader has no control authority and cannot start.
        receiptReader = std::thread ([this] { ::hypha::nameThisThread ("hypha-pair-rcpt");
            while (! drainExit.load() || stage.phase() == StageMailbox<StageResult>::Phase::discard)
            {
                if (runStage()) { std::this_thread::sleep_for (std::chrono::milliseconds (1)); continue; }
                receipts::Receipt lastPre;
                for (unsigned side = 0; side != 2; ++side)
                {
                    if (side == 0 && ! live()) continue;
                    for (int n = 0; n < 64; ++n)
                    {
                        receipts::Receipt r;
                        const auto read = sides[side].nextPeerObservation (r);
                        if (read == receipts::Cursor::Read::discontinuity) { lastPre = {}; revoke (WaitCause::receiptGap); }
                        if (read != receipts::Cursor::Read::observation) break;
                        if (side == 1 && r.event == receipts::Event::preWrote && r.run == prepared.pair.run)
                            lastPre = r;
                    }
                }
                {
                    // Short work keeps the lock, so a press or a service waits for it
                    // instead of being refused. Only a long stage runs without the lock.
                    std::lock_guard<std::mutex> lock (ownerService);
                    drainLate(); // often enough that no later sound hides an earlier one
#if defined (KIRIN_HYPHA_TEST_WALL_CLOCK)
                    if (const auto hold = readerHoldForTestMs.exchange (0))
                    {
                        readerHoldEnteredForTest.store (true);
                        std::this_thread::sleep_for (std::chrono::milliseconds (hold));
                    }
#endif
                    if (! retiring.load() && lastPre.written)
                        kirin_hypha_signal_native_pre_end (lifetime->owner.get(), lastPre.plan, lastPre.preparation,
                            lastPre.pair, lastPre.run, lastPre.clock, lastPre.epoch, lastPre.position + lastPre.written);
                    if (lifetime->detached.load()) applyNativeStopOnce();
                    if (! retiring.load() && lifetime->publishedTogether.load())
                        sides[1].serviceOwner();
                }
                std::this_thread::sleep_for (std::chrono::milliseconds (1));
            }
            {
                // A pair retired while its stage ran still owes Rust the user's Stop.
                std::lock_guard<std::mutex> lock (ownerService);
                if (lifetime->detached.load()) applyNativeStopOnce();
            }
#if defined (KIRIN_HYPHA_TEST_WALL_CLOCK)
            if (testHeldStage) stageHeldReaderForTest.leaves();
#endif
            workerExited.store (true);
        });
        return true;
    }
    // Only from the POST registry under its control lock. A qualification
    // never crosses a detach, a discontinuous observation or a topology edit.
    void bindPreviousTrip (WitnessObservation reason) noexcept { previousTrip = reason; }
    WitnessObservation terminalTrip() const noexcept
    { const auto rt = lapsed.load(); return rt ? static_cast<WitnessObservation> (rt) : trip; }
    void bindContinuity (Word boundary) noexcept { continuityBoundary = boundary; }
    const WitnessBank::Epochs& proofEpochs() const noexcept { return witnesses.epochs; }
    Word verifiedThrough() const noexcept { return lastVerifiedBoundary; }
    bool requiresWitness (Word serial) const noexcept
    {
        for (const auto& observer : witnesses.observed)
            if (observer.second == serial) return true;
        return false;
    }
    // Only from the POST registry, after it installed the new endpoint's observer.
    void admit (const EndpointIdentity& fresh, WitnessBank::Key key) noexcept
    {
        const auto& p = prepared.pair;
        if (requiresRequalification (p.pre, p.post, fresh)) { notePeer (peer_diag::Path::admit, fresh); revoke (WaitCause::peersChanged); return; }
        if (! fresh.post && std::strcmp (fresh.project, p.pre.project)
            && std::strcmp (fresh.project, p.post.project)) return;
        if (! enqueueLate (key, live_compare::callbackWallNanos()))
        { notePeer (peer_diag::Path::lateFull, fresh); revoke (WaitCause::peersChanged); }
    }
    // Local diagnostic: which way another Hypha changed what this pair watches.
    void notePeer (peer_diag::Path path, const EndpointIdentity& other) const noexcept
    {
        peer_diag::Note note;
        note.path = path; note.post = other.post != 0; note.route = static_cast<std::uint8_t> (other.route);
        note.sameProject = ! std::strcmp (other.project, prepared.pair.pre.project)
                        || ! std::strcmp (other.project, prepared.pair.post.project);
        peer_diag::book.add (note);
    }
    bool owns (Word serial) const noexcept { return serial == preToken || serial == postToken; }
    bool matches (const EndpointLease& l) const noexcept
    {
        return sameAction (l) && l.run == prepared.pair.run && l.slot == index;
    }
    bool live() const noexcept { return lifetime->publishedTogether.load() && ! lifetime->detached.load() && ! action->closed.load() && predecessorCurrent(); }
    bool ownerCurrent (Word now) const noexcept { return live() && freshCallbacks (now); }
    bool publishBoth (Word serial) noexcept
    {
        if (! owns (serial) || action->closed.load() || lifetime->detached.load() || retiring.load() || ! predecessorCurrent()) return false;
        acquired[serial == postToken].store (true);
        if (acquired[0].load() && acquired[1].load())
            lifetime->publishedTogether.store (true);
        return ! action->closed.load() && ! lifetime->detached.load() && predecessorCurrent();
    }
    // The first cause of a withdrawal is kept for the local diagnostic.
    // The native side may have detached first; that reason is the earlier one.
    void noteEnd (WaitCause why) noexcept
    {
        if (const auto native = lifetime->endCause.load()) why = static_cast<WaitCause> (native);
        wait_cause::endBook.note (action->id, why, widestCallbackMs());
    }
    void noteRustEnd() noexcept
    {
        noteEnd (WaitCause::none); // native first
        wait_cause::endBook.note (action->id,
            static_cast<WaitCause> (kirin_hypha_signal_trial_end_cause (lifetime->owner.get())), widestCallbackMs(),
            kirin_hypha_signal_trial_missing_return (lifetime->owner.get()));
    }
    void revoke (WaitCause why, Word ms = 0) noexcept
    {
        if (predecessorStop) if (const auto earlier = predecessorStop->cause.load (std::memory_order_acquire)) why = static_cast<WaitCause> (earlier);
        // Preserve the native first reason when it already exists; the shared
        // action latch is the handoff owner, not a change to POST hold state.
        if(const auto native=lifetime->endCause.load(std::memory_order_acquire)) why=static_cast<WaitCause>(native);
        if(why==WaitCause::none)why=WaitCause::detached;
        const auto first=static_cast<WaitCause>(action->firstStop->first(static_cast<std::uint8_t>(why)));
        lifetime->detach(first);
        if (! action->closed.exchange (true))
        {
            wait_cause::registryLatch.note (first, ms);
            noteEnd (first);
        }
        stage.cancel();
        kirin_hypha_stage_cancel_set(stageCancel.get(),1);
    }
    // Immediate RT-visible revoke. Rust applies the first-cause Stop when the
    // exclusive owner next services; the GUI never borrows a busy Rust owner.
    void applyNativeStopOnce() noexcept
    {
        if (!lifetime->detached.load() || nativeStopServiced.exchange(true))return;
        const auto cause=lifetime->endCause.load(std::memory_order_acquire);
        if(cause==static_cast<std::uint8_t>(WaitCause::userStop))
            kirin_hypha_signal_trial_user_stop(lifetime->owner.get());
        else kirin_hypha_signal_trial_stop(lifetime->owner.get());
    }
    void userStop() noexcept
    {
        revoke(WaitCause::userStop);
        std::unique_lock<std::mutex> lock(ownerService,std::try_to_lock);
        if(lock && !stageOwnsPair())applyNativeStopOnce();
    }
    void userStopLocked() noexcept { revoke(WaitCause::userStop); applyNativeStopOnce(); }
    void detach (Word serial) noexcept
    {
        if (serial == postToken && ! postGone) { postGone = true; postGoneAt = live_compare::callbackWallNanos(); }
        if (serial == preToken) preGone = true;
        revoke (WaitCause::detached);
    }
#include "ProductPairService.h"
    bool readResultUnlocked (NativeResult& out, FilePart& file, SignalFile& signal,std::unique_ptr<NativeDenseSweep>& dense)
    {
        if (! retiring.load() || ! live() || ! lifetime->reclaimed.load() || preGone || postGone
            || sides[1].ownsPostOutput() || ! kirin_hypha_product_result (lifetime->owner.get(), &out, sizeof (out))) return false;
        if(out.kind==13&&out.session){
            std::unique_ptr<NativeDenseSweep> next(new(std::nothrow) NativeDenseSweep);
            if(next&&kirin_hypha_product_dense_sweep(lifetime->owner.get(),next.get(),1,sizeof(*next)))dense=std::move(next);
        }
        if (out.session) file.reset (kirin_hypha_auto_take_part (lifetime->owner.get()));
        // Rust alone decides whether this reading has a value that can be saved.
        else signal.reset (kirin_hypha_signal_file_copy (lifetime->owner.get()));
        return true;
    }
#include "ProductPairArmed.h"
#include "ProductPairNextStage.h"
#include "ProductPairStage.h"
#include "ProductPairControl.h"
    void preCallbackFinished (const EndpointLease& l, const NativeBlockFacts& f) noexcept
    {
        if (matches (l) && l.serial == preToken && live() && ! retiring.load()) timing.finish (clock->onTakeClock (false, f));
    }
    template <typename Sample>
    std::uint32_t render (const EndpointLease& l, const NativeBlockFacts& f, Sample* a, Sample* b) noexcept
    {
        if (! matches (l) || ! lifetime->publishedTogether.load()) return passive;
        const bool returning = retiring.load();
        if (returning && (! live() || ! lifetime->reclaimed.load())) return passive;
        const bool post = l.serial == postToken;
        bool free = false;
        if (! entered[post].compare_exchange_strong (free, true))
        { revoke (WaitCause::reentry); return post ? muted : revoked; }
        struct Exit { std::atomic<bool>& flag; ~Exit() { flag.store (false); } } exit { entered[post] };
        if (post && f.released) sides[1].endPostCommand();
        if (! a || ! f.frames || f.frames > 4096 || f.precision != sizeof (Sample) * 8
            || ! f.channels || f.channels > 2 || (f.channels == 2 && (! b || b == a)))
        {
            revoke (WaitCause::blockShape);
            if (! post || f.offline) return revoked;
            const auto released = sides[1].releaseWithoutAudio (f.frames);
            return (released.postCleared ? muted : revoked) | released.release;
        }
        if (choiceReplaced()) revoke (WaitCause::hostChanged); // one read; nothing is written from this block
        const auto prior = ticks[post].exchange (f.tick);
        if (prior && f.tick > prior && f.tick - prior > widest[post].load()) widest[post].store (f.tick - prior);
        const auto position = positions[post].exchange (f.position);
        // While a returned pair waits for its successor, retain the
        // real timeline; missing a callback here must not be papered over.
        if (returning)
        {
            if (! prior || prior >= f.tick || f.tick - prior >= 100000000 || position != f.position)
                revoke (WaitCause::observingGap, wait_cause::ageMs (f.tick, prior));
            if (! post)
                for (std::uint32_t i = 0; i < f.frames; ++i)
                    if (! std::isfinite (a[i]) || std::abs (a[i]) >= 1.0e-6
                        || (f.channels == 2 && (! std::isfinite (b[i]) || std::abs (b[i]) >= 1.0e-6)))
                    { revoke (WaitCause::observingInput); break; }
        }
        // Destroyed before `entered`: the stopped window learns this side left its block
        // only after everything this callback does with it.
        struct Leave { ProductRenderClock& c; bool post; ~Leave() { c.leave (post); } } leave { *clock, post };
        if (! clock->accept (post, f) || action->closed.load()) revoke (WaitCause::renderClock);
        // The native ports cannot consume a partial relative pair window.
        // Never skip an existing POST owner or mute/release fence.
        if (live() && clock->gathering (post) && ! sides[1].ownsPostOutput()) return passive;
        if (returning) return passive; // reclaimed ports, no writer and no successor
        if (! post && live())
        {
            if (! f.tick || f.rate < 8000 || f.rate > 384000) revoke (WaitCause::blockShape);
            else if (firstSentTick)
            {
                const Word span = (Word { f.frames } * 1000000000ULL + f.rate - 1) / f.rate;
                if (f.tick < firstSentTick || f.tick - firstSentTick >= takeOutputLimit
                    || span > takeOutputLimit - (f.tick - firstSentTick))
                    revoke (chainSounds.load() ? WaitCause::chainSounds : WaitCause::takeLimit); // Abort the old PRE before write. POST retains its own drain.
            }
        }
        if (! post && live() && ! armedWitnessHolds (f.tick, firstSentTick != 0)) revoke (WaitCause::witness);
        if (post && ! action->closed.load()) timing.post (clock->onTakeClock (true, f));
        HostProcessClock observed;
        observed.positionSamples = f.position;
        observed.hasPosition = f.positionValid != 0;
        observed.clockSource = KIRIN_HYPHA_CLOCK_PROJECT_TIMELINE;
        observed.auxiliary = { f.render, static_cast<AuxiliaryClockSource> (f.source), f.source != 0 };
        Sample* buffers[2] { a, b };
        juce::AudioBuffer<Sample> audio (buffers, f.channels, static_cast<int> (f.frames));
        const auto outcome = sides[post].process (audio, observed, f.tick, f.prepare, f.rate,
            f.wrapper, post, f.channels, f.transport, f.offline != 0, f.bypass != 0, f.busy != 0, false); // endpoint owns final fade
        if (! post && outcome.preWrittenFrames && ! live())
        { audio.clear(); return isolated | revoked; }
        if (! post && outcome.preWrittenFrames && ! firstSentTick) firstSentTick = f.tick;
        if (! post && outcome.preWrittenFrames)
        {
            action->lastSound.store (f.tick);
            if (! action->firstSound.load()) action->firstSound.store (f.tick);
        }
        if (! post && outcome.isolated && outcome.preWrittenFrames == f.frames) timing.expect (clock->onTakeClock (false, f));
        if (outcome.postCleared) return muted | outcome.release;
        return (outcome.isolated ? isolated : passive) | outcome.release;
    }
};
}
