#pragma once
#include "../src/HyphaMetricNeedle.h"

namespace hypha::tests
{
template<class Check>
void verifyMetricFrameUpdate (Check check)
{
    using namespace metric_needle;
    Frame frame;
    frame.face = Face::crest;
    frame.status = Status::ready;
    frame.song = "same title";
    frame.reason = "no_valid_value";
    frame.context.referenceIdentity = "reference";
    frame.context.referenceRevision = 6;
    auto equal = frame;
    equal.own = -std::nan ("42");
    check (sameFrameForPaint (frame, equal), "distinct NaN encodings are the same missing value");
    const auto changes = [&] (auto change, const char* message) {
        auto updated = frame;
        change (updated);
        check (!sameFrameForPaint (frame, updated) && !sameFrameForPaint (updated, frame), message);
    };
    for (auto field : { &Frame::own, &Frame::pre, &Frame::reference, &Frame::median })
        changes ([&] (auto& next) { next.*field = 0.0; }, "valid zero never matches a missing reading");
    changes ([] (auto& next) { next.band.low = 0; }, "low band change repaints");
    changes ([] (auto& next) { next.band.high = 0; }, "high band change repaints");
    changes ([] (auto& next) { next.face = Face::psr; }, "face change repaints");
    changes ([] (auto& next) { next.ownIsPre = true; }, "role change repaints");
    changes ([] (auto& next) { next.status = Status::measuring; }, "state change repaints");
    changes ([] (auto& next) { next.reason = "preparing"; }, "reason change repaints");
    changes ([] (auto& next) { next.song = "new title"; }, "title change repaints");
    changes ([] (auto& next) { next.context.referenceIdentity = "new reference"; }, "same-name Reference swap repaints");
    changes ([] (auto& next) { ++next.context.referenceRevision; }, "Reference epoch change repaints");
    changes ([] (auto& next) { next.context.playing = true; }, "playback start without new facts repaints");
    changes ([] (auto& next) { ++next.context.playbackRun; }, "new playback run without new facts repaints");
    FrameUpdate admission;
    check (admission.replace (Frame {}), "the first default frame still reaches paint");
    check (admission.replace (frame), "present a new ready frame");
    int repetitions = 0;
    for (int n = 0; n < 1000; ++n)
        repetitions += admission.replace (equal) ? 1 : 0;
    check (repetitions == 0, "production admission rejects all 1000 unchanged updates");
    auto play = equal; play.context.playing = true;
    check (admission.replace (play) && !admission.replace (play) && admission.current().context.playing,
           "one repaint request for observed play, none for subsequent equal updates");
    for (auto face : { Face::psr, Face::crest })
    {
        Frame ready;
        ready.face = face;
        ready.status = Status::ready;
        ready.context.playing = true;
        ready.context.playbackRun = 2;
        ready.context.sampleRate = 48000;
        ready.context.channels = 2;
        ready.context.pairRevision = 17;
        ready.context.pairState = 2;
        ready.own = 10.0; ready.pre = 12.0; ready.liveWindowPending = face == Face::psr;
        Frame busy = ready;
        busy.liveMetricBusy = true;
        busy.context.pairState = -1;
        busy.own = busy.pre = missing; busy.liveWindowPending = false;
        FrameUpdate display;
        display.replace (ready);
        check (!display.replace (busy) && display.current().pre == 12.0 && display.current().own == 10.0,
               "a contended POST metric read does not publish new values or remove PRE");
        check (display.current().liveWindowPending == ready.liveWindowPending,
               "busy preserves the previously accepted comparison reason");
        auto invalid = busy; invalid.liveMetricBusy = false; invalid.own = 11.0;
        check (display.replace (invalid) && std::isnan (display.current().pre) && display.current().own == 11.0,
               "the next available Rust reading invalidates PRE without carrying its old value");
        const auto rejects = [&] (auto change, const char* message) {
            FrameUpdate newDisplay;
            newDisplay.replace (ready);
            auto updated = busy;
            change (updated);
            check (newDisplay.replace (updated) && std::isnan (newDisplay.current().pre), message);
        };
        rejects ([=] (auto& f) { f.face = face == Face::psr ? Face::crest : Face::psr; }, "changed face rejects busy values");
        rejects ([] (auto& f) { f.context.sampleRate = 44100; }, "changed format rejects busy values");
        rejects ([] (auto& f) { ++f.context.pairRevision; }, "changed pair authority rejects busy values");
        rejects ([] (auto& f) { f.context.pairState = 0; }, "observed unpaired state rejects busy values");
        rejects ([] (auto& f) { f.ownIsPre = true; }, "changed role rejects busy values");
        rejects ([] (auto& f) { ++f.context.playbackRun; }, "changed playback rejects busy values");
        rejects ([] (auto& f) { f.liveMetricBusy = false; }, "missing handle is not contention and clears PRE");
    }
    FrameUpdate held;
    const auto origin = FrameUpdate::Clock::time_point {};
    const auto at = [&] (int ms) { return origin + std::chrono::milliseconds (ms); };
    Frame sample;
    sample.status = Status::ready;
    sample.context.playing = true;
    sample.own = 10.0;
    held.replace (sample, at (0));
    for (int i = 1; i <= 10; ++i)
    {
        sample.own = 10.0 + i;
        held.replace (sample, at (i * 40));
    }
    check (held.current().readoutOwn == 10.0 && held.current().own == 20.0,
           "hold numeric readout without slowing needle frames");
    sample.own = 21.0;
    held.replace (sample, at (500));
    check (held.current().readoutOwn == 21.0, "refresh the numeric readout at 500 ms");
    sample.context.playing = false;
    sample.own = 22.0;
    held.replace (sample, at (501));
    check (held.current().readoutOwn == 22.0, "stop flushes the final numeric value immediately");
    sample.own = missing;
    held.replace (sample, at (502));
    sample.own = 23.0;
    held.replace (sample, at (503));
    check (held.current().readoutOwn == 23.0, "first available numeric value is immediate");
    frame.own = 0.0;
    changes ([] (auto& next) { next.own = -0.0; }, "preserve signed zero until the painter");
    changes ([] (auto& next) { next.own = 0.001; }, "unequal values are not rounded for the cache");
}
}
