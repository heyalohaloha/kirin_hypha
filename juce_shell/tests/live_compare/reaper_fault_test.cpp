#include "ReaperFixture.h"
#include <new>
static thread_local bool audioThread = false;
static int allocations = 0, frees = 0;
void* operator new (std::size_t size)
{ if (audioThread) ++allocations; if (auto* p = std::malloc (size ? size : 1)) return p; throw std::bad_alloc(); }
void* operator new[] (std::size_t size) { return ::operator new (size); }
void operator delete (void* p) noexcept { if (audioThread) ++frees; std::free (p); }
void operator delete[] (void* p) noexcept { ::operator delete (p); }
void operator delete (void* p, std::size_t) noexcept { ::operator delete (p); }
void operator delete[] (void* p, std::size_t) noexcept { ::operator delete (p); }
using namespace reaper_fixture;
int main()
{
    {
        Host h; h.warm();
        constexpr auto hi = std::numeric_limits<std::int64_t>::max();
        constexpr auto lo = std::numeric_limits<std::int64_t>::min();
        auto b = h.post;
        b.project = hi;
        LoopTimeline timeline;
        timeline.observe (b, rate);
        ReaperCallbackContinuity local;
        local.breaks (b, false, rate);
        b.project = lo + frames - 1;
        b.clock += frames;
        require (local.breaks (b, true, rate), "overflow is not continuous project movement");
        require (timeline.observe (b, rate).cause == TimelineBreak::projectMoved, "seek cannot wrap by integer overflow");
        b.clock = hi;
        timeline.observe (b, rate);
        b.clock = lo + frames - 1;
        b.project += frames;
        require (timeline.observe (b, rate).cause == TimelineBreak::clockMoved, "wrapped processing clock retires the run");
        LoopContext loop { true, true, 0., 0., 8., 120. };
        auto after = loop;
        after.ppq = loop.advance (frames, rate);
        require (!loopPositionMatches (loop, hi, frames, after, lo + frames - 1, rate),
                 "matching musical coordinates cannot prove overflowing sample movement");
        for (auto span : { 1LL, 8192LL, 8193LL })
        {
            TimingSnapshot p;
            require (readTiming (h.ring->header.timing, p), "timing fixture");
            ReaperPairContinuity pairCheck;
            pairCheck.observe (p, h.post);
            p.sequence += 2;
            p.block.clock += span;
            p.block.project += span;
            require (pairCheck.observe (p, h.post) == (span <= 8192 ? TimelineBreak::none : TimelineBreak::callbackGap),
                     "one publication cannot cover a larger scheduling interval");
            pairCheck.reset();
            p.block.project = hi;
            pairCheck.observe (p, h.post);
            p.sequence += 2; ++p.block.clock; p.block.project = lo;
            require (pairCheck.observe (p, h.post) == TimelineBreak::projectMoved, "reject a wrapped seek");
            pairCheck.reset();
            p.block.clock = lo;
            pairCheck.observe (p, h.post);
            p.sequence += 2; p.block.clock = hi;
            require (pairCheck.observe (p, h.post) == TimelineBreak::callbackGap, "reject an unrepresentable clock gap");
        }
    }
    for (int channels : { 1, 2 })
    for (unsigned demand : { 0u, 1u })
    {
        Host h; h.channels = channels; h.warm();
        auto& header = h.ring->header;
        const auto run = header.run.load(), count = header.published.load();
        const auto generation = header.timing.generation.load();
        header.demand.store (demand);
        audioThread = true;
        h.feeder.feed (*h.ring, {}, nullptr, 0); // PRE-only direct bypass
        audioThread = false;
        TimingSnapshot snapshot;
        require (readTiming (header.timing, snapshot) && !snapshot.active && snapshot.generation != generation,
                 "bypass retires PRE timing without waiting for the control thread");
        require (header.published.load() == count, "no artificial PCM for bypass");
        h.consume (false);
        require (!h.report.preAudible, "no old PRE during bypass");
        header.demand.store (1);
        h.prePosition = h.postPosition;
        for (int n = 0; n < 40; ++n) h.consume();
        require (header.run.load() != run && h.report.preAudible, "return only with fresh PRE");
    }
    for (int channels : { 1, 2 })
    for (bool missingPre : { false, true })
    {
        Host h; h.channels = channels; h.warm(); h.blind.start (true);
        auto& available = missingPre ? h.preProjectAvailable : h.postProjectAvailable;
        available = false;
        audioThread = true; h.consume(); audioThread = false;
        require (!h.report.preAudible && !h.blind.view().invalidated,
                 "one PRE or POST project hole uses POST and retains the trial");
        available = true;
        for (int n = 0; n < 40; ++n)
        {
            audioThread = true; h.consume(); audioThread = false;
            require (!h.blind.view().invalidated, "fresh proof retains the trial");
        }
        require (h.report.preAudible, "the first fresh proof returns PRE without END");
    }
    for (int fault = 0; fault < 5; ++fault)
    {
        Host h; h.warm(); h.blind.start (true);
        switch (fault)
        {
            case 0: h.playing = false; break;
            case 1: h.postPosition += frames; break;
            case 2: h.ring->header.pairKey.store (pair + 1); break;
            case 3: h.ring->header.timing.ownerA.fetch_add (1); break;
            case 4: h.prePosition += frames; break;
        }
        audioThread = true; h.consume(); audioThread = false;
        require (!h.report.preAudible && h.blind.view().invalidated == (fault == 2 || fault == 3),
                 "stop/seek/PRE skip retain intent; pair and owner changes retire it");
    }
    {
        Host h; h.warm();
        h.now += 50000000; h.wallGap = true; h.consume();
        require (h.report.preAudible, "both continuous counters and project witnesses explain a burst pause");
        h.wallGap = false;
        ReaperCallbackContinuity local;
        auto b = h.post; local.breaks (b, false, rate);
        b.clock += frames; b.project += frames; b.wallNanos += 50000000; b.wallGap = true;
        require (!local.breaks (b, true, rate), "linear compensated burst pause has project witness");
        b.clock += frames; b.project += 2 * frames; b.wallNanos += 50000000;
        require (local.breaks (b, true, rate), "a missing block is not a burst pause");
        TimingSnapshot p; readTiming (h.ring->header.timing, p);
        ReaperPairContinuity pairCheck;
        require (pairCheck.observe (p, h.post) == TimelineBreak::none, "initial pair");
        auto post = h.post; post.clock += frames; post.project += frames; post.wallGap = true;
        require (pairCheck.observe (p, post) == TimelineBreak::callbackGap, "one side gap without peer progress is not excused");
        p.sequence += 2; // falsely advancing sequence without any processed samples
        post.clock += frames; post.wallGap = false;
        require (pairCheck.observe (p, post) == TimelineBreak::callbackGap, "sequence alone is no counter proof");
    }
    {
        Host h; h.warm(); h.checkAudio = false; h.audioOffset = -4096;
        for (int n = 0; n < 20; ++n) h.consume();
        require (h.report.preAudible && h.wrongFrames > 0,
                 "negative: an unreported delay is not detectable from unchanged clocks");
    }
    for (auto length : { ReaperTimingLimits::age - 1, ReaperTimingLimits::age, ReaperTimingLimits::age + 1 })
    {
        Host h; h.length = length;
        for (int n = 0; n < 320; ++n) h.consume();
        require (!h.report.preAudible, "no initial-loop permission from experimental bound alone");
        require (h.evidence.failure == (length <= ReaperTimingLimits::age
            ? LoopEntryFailure::loopTooShort : LoopEntryFailure::reaperDelayUnverified), "exact loop bound, including non-block boundary");
    }
    {
        Host h;
        audioThread = true;
        for (int n = 0; n < 300; ++n) h.consume();
        audioThread = false;
        require (h.renderer.historyView().kValid, "MATCH history comes from verified correspondence");
    }
    {
        Host h; h.warm(); h.loopStart = h.postPosition; h.length = 384000;
        for (int n = 0; n < 1600; ++n) h.consume();
        h.now += 4000000000; h.wallGap = true;
        h.prePosition += h.length; h.postPosition += h.length;
        h.blind.start (true); h.consume();
        require (!h.report.preAudible && !h.blind.view().invalidated, "both sides' whole-lap gap is POST within the same trial");
    }
    for (int channels : { 1, 2 })
    {
        Host h; h.channels = channels; h.runtimeBound = true; h.length = 384000;
        audioThread = true;
        for (int n = 0; n < 1600; ++n) h.consume();
        audioThread = false;
        require (h.report.preAudible, "runtime bound and both split intervals remain RT safe");
    }
    require (allocations == 0 && frees == 0, "RT alloc/free remain zero");
    std::puts ("REAPER faults: stop/seek/pair/owner/gap, bursts, negative, boundary, RT allocation PASS");
}
