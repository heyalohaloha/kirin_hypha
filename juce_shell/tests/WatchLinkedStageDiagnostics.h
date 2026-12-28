#pragma once
#include <chrono>
#include <iostream>

namespace hypha::tests::watch_linked_product
{
enum class LinkedCase { baseline, changedWidth, sameWidth, untouchedClose, destroyed, rapidHide, freshOptOut };
enum class LinkedGroup { all, baseline, ranges, visibility, freshOff };

constexpr bool linkedCaseInGroup (LinkedCase which, LinkedGroup group)
{
    switch (group)
    {
        case LinkedGroup::all: return true;
        case LinkedGroup::baseline: return which == LinkedCase::baseline;
        case LinkedGroup::ranges: return which == LinkedCase::changedWidth || which == LinkedCase::sameWidth;
        case LinkedGroup::visibility: return which == LinkedCase::untouchedClose
                || which == LinkedCase::destroyed || which == LinkedCase::rapidHide;
        case LinkedGroup::freshOff: return which == LinkedCase::freshOptOut;
    }
    return false;
}


inline const char* caseLabel (LinkedCase which)
{
    switch (which)
    {
        case LinkedCase::baseline: return "baseline";
        case LinkedCase::changedWidth: return "changed-width";
        case LinkedCase::sameWidth: return "same-width";
        case LinkedCase::untouchedClose: return "untouched-close";
        case LinkedCase::destroyed: return "destroyed";
        case LinkedCase::rapidHide: return "rapid-hide";
        case LinkedCase::freshOptOut: return "fresh-off";
    }
    return "unknown-case";
}

// Only synthetic monotonic durations and receipt continuity classification.
// Neither sets an expectation nor changes callbacks, notifications or deadlines.
class StageDiagnostics
{
    using Clock = std::chrono::steady_clock;
    using Milliseconds = std::chrono::duration<double, std::milli>;
public:
    StageDiagnostics (const char* testRole, const char* testCase) : role (testRole), name (testCase)
    { mark ("start"); }
    ~StageDiagnostics() { mark ("case complete"); }

    class PcmSample
    {
    public:
        explicit PcmSample (StageDiagnostics& stage) : owner (stage) {}
        ~PcmSample() { owner.pcm += Clock::now() - at; ++owner.pcmTicks; }
    private:
        StageDiagnostics& owner;
        const Clock::time_point at = Clock::now();
    };

    void mark (const char* stage)
    {
        const auto now = Clock::now();
        std::cerr << "Watch synthetic timing " << role << " " << name << " | " << stage
                  << " | delta_ms=" << Milliseconds (now - prior).count()
                  << " total_ms=" << Milliseconds (now - start).count()
                  << " pcm_ms=" << Milliseconds (pcm).count() << " pcm_ticks=" << pcmTicks << '\n';
        prior = now;
    }

    void startContinuity (const juce::var& wire)
    {
        priorSeq = wire["view"]["seq"];
        priorCause = wire["view"]["cause"];
        tracing = true;
    }

    void observe (const juce::var& wire)
    {
        if (!tracing) return;
        const auto view = wire["view"];
        if (view.isVoid()) { ++absent; return; }
        if (view["seq"] != priorSeq) ++changedSeq;
        if (view["cause"] != priorCause) ++changedCause;
    }

    void endContinuity (const juce::var& wire, const juce::var& sameAck, bool sameActual)
    {
        tracing = false;
        std::cerr << "Watch synthetic continuity " << role << " " << name
                  << " | absent_samples=" << absent << " changed_seq_samples=" << changedSeq
                  << " changed_cause_samples=" << changedCause
                  << " old_seq=" << priorSeq.toString() << " current_seq=" << wire["view"]["seq"].toString()
                  << " ack_seq=" << sameAck.toString()
                  << " same_cause=" << (wire["view"]["cause"] == priorCause)
                  << " same_actual=" << sameActual << '\n';
    }

private:
    const char* role;
    const char* name;
    const Clock::time_point start = Clock::now();
    Clock::time_point prior = start;
    Clock::duration pcm {};
    unsigned pcmTicks = 0, absent = 0, changedSeq = 0, changedCause = 0;
    bool tracing = false;
    juce::var priorSeq, priorCause;
};
}
