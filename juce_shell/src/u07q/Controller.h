#pragma once
#include "Authority.h"
#include <future>
#include "../local_blind/PairCaptureBarrier.h"
#include "../live_compare/CallbackWallClock.h"

class KirinHyphaProcessorBase;

namespace hypha::u07q
{
// Both roles stamp callback entry for qualification, including the passive PRE taps.
inline Word callbackStartNanos() noexcept { return live_compare::callbackWallNanos(); }

class Controller
{
public:
    ~Controller();
    void service (KirinHyphaProcessorBase&, signal_measure::NativeCallback&);
    void serviceInterruptedRelease();
    juce::String action (KirinHyphaProcessorBase&, int);
    juce::String status() const { return message; }
    bool ready() const noexcept;
    bool start (KirinHyphaProcessorBase&, signal_measure::NativeCallback&, Word);
    bool release (KirinHyphaProcessorBase&, signal_measure::NativeCallback&, Word) noexcept;
    void stop() noexcept
    {
        cancellations.fetch_add (1);
        self.invalidations.fetch_add (1);
        self.current.withRealtime ([] (auto& run) { run->abort (2, live_compare::callbackWallNanos()); });
    }
    void invalidate() noexcept { self.revoke(); revision.fetch_add (1); }
    bool reserved() const noexcept { return self.current.hasPublishedRealtime(); }
    std::atomic<bool> recording { false }, reported { false };

    template<class Buffer>
    bool observe (const Buffer& audio, const HostProcessClock& clock, Format format, Word now,
                  Word fault, bool postSide, Word declaredBuffer, Word& observedEnd) noexcept
    {
        // Reject an interrupted setup even between two explicit takes.
        if (fault) self.invalidations.fetch_add (1);
        self.passive.publish (format, now, clock, fault);
        const auto side = self.side.load();
        bool isolate = false;
        const bool active = self.current.withRealtime ([&] (auto& ptr) {
            auto& run = *ptr;
            if (run.relative.ticket && run.relative.sealed.load()) return;
            const auto& expected = run.expected[side];
            isolate = run.capture.load();
            Failure diagnostic;
            const auto fail = [&] (Word reason, FailureKind kind, const Previous* before = nullptr) {
                run.callbackFailed (reason, now, side, format, audio.getNumChannels(), kind, before);
            };
            if (fault) fail (fault, FailureKind::host);
            if (run.needsInterruptedTail())
            {
                if (fault || ! isolate || run.releasedAt.load() || run.relative.ticket != run.binding.run
                    // Same four published participants and original geometry,
                    // but each may have a fresh host prepare epoch. The tail
                    // independently requires those epochs to stay unchanged.
                    || ! InterruptedTail::sameGeometry (format, expected, declaredBuffer, run.buffer)
                    || audio.getNumChannels() != format.channels
                    || ((side == post) != postSide))
                { run.interruptedTail.invalidate(); return; }
                bool quiet = true;
                if (side == post)
                    for (int ch = 0; ch < audio.getNumChannels() && quiet; ++ch)
                        for (int i = 0; i < audio.getNumSamples() && quiet; ++i)
                            quiet = std::abs (audio.getSample (ch, i)) < 1.0e-5f;
                run.interruptedTail.observe (side, clock, format, now, quiet);
                return; // neither carry on collecting nor extend the interrupted measurement
            }
            if (run.havePosition[side] && clock.positionSamples != run.stoppedPosition[side])
                fail (17, FailureKind::position);
            run.stoppedPosition[side] = clock.positionSamples;
            run.havePosition[side] = true;
            if (format.epoch != expected.epoch || ! format.same (expected)
                || audio.getNumChannels() != format.channels || ((side == post) != postSide))
            {
                fail (8, format.epoch != expected.epoch ? FailureKind::epoch
                         : ! format.same (expected) ? FailureKind::format
                         : audio.getNumChannels() != format.channels ? FailureKind::channels
                         : FailureKind::role);
                return;
            }
            auto position = clock.auxiliary.samples;
            if (run.relative.ticket)
            {
                const auto released = run.releasedAt.load();
                const auto step = run.relative.advance (side, clock, format, now, position,
                                                         released, run.muteEnd.load(), &diagnostic);
                if (step == RelativeCycle::Step::complete) { isolate = false; return; }
                if (step == RelativeCycle::Step::waiting) return;
                if (step != RelativeCycle::Step::valid || run.relative.ticket != run.binding.run)
                {
                    fail (8, step != RelativeCycle::Step::valid ? diagnostic.kind : FailureKind::ticket,
                          &diagnostic.before);
                    return;
                }
            }
            else if (! nativeClock (clock, format))
            {
                fail (8, FailureKind::nativeClock);
                return;
            }
            observedEnd = static_cast<Word> (position) + format.frames;
            if (side == pre && run.failed.load())
            {
                Word empty = UINT64_MAX;
                run.firstBlockedPre.compare_exchange_strong (empty, static_cast<Word> (position));
            }
            // Preserve the first interrupted block at both passive taps
            // only on the validated position for this callback.
            if (side == tapA || side == tapB)
            {
                auto& tap = side == tapA ? run.a : run.b;
                if (! isolate) tap.baseline (audio, format, position, now);
                else if (! tap.append (audio, format, position, side == tapB))
                    fail (side == tapA ? 9 : 10, FailureKind::tap, &diagnostic.before);
                else if (run.relative.ticket)
                    (side == tapA ? run.relative.aEnd : run.relative.bEnd).store (observedEnd);
            }
        });
        if (! active && (side == tapA || side == tapB) && format.valid())
        {
            for (int ch = 0; ch < audio.getNumChannels(); ++ch)
                if (audio.getMagnitude (ch, 0, audio.getNumSamples()) > 1.0e-5f)
                    self.positive.store (now);
        }
        return isolate;
    }

    bool failed() noexcept
    {
        bool failed = false;
        self.current.withRealtime ([&] (const auto& run) { failed = run->failed.load(); });
        return failed;
    }
    void recordOutput (const signal_measure::BlockOutcome& outcome, Word now, Word end) noexcept
    {
        self.current.withRealtime ([&] (auto& run) {
            if (run->relative.ticket && run->relative.sealed.load()) return;
            if (outcome.preWrittenFrames) run->lastWrite.store (now);
            if (outcome.postCleared)
            {
                run->lastMute.store (now);
                if (! run->needsInterruptedTail()) run->muteEnd.store (end);
            }
            else if (self.side.load() == post && run->lastMute.load())
            {
                if (run->interruptedTail.pairLost.load()
                    || (run->needsInterruptedTail() && ! run->interruptedTail.canPass (now))) return;
                Word unset = 0;
                run->releasedAt.compare_exchange_strong (unset, now);
            }
        });
    }
private:
    Participant self;
    std::atomic<Word> revision { 1 };
    std::atomic<Word> cancellations { 0 };
    Word seen = 0, issued = 0, openedAt = 0, plan = 0, stopGeneration = 0, nextBase = 0;
    std::int64_t projectSample = 0;
    bool registered = false, started = false;
    juce::String message = "U07Q | NOT FOR DISTRIBUTION";
    juce::File directory;
    local_blind::ExactPairBinding pair;
    juce::var request;
    std::string fixed;
    juce::String confirmation;
    std::shared_ptr<signal_measure::NativeTrialLifetime> lifetime;
    using Owner = std::unique_ptr<Session, decltype (&kirin_u07q_destroy)>;
    Owner session { nullptr, destroyBridgeSession };
    struct Report
    {
        std::shared_ptr<Run> pin;
        Owner session;
        juce::File directory;
        juce::var request;
        std::vector<receipts::Receipt> trace;
        const float* measured;
        std::size_t samples;
        std::int64_t measureStart;
        Word openedAt;
        unsigned stage;
        bool started;
        Word committedEnd = 0;
        int write();
    };
    struct Result
    {
        Owner session;
        int verdict;
        Word generation, plan, closed;
        std::int64_t project;
        unsigned stage;
        bool interruptedReleased;
    };
    std::future<Result> pending;
    std::future<void> partial;
    void collectReport();
    receipts::Cursor cursors[2];
    std::vector<receipts::Receipt> trace;
    const float* measured = nullptr;
    std::size_t samples = 0;
    std::int64_t measureStart = 0;
    unsigned stage = 0;
    bool savedInterruption = false, savedPreStopped = false, savedPairLost = false;
    void snapshotInterruption (Run&);
    void publicationFailed (Run&);
    juce::String interruptionStatus (Run&, Word);
    void finish();
    void monitor (KirinHyphaProcessorBase&, Run&, Word);
    bool attach (signal_measure::NativeCallback&, Run&);
    bool drain (Run&);
};
}
