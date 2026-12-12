#pragma once
#include "Authority.h"
#include "../local_blind/PairCaptureBarrier.h"
#include "../live_compare/CallbackWallClock.h"

class KirinHyphaProcessorBase;

namespace hypha::u07q
{
class Controller
{
public:
    ~Controller();
    void service (KirinHyphaProcessorBase&, signal_measure::NativeCallback&);
    juce::String action (KirinHyphaProcessorBase&, int);
    juce::String status() const { return message; }
    bool ready() const noexcept;
    bool start (KirinHyphaProcessorBase&, signal_measure::NativeCallback&, Word);
    void stop() noexcept { self.revoke(); }
    void invalidate() noexcept { self.revoke(); revision.fetch_add (1); }
    bool reserved() const noexcept { return self.current.hasPublishedRealtime(); }
    std::atomic<bool> recording { false }, reported { false };

    template<class Buffer>
    bool observe (const Buffer& audio, const HostProcessClock& clock, Format format, Word now,
                  bool usable, bool postSide) noexcept
    {
        self.passive.publish (format, now, clock);
        const auto side = self.side.load();
        bool isolate = false;
        const bool active = self.current.withRealtime ([&] (auto& ptr) {
            auto& run = *ptr;
            const auto& expected = run.expected[side];
            isolate = run.capture.load();
            if (! usable || format.epoch != expected.epoch || ! format.same (expected)
                || audio.getNumChannels() != format.channels || ! nativeClock (clock, format)
                || (side == post) != postSide)
            {
                run.abort();
                return;
            }
            if (isolate && (side == tapA || side == tapB))
            {
                auto& tap = side == tapA ? run.a : run.b;
                if (! tap.append (audio, format, clock.auxiliary.samples, side == tapB)) run.abort();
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
    void recordOutput (const signal_measure::BlockOutcome& outcome, Word now) noexcept
    {
        self.current.withRealtime ([&] (auto& run) {
            if (outcome.preWrittenFrames) run->lastWrite.store (now);
            if (outcome.postCleared) run->lastMute.store (now);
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
    std::shared_ptr<signal_measure::NativeTrialLifetime> lifetime;
    std::unique_ptr<Session, decltype (&kirin_u07q_destroy)> session { nullptr, api.destroy };
    receipts::Cursor cursors[2];
    std::vector<receipts::Receipt> trace;
    const float* measured = nullptr;
    std::size_t samples = 0;
    std::int64_t measureStart = 0;
    unsigned stage = 0;
    void finish (Run&);
    void monitor (KirinHyphaProcessorBase&, Run&, Word);
    bool attach (signal_measure::NativeCallback&, Run&);
    bool drain (Run&);
};
}
