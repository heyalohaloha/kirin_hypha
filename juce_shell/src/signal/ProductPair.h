#pragma once
#include "ProductRenderClock.h"
#include "ProductFile.h"
#include "ProductLoadWindow.h"
#include "LeakWitness.h"
#include "../live_compare/CallbackWallClock.h"
#include <array>
#include <memory>
#include <thread>
#include <chrono>
#include <mutex>

namespace hypha::signal_product
{
namespace receipts = signal_measure::native_receipts;
extern "C" std::uint8_t kirin_hypha_product_result (const KirinSignalTrialOwner*, NativeResult*, std::uint32_t) noexcept;
extern "C" Word kirin_hypha_product_continuation (const KirinSignalTrialOwner*) noexcept;
extern "C" bool kirin_hypha_product_stage (const KirinSignalTrialOwner*, std::uint8_t*, std::int16_t*) noexcept;
extern "C" bool kirin_hypha_product_window (
    const KirinSignalTrialOwner*, std::int64_t*, std::int64_t*) noexcept;
extern "C" KirinSignalTrialOwner* kirin_hypha_product_next (
    KirinSignalTrialOwner*, const PreparedRun*, std::uint32_t, std::uint8_t, Word) noexcept;
extern "C" bool kirin_hypha_product_marker_changed (const KirinSignalTrialOwner*) noexcept;
extern "C" bool kirin_hypha_product_waiting (const KirinSignalTrialOwner*) noexcept;
extern "C" void kirin_hypha_signal_native_pre_end (KirinSignalTrialOwner*,
    Word, Word, Word, Word, Word, Word, std::int64_t) noexcept;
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
    bool postGone {}, preGone {}, forcedPreStop {};
    Word pressSequence {}, readySince {}, readyLast {};
    Word continuityBoundary {}, lastVerifiedBoundary {};
    std::atomic<bool> bodyWait {};
    Word bodyPress {}, bodyPressTime {};
    // One ProductPair per issued take; only the serialized PRE callback owns this timestamp.
    Word firstSentTick {};
    static constexpr Word takeOutputLimit = 23000000000ULL;
    std::atomic<Word> ticks[2] {};
    std::atomic<std::int64_t> positions[2] {};
    bool freshCallbacks (Word now) const noexcept
    {
        for (const auto& tick : ticks)
        {
            const auto t = tick.load();
            if (! t || now < t || now - t >= 100000000) return false;
        }
        return true;
    }
    WitnessObservation requiredObservation() const noexcept
    { return witnesses.expected(); }
    // Registry control path only. Preserve the reason across owner
    // retirement without treating a new offer as the old command.
    WitnessObservation trip {}, previousTrip {};
    bool currentWitness (Word now) noexcept
    {
        const auto status = bank.current (witnesses, now);
        if (status == requiredObservation()) return true;
        trip = status == WitnessObservation::heard ? status : WitnessObservation::invalid;
        return false;
    }
    bool continuous (Word until) noexcept
    {
        const auto now = live_compare::callbackWallNanos();
        if (until && bank.observation (witnesses, until - 1, until, now) == requiredObservation()) return true;
        trip = bank.current (witnesses, now) == WitnessObservation::heard
            ? WitnessObservation::heard : WitnessObservation::invalid;
        return false;
    }
    // One cancellation chain survives retirement and the separate body
    // confirmation. Its stable action ID is not a new press or offer.
    ProductLoadWindow timing;
    struct ActionChain {
        const Word id;
        std::atomic<bool> closed {};
        LoadSummary currentLoad {}; // never read or written on RT
        explicit ActionChain (Word run) : id (run) {}
    };
    std::shared_ptr<ActionChain> action;
    const WitnessBank& bank;
    WitnessBank::Group witnesses; // pinned only under the registry control lock
public:
    const PreparedRun prepared;
    const Word preToken, postToken;
    const std::uint32_t index;
    ProductPair (PreparedRun r, Word pre, Word post, std::uint32_t slot,
                 const WitnessBank& source, WitnessBank::Group group)
        : bank (source), witnesses (std::move (group)), prepared (r),
          preToken (pre), postToken (post), index (slot) {}
    ProductPair (const ProductPair&) = delete;
    ProductPair& operator= (const ProductPair&) = delete;
    ~ProductPair()
    {
        drainExit.store (true);
        if (receiptReader.joinable()) receiptReader.join();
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
        action = pressSequence ? std::move (previous) : std::make_shared<ActionChain> (p.run);
        if (! action || action->closed.load()) return false;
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
        receiptReader = std::thread ([this] {
            while (! drainExit.load())
            {
                receipts::Receipt lastPre;
                for (unsigned side = 0; side != 2; ++side)
                {
                    if (side == 0 && ! live()) continue;
                    for (int n = 0; n < 64; ++n)
                    {
                        receipts::Receipt r;
                        const auto read = sides[side].nextPeerObservation (r);
                        if (read == receipts::Cursor::Read::discontinuity) { lastPre = {}; revoke(); }
                        if (read != receipts::Cursor::Read::observation) break;
                        if (side == 1 && r.event == receipts::Event::preWrote && r.run == prepared.pair.run)
                            lastPre = r;
                    }
                }
                {
                    std::lock_guard<std::mutex> lock (ownerService);
                    if (! retiring.load() && lastPre.written)
                        kirin_hypha_signal_native_pre_end (lifetime->owner.get(), lastPre.plan, lastPre.preparation,
                            lastPre.pair, lastPre.run, lastPre.clock, lastPre.epoch, lastPre.position + lastPre.written);
                    if (! retiring.load() && lifetime->publishedTogether.load())
                        sides[1].serviceOwner();
                }
                std::this_thread::sleep_for (std::chrono::milliseconds (1));
            }
        });
        return true;
    }
    // Only from the POST registry under its control lock. A qualification
    // never crosses a detach, a discontinuous observation or a topology edit.
    void bindPreviousTrip (WitnessObservation reason) noexcept { previousTrip = reason; }
    WitnessObservation terminalTrip() const noexcept { return trip; }
    void bindContinuity (Word boundary) noexcept { continuityBoundary = boundary; }
    const WitnessBank::Epochs& proofEpochs() const noexcept { return witnesses.epochs; }
    Word verifiedThrough() const noexcept { return lastVerifiedBoundary; }
    bool waitingForBody() const noexcept { return bodyWait.load() && ! bodyPress; }
    bool requiresWitness (Word serial) const noexcept
    {
        for (const auto& observer : witnesses.observed)
            if (observer.second == serial) return true;
        return false;
    }
    bool owns (Word serial) const noexcept { return serial == preToken || serial == postToken; }
    bool matches (const EndpointLease& l) const noexcept
    {
        return sameAction (l) && l.run == prepared.pair.run && l.slot == index;
    }
    bool live() const noexcept { return lifetime->publishedTogether.load() && ! lifetime->detached.load() && ! action->closed.load(); }
    bool publishBoth (Word serial) noexcept
    {
        if (! owns (serial) || action->closed.load() || lifetime->detached.load() || retiring.load()) return false;
        acquired[serial == postToken].store (true);
        if (acquired[0].load() && acquired[1].load())
            lifetime->publishedTogether.store (true);
        return ! action->closed.load() && ! lifetime->detached.load();
    }
    void revoke() noexcept { action->closed.store (true); lifetime->detached.store (true); }
    void detach (Word serial) noexcept
    {
        if (serial == postToken) postGone = true;
        if (serial == preToken) preGone = true;
        revoke();
    }
    bool service() noexcept
    {
        std::lock_guard<std::mutex> lock (ownerService);
        if (retiring.load()) return true;
        if (action->closed.load() || (continuityBoundary && ! continuous (continuityBoundary))
            || (witnesses.relative && pressSequence && ! currentWitness (live_compare::callbackWallNanos()))) revoke();
        if (bodyWait.load() && live())
        {
            const auto now = live_compare::callbackWallNanos();
            if (! kirin_hypha_product_waiting (lifetime->owner.get()) || ! freshCallbacks (now)
                || ! currentWitness (now)
                || (bodyPress && (now < bodyPressTime || now - bodyPressTime >= 2000000000))) revoke();
            else if (! bodyPress) return false;
        }
        if (lifetime->detached.load())
        {
            kirin_hypha_signal_trial_stop (lifetime->owner.get());
            // Once a PRE is gone no callback can return its stopped receipt.
            // Serialize against the last reader; never call concurrently.
            bool free = false;
            if (preGone && ! forcedPreStop && entered[0].compare_exchange_strong (free, true))
            {
                kirin_hypha_signal_pre_rt_invalidate (kirin_hypha_signal_trial_pre (lifetime->owner.get()));
                forcedPreStop = true;
                entered[0].store (false);
            }
            if (! lifetime->publishedTogether.load() || postGone || ! pressSequence)
                retiring.store (true);
        }
        if (! retiring.load())
        {
            if (lifetime->reclaimed.load() && ! sides[1].ownsPostOutput()) retiring.store (true);
        }
        return retiring.load();
    }
    bool readResult (NativeResult& out, FilePart& file)
    {
        std::lock_guard<std::mutex> lock (ownerService);
        if (! retiring.load() || ! live() || ! lifetime->reclaimed.load() || preGone || postGone
            || sides[1].ownsPostOutput() || ! kirin_hypha_product_result (lifetime->owner.get(), &out, sizeof (out))) return false;
        if (out.session) file.reset (kirin_hypha_auto_take_part (lifetime->owner.get()));
        return true;
    }
    std::unique_ptr<ProductPair> nextStage (Word run, Word take, std::uint32_t slot)
    {
        std::lock_guard<std::mutex> lock (ownerService);
        if (! run || ! take || ! retiring.load() || ! live() || ! lifetime->reclaimed.load()
            || postGone || preGone || ! pressSequence || sides[1].ownsPostOutput()) return {};
        std::int64_t first {}, last {};
        if (! kirin_hypha_product_window (lifetime->owner.get(), &first, &last)
            || first < 0 || last <= first) return {};
        const auto observation = bank.observation (witnesses, static_cast<Word> (first),
            static_cast<Word> (last), live_compare::callbackWallNanos());
        if (continuityBoundary && ! continuous (continuityBoundary)) { revoke(); return {}; }
        if (observation == requiredObservation() && prepared.pair.pre.route == 1
            && prepared.pair.pre.topology && prepared.pair.pre.topology == prepared.pair.post.topology)
            lastVerifiedBoundary = static_cast<Word> (last);
        // Never affect whether a measurement may start, continue or stop.
        // A rejected or uncertain observation is not a measured zero.
        action->currentLoad = {};
        timing.summarize (lifetime->owner.get(), action->currentLoad);
        auto next = prepared;
        next.pair.run = run; next.pair.take = take;
        std::shared_ptr<KirinSignalTrialOwner> node (
            kirin_hypha_product_next (lifetime->owner.get(), &next, sizeof (next), static_cast<std::uint8_t> (observation), bodyPress),
            kirin_hypha_signal_trial_destroy);
        // Let Rust latch the precise terminal reason too. No missing or
        // invalid proof may mint a successor or publish a completed result.
        if (observation != requiredObservation()
            || kirin_hypha_product_marker_changed (lifetime->owner.get()))
        {
            trip = observation == WitnessObservation::heard ? observation : WitnessObservation::invalid;
            revoke();
            return {};
        }
        if (! node && live() && ! bodyWait.load() && kirin_hypha_product_waiting (lifetime->owner.get()))
        {
            // Both ports have returned. A new offer generation prevents a
            // mouse-up or an old menu callback from authorising the body.
            readySince = readyLast = 0;
            bodyWait.store (true);
            retiring.store (false);
            return {};
        }
        if (! node || ! live()) return {};
        auto successor = std::make_unique<ProductPair> (next, preToken, postToken, slot, bank, witnesses);
        // Carry the observation requirement through manual and automatic
        // waits alike, without carrying a manual press to the next offer.
        successor->bindContinuity (continuityBoundary ? continuityBoundary : static_cast<Word> (last));
        if (! successor->prepareBoth (std::move (node), action, clock->stoppedWindow()) || ! live()) return {};
        return successor;
    }
    bool control (Word token, std::uint32_t command, Word generation, Word seq, Status& out) noexcept
    {
        std::lock_guard<std::mutex> lock (ownerService);
        if (retiring.load() || ! owns (token)) return false;
        out = {};
        const bool wait = waitingForBody();
        out.generation = bodyWait.load() ? prepared.pair.take : actionId();
        out.available = lifetime->publishedTogether.load();
        out.revoked = lifetime->detached.load() || action->closed.load();
        if (! kirin_hypha_product_stage (lifetime->owner.get(), &out.stage, &out.level)) return false;
        out.owns = sides[1].ownsPostOutput();
        out.tail = sides[1].waitingForRelease();
        out.started = ! wait && pressSequence != 0;
        if (wait) out.stage = 0; // not an eighth pilot
        if (token == postToken)
        {
            const auto now = live_compare::callbackWallNanos();
            const auto latest = bank.current (witnesses, now);
            const bool correct = latest == requiredObservation();
            if (! pressSequence || wait)
                out.witnessTrip = correct ? previousTrip : latest;
            if (trip != WitnessObservation::unobserved) out.witnessTrip = trip;
            if (! live() || ! freshCallbacks (now) || ! correct
                || (wait ? ! kirin_hypha_product_waiting (lifetime->owner.get())
                         : (pressSequence || ! sides[1].controlReady())))
            {
                readySince = 0;
                // Only a never-started, unqualified offer may restart
                // its observation timer after a break.
                if (! pressSequence && ! continuityBoundary) witnesses.epochs = {};
            }
            else
            {
                if (! readySince || now < readyLast || now - readyLast >= 250000000)
                {
                    // Never short-circuit stop or tail release on a sampling race.
                    readySince = bank.pin (witnesses) ? now : 0;
                }
                // A command may not bootstrap its own observation. The UI
                // also checks continuous visibility for this generation.
                out.ready = readySince && (command == inspect || now - readySince >= 1000000000);
                readyLast = now;
            }
        }
        if (token == preToken)
        {
            const auto now = live_compare::callbackWallNanos();
            const auto reading = sides[0].preReadout (now);
            if (reading.generation) { out.peak = reading.peak; out.reportStamp = now; }
        }
        if (command == inspect) return true;
        if (! generation || generation != out.generation) return false;
        using Action = signal_measure::NativeCallback::UserAction;
        if (command == stop) { revoke(); return true; }
        if (token != postToken) return false;
        if (command == releaseTail) return sides[1].userAction (Action::releaseQuietTail, 0);
        if (command != press || ! seq || ! out.ready) return false;
        if (! bank.pin (witnesses) || ! currentWitness (live_compare::callbackWallNanos()))
        {
            // A positive between the readiness read and pin also changes
            // the epoch. A failed pin must not hide that cause.
            if (witnesses.relative && bank.current (witnesses, live_compare::callbackWallNanos())
                                      == WitnessObservation::heard)
                trip = WitnessObservation::heard;
            if (trip == WitnessObservation::unobserved) trip = WitnessObservation::invalid;
            revoke();
            return false;
        }
        if (continuityBoundary && ! continuous (continuityBoundary)) { revoke(); return false; }
        if (wait)
        {
            if (seq <= pressSequence || seq == UINT64_MAX || bodyPress) return false;
            bodyPress = seq;
            bodyPressTime = live_compare::callbackWallNanos();
            return true;
        }
        if (! sides[1].userAction (Action::start, seq)) { revoke(); return false; }
        pressSequence = seq;
        return true;
    }
    void preCallbackFinished (const EndpointLease& l, const NativeBlockFacts& f) noexcept
    {
        if (matches (l) && l.serial == preToken && live() && ! retiring.load()) timing.finish (f);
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
        { revoke(); return post ? muted : revoked; }
        struct Exit { std::atomic<bool>& flag; ~Exit() { flag.store (false); } } exit { entered[post] };
        if (! a || ! f.frames || f.frames > 4096 || f.precision != sizeof (Sample) * 8
            || ! f.channels || f.channels > 2 || (f.channels == 2 && (! b || b == a)))
        { revoke(); return post && sides[1].ownsPostOutput() ? muted : revoked; }
        const auto prior = ticks[post].exchange (f.tick);
        const auto position = positions[post].exchange (f.position);
        // During the decision to park a returned final pilot, retain the
        // real timeline; missing a callback here must not be papered over.
        const bool observingOnly = returning || bodyWait.load();
        if (observingOnly)
        {
            if (! prior || prior >= f.tick || f.tick - prior >= 100000000 || position != f.position)
                revoke();
            if (! post)
                for (std::uint32_t i = 0; i < f.frames; ++i)
                    if (! std::isfinite (a[i]) || std::abs (a[i]) >= 1.0e-6
                        || (f.channels == 2 && (! std::isfinite (b[i]) || std::abs (b[i]) >= 1.0e-6)))
                    { revoke(); break; }
        }
        if (! clock->accept (post, f) || action->closed.load()) revoke();
        // The native ports cannot consume a partial relative pair window.
        // Never skip an existing POST owner or mute/release fence.
        if (live() && clock->gathering (post) && ! sides[1].ownsPostOutput()) return passive;
        if (observingOnly) return passive; // reclaimed ports, no writer and no successor
        if (! post && live())
        {
            if (! f.tick || f.rate < 8000 || f.rate > 384000) revoke();
            else if (firstSentTick)
            {
                const Word span = (Word { f.frames } * 1000000000ULL + f.rate - 1) / f.rate;
                if (f.tick < firstSentTick || f.tick - firstSentTick >= takeOutputLimit
                    || span > takeOutputLimit - (f.tick - firstSentTick))
                    revoke(); // Abort the old PRE before write. POST retains its own drain.
            }
        }
        if (post && ! action->closed.load()) timing.post (f);
        HostProcessClock observed;
        observed.positionSamples = f.position;
        observed.hasPosition = f.positionValid != 0;
        observed.clockSource = KIRIN_HYPHA_CLOCK_PROJECT_TIMELINE;
        observed.auxiliary = { f.render, static_cast<AuxiliaryClockSource> (f.source), f.source != 0 };
        Sample* buffers[2] { a, b };
        juce::AudioBuffer<Sample> audio (buffers, f.channels, static_cast<int> (f.frames));
        const auto outcome = sides[post].process (audio, observed, f.tick, f.prepare, f.rate,
            f.wrapper, post, f.channels, f.transport, f.offline != 0, f.bypass != 0, f.busy != 0);
        if (! post && outcome.preWrittenFrames && ! live())
        { audio.clear(); return isolated | revoked; }
        if (! post && outcome.preWrittenFrames && ! firstSentTick) firstSentTick = f.tick;
        if (! post && outcome.isolated && outcome.preWrittenFrames == f.frames) timing.expect (f);
        if (outcome.postCleared) return muted;
        return outcome.isolated ? isolated : passive;
    }
};
}
