#pragma once
#include "ProductRenderClock.h"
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
    KirinSignalTrialOwner*, const PreparedRun*, std::uint32_t, std::uint8_t) noexcept;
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
    Word repeatBoundary {}, lastVerifiedBoundary {};
    bool continuous (Word until) const noexcept
    {
        return until && bank.observation (witnesses, until - 1, until, live_compare::callbackWallNanos())
            == WitnessObservation::quiet;
    }
    // An action can span several independent audio publications, never two
    // genuine user presses. The revoke flag survives handoff/retirement.
    ProductLoadWindow timing;
    struct ActionChain {
        const Word id;
        std::atomic<bool> closed {};
        LoadSummary currentLoad {}; // never read or written on RT
        explicit ActionChain (Word run) : id (run) {}
    };
    std::shared_ptr<ActionChain> action;
    const WitnessBank& bank;
    const WitnessBank::Group witnesses;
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
    bool prepareBoth (std::shared_ptr<KirinSignalTrialOwner> owner, std::shared_ptr<ActionChain> previous = {})
    {
        if (! owner) return false;
        const auto& p = prepared.pair;
        lifetime = std::make_shared<signal_measure::NativeTrialLifetime>();
        lifetime->owner = std::move (owner);
        pressSequence = kirin_hypha_product_continuation (lifetime->owner.get());
        action = pressSequence ? std::move (previous) : std::make_shared<ActionChain> (p.run);
        if (! action || action->closed.load()) return false;
        clock = std::make_shared<ProductRenderClock> (prepared);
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
                if (live())
                {
                    receipts::Receipt r;
                    for (auto& receiver : sides)
                        for (int n = 0; n < 64; ++n)
                        {
                            const auto read = receiver.nextPeerObservation (r);
                            if (read == receipts::Cursor::Read::discontinuity) revoke();
                            if (read != receipts::Cursor::Read::observation) break;
                        }
                }
                // The Rust POST ingress and its lag analysis also belong to
                // this non-RT owner, independent of a stalled editor timer.
                {
                    std::lock_guard<std::mutex> lock (ownerService);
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
    void bindRepeat (Word boundary) noexcept { repeatBoundary = boundary; }
    Word verifiedThrough() const noexcept { return lastVerifiedBoundary; }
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
        if (action->closed.load() || (repeatBoundary && ! continuous (repeatBoundary))) revoke();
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
    bool readResult (NativeResult& out)
    {
        std::lock_guard<std::mutex> lock (ownerService);
        return retiring.load() && live() && lifetime->reclaimed.load() && ! preGone && ! postGone
            && ! sides[1].ownsPostOutput() && kirin_hypha_product_result (lifetime->owner.get(), &out, sizeof (out));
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
        if (repeatBoundary && ! continuous (repeatBoundary)) { revoke(); return {}; }
        if (observation == WitnessObservation::quiet) lastVerifiedBoundary = static_cast<Word> (last);
        // Never affect whether a measurement may start, continue or stop.
        // A rejected or uncertain observation is not a measured zero.
        action->currentLoad = {};
        timing.summarize (lifetime->owner.get(), action->currentLoad);
        auto next = prepared;
        next.pair.run = run; next.pair.take = take;
        std::shared_ptr<KirinSignalTrialOwner> node (
            kirin_hypha_product_next (lifetime->owner.get(), &next, sizeof (next), static_cast<std::uint8_t> (observation)),
            kirin_hypha_signal_trial_destroy);
        // Let Rust latch the precise terminal reason too. No missing or
        // invalid proof may mint a successor or publish a completed result.
        if (observation != WitnessObservation::quiet) { revoke(); return {}; }
        if (! node || ! live()) return {};
        auto successor = std::make_unique<ProductPair> (next, preToken, postToken, slot, bank, witnesses);
        successor->bindRepeat (repeatBoundary);
        if (! successor->prepareBoth (std::move (node), action) || ! live()) return {};
        return successor;
    }
    bool control (Word token, std::uint32_t command, Word generation, Word seq, Status& out) noexcept
    {
        std::lock_guard<std::mutex> lock (ownerService);
        if (retiring.load() || ! owns (token)) return false;
        out = {};
        out.generation = actionId();
        out.available = lifetime->publishedTogether.load();
        out.revoked = lifetime->detached.load() || action->closed.load();
        if (! kirin_hypha_product_stage (lifetime->owner.get(), &out.stage, &out.level)) return false;
        out.owns = sides[1].ownsPostOutput();
        out.tail = sides[1].waitingForRelease();
        out.started = pressSequence != 0;
        if (token == postToken)
        {
            const auto now = live_compare::callbackWallNanos();
            if (pressSequence || ! live() || ! sides[1].controlReady()
                || ! witnesses.master || witnesses.observed.empty())
                readySince = 0;
            else
            {
                if (! readySince || now < readyLast || now - readyLast >= 250000000)
                    readySince = now;
                // A command may not bootstrap its own observation. The UI
                // also checks continuous visibility for this generation.
                out.ready = command == inspect || (readySince && now - readySince >= 1000000000);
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
        if (repeatBoundary && ! continuous (repeatBoundary)) { revoke(); return false; }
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
        if (! matches (l) || retiring.load() || ! lifetime->publishedTogether.load()) return passive;
        const bool post = l.serial == postToken;
        bool free = false;
        if (! entered[post].compare_exchange_strong (free, true))
        { revoke(); return post ? muted : revoked; }
        struct Exit { std::atomic<bool>& flag; ~Exit() { flag.store (false); } } exit { entered[post] };
        if (! a || ! f.frames || f.frames > 4096 || f.precision != sizeof (Sample) * 8
            || ! f.channels || f.channels > 2 || (f.channels == 2 && (! b || b == a)))
        { revoke(); return post && sides[1].ownsPostOutput() ? muted : revoked; }
        if (action->closed.load() || ! clock->accept (post, f)) revoke();
        else if (post) timing.post (f);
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
        if (! post && outcome.isolated && outcome.preWrittenFrames == f.frames) timing.expect (f);
        if (outcome.postCleared) return muted;
        return outcome.isolated ? isolated : passive;
    }
};
}
