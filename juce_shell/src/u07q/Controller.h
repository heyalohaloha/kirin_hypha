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
    juce::String action (KirinHyphaProcessorBase&, int);
    juce::String status() const { return message; }
    const char* startBlock() const noexcept; // Control thread; explanation only.
    bool ready() const noexcept;
    bool start (KirinHyphaProcessorBase&, signal_measure::NativeCallback&, Word);
    void stop() noexcept
    {
        self.current.withRealtime ([] (auto& run) { run->abort (2, live_compare::callbackWallNanos()); });
    }
    void noteHostFlags (Word flags) noexcept
    {
        if (flags != 0) self.current.withRealtime ([flags] (auto& run) { run->noteHostFlags (flags); });
    }
    void invalidate() noexcept { self.revoke(); revision.fetch_add (1); }
    bool reserved() const noexcept { return self.current.hasPublishedRealtime(); }
    std::atomic<bool> recording { false }, reported { false };

    template<class Buffer>
    bool observe (const Buffer& audio, const HostProcessClock& clock, Format format, Word now,
                  Word fault, bool postSide) noexcept
    {
        self.passive.publish (format, now, clock, fault == 0 && ! clock.playing);
        const auto side = self.side.load();
        bool isolate = false;
        const bool active = self.current.withRealtime ([&] (auto& ptr) {
            auto& run = *ptr;
            const auto& expected = run.expected[side];
            isolate = run.capture.load();
            if (fault) run.abort (fault, now);
            if (run.havePosition[side] && clock.positionSamples != run.stoppedPosition[side])
                run.abort (17, now);
            run.stoppedPosition[side] = clock.positionSamples;
            run.havePosition[side] = true;
            const bool consistent = format.epoch == expected.epoch && format.same (expected)
                && audio.getNumChannels() == format.channels && nativeClock (clock, format)
                && ((side == post) == postSide);
            if (! consistent) run.abort (8, now);
            if (side == pre && run.failed.load() && nativeClock (clock, format))
            {
                Word empty = UINT64_MAX;
                run.firstBlockedPre.compare_exchange_strong (empty, static_cast<Word> (clock.auxiliary.samples));
            }
            // Preserve the first interrupted block at both passive taps
            // while their actual format and native timeline remain usable.
            if (consistent && (side == tapA || side == tapB))
            {
                auto& tap = side == tapA ? run.a : run.b;
                if (! isolate) tap.baseline (audio, format, clock.auxiliary.samples, now);
                else if (! tap.append (audio, format, clock.auxiliary.samples, side == tapB)) run.abort (side == tapA ? 9 : 10, now);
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
            if (outcome.preWrittenFrames) run->lastWrite.store (now);
            if (outcome.postCleared)
            {
                run->lastMute.store (now);
                run->muteEnd.store (end);
            }
            else if (self.side.load() == post && run->lastMute.load())
            {
                Word unset = 0;
                run->releasedAt.compare_exchange_strong (unset, now);
            }
        });
    }
private:
    Participant self;
    std::atomic<Word> revision { 1 };
    Word seen = 0, issued = 0, openedAt = 0, plan = 0;
    bool registered = false, started = false;
    juce::String message = "U07Q | NOT FOR DISTRIBUTION";
    juce::File directory;
    local_blind::ExactPairBinding pair;
    juce::var request;
    std::string fixed;
    juce::String confirmation;
    std::shared_ptr<signal_measure::NativeTrialLifetime> lifetime;
    using Owner = std::unique_ptr<Session, decltype (&kirin_u07q_destroy)>;
    Owner session { nullptr, api.destroy };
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
        int write();
    };
    struct Result { Owner session; int verdict; Word generation; };
    std::future<Result> pending;
    std::future<void> partial;
    void collectReport();
    receipts::Cursor cursors[2];
    std::vector<receipts::Receipt> trace;
    const float* measured = nullptr;
    std::size_t samples = 0;
    std::int64_t measureStart = 0;
    unsigned stage = 0;
    bool savedInterruption = false;
    void snapshotInterruption (Run&);
    void finish();
    void monitor (KirinHyphaProcessorBase&, Run&, Word);
    bool attach (signal_measure::NativeCallback&, Run&);
    bool drain (Run&);
};
}
