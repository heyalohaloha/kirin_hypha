#pragma once
#include "../src/HyphaLanguage.h"
#include <memory>

#include "../src/HyphaObservatoryView.h"
#include "../src/HyphaSnapshotSource.h"
#include "CandidateProductHost.h"
#include "FixtureTickNotification.h"
#include <chrono>
#include <cmath>
#include <iostream>
#include <limits>

namespace hypha::tests
{
// The PRE window reads its own processor: the same stop must settle its MAX TP, not leave a bound.
template <typename Processor, typename Tick, typename Require>
void verifyPreStoppedMaximum (Processor& pre, Tick tick, Require require)
{
    snapshots::Source source (pre);
    const std::unique_ptr<observatory::View> view (new observatory::View (observatory::Role::pre));
    view->setSize (600, 400);
    view->onStoppedMaximumHost = [&pre] { return pre.hasFreshHostStopForMaximumPeak(); };
    const auto deadline = juce::Time::getMillisecondCounterHiRes() + 8000.0;
    KirinObservatoryFrame frame {};
    KirinMeterSessionV2 coverage {};
    bool exact = false;
    while (! exact && juce::Time::getMillisecondCounterHiRes() < deadline && tick (deadline))
    {
        if (source.session (coverage) != KIRIN_SNAPSHOT_SUCCESS || ! pre.pollObservatoryFrame (frame)) continue;
        view->setObservatoryFrame (frame, true);
        view->setSessionCoverage (coverage);
        exact = view->stoppedMaximumCoverage().has_value() && view->sessionMaximumBoundText().isEmpty();
    }
    if (! exact)
        std::cerr << "PRE MAX TP stalled: witness=" << pre.hasFreshHostStopForMaximumPeak()
                  << " receipt=" << unsigned (coverage.reserved[0]) << " pending=" << coverage.pending_frames
                  << " state=" << unsigned (coverage.session.state) << '\n';
    require (exact, "PRE shows its final MAX TP after the host stop");
    std::cout << "MAX_TP_PRE stop exact PASS\n";
}

template <typename Require>
void verifyMaximumPeakResumeProduct (Require require)
{
    using namespace live_compare;
    ProductTestClock wall;
    CandidateHost<Require> host (wall, require, 2, 512);
    host.processorTimers = true;
    auto& post = host.post();
    post.setMeterContextPreference (meter_context::MeterContext::twoMix, false);
    host.pair();
    require (post.getBypassParameter() != nullptr, "MAX TP fixture has normal host bypass");
    snapshots::Source source (post);
    const std::unique_ptr<observatory::View> viewHeap (new observatory::View(observatory::Role::post));
    auto& view = *viewHeap;
    view.setSize (600, 400);
    view.onStoppedMaximumHost = [&] { return post.hasFreshHostStopForMaximumPeak(); };
    const auto playing = [&] (bool value) { for (auto& clock : host.clocks) clock.playing = value; };
    FixtureTickNotification nextBlock { 2 };
    const auto tick = [&] (double deadline) {
        const bool candidate = post.candidateCompareActive() || post.candidateReturning();
        host.render (1, candidate, false, false);
        return nextBlock.before (deadline);
    };
    const auto waitFor = [&] (auto predicate, const char* diagnosis) {
        // C++ clocks are fixture-driven. Rust publishes asynchronously; wait for actual exact
        // coverage, not the passage of a fake clock or the mere disappearance of a UI label.
        const auto deadline = juce::Time::getMillisecondCounterHiRes() + 8000.0;
        KirinMeterSessionV2 frame {};
        for (int block = 0; block < 1'200 && juce::Time::getMillisecondCounterHiRes() < deadline; ++block)
        {
            if (!tick (deadline)) break;
            if (source.session (frame) == KIRIN_SNAPSHOT_SUCCESS && predicate (frame))
                return frame;
        }
        std::cerr << "MAX TP resume stalled: " << diagnosis << " generation=" << frame.session.generation
                  << " active=" << frame.session.active_frames << " processed=" << frame.processed_frames
                  << " pending=" << frame.pending_frames << " status=" << unsigned (frame.summary_status)
                  << " signal=" << unsigned (post.signalStateLive()) << " returning=" << post.candidateReturning()
                  << " held=" << post.candidateTailPending() << '\n';
        require (false, diagnosis);
        return frame;
    };
    const auto withCoverage = [&] (const KirinMeterSessionV2& receipt) {
        KirinObservatoryFrame frame {};
        if (! post.pollObservatoryFrame (frame)) return false;
        if (frame.meter.generation != receipt.session.generation
            || frame.meter.measurement_epoch != receipt.session.measurement_epoch
            || frame.meter.active_frames > receipt.session.active_frames) return false;
        view.setObservatoryFrame (frame, true);
        view.setSessionCoverage (receipt);
        return true;
    };

    enum class Edge { stop, bypass, offline, listenEnd, candidateEnd };
    for (const auto edge : { Edge::stop, Edge::bypass, Edge::offline, Edge::listenEnd, Edge::candidateEnd })
    {
        const char* label = edge == Edge::stop ? "stop" : edge == Edge::bypass ? "bypass"
            : edge == Edge::offline ? "offline" : edge == Edge::listenEnd ? "LISTEN END" : "A/B END";
        if (edge == Edge::listenEnd)
            require (post.startLiveCompare() == StartResult::started, "genuine LISTEN admission");
        const auto before = waitFor ([] (const auto& frame) {
            return frame.processed_frames >= 4'800 && frame.pending_frames > 0
                && std::isfinite (frame.session.max_true_peak);
        }, "prime a finite exact prefix and an unprocessed subchunk");

        if (edge == Edge::candidateEnd)
        {
            require (post.startCandidateCompare (host.pre2().instanceId(), true) == StartResult::started,
                     "genuine synth-only A/B admission");
            const auto replaced = host.replacementBlocks;
            const auto deadline = juce::Time::getMillisecondCounterHiRes() + 8000.0;
            for (int block = 0; block < 250 && host.replacementBlocks == replaced; ++block)
                if (!tick (deadline)) break;
            require (host.replacementBlocks > replaced && post.candidateMeasurementIsolated(),
                     "A/B actually replaced input while protecting ordinary MAX TP");
        }
        if (edge == Edge::listenEnd || edge == Edge::candidateEnd)
        {
            post.finishLiveCompare();
            require (! post.liveCompareStatus().active, "actual END withdraws comparison ownership");
        }
        if (edge == Edge::bypass) post.getBypassParameter()->setValue (1.0f);
        else if (edge == Edge::offline) post.setNonRealtime (true);
        else playing (false);

        if (edge != Edge::offline)
        {
            std::cout << "MAX TP coverage edge " << (edge == Edge::stop ? "stop" : edge == Edge::bypass ? "bypass"
                : edge == Edge::listenEnd ? "listen-end" : "candidate-end") << '\n';
            waitFor ([&] (const auto& frame) {
                if (frame.session.generation != before.session.generation
                    || frame.summary_status != KIRIN_SESSION_SUMMARY_COMPLETE
                    || frame.session.state != KIRIN_METER_SESSION_PAUSED
                    || frame.pending_frames != 0 || frame.processed_frames != frame.session.active_frames
                    || frame.session.observed_frames != frame.session.active_frames
                    || ! withCoverage (frame) || ! view.settledPausedCoverage()) return false;
                const bool exact = view.stoppedMaximumCoverage().has_value();
                const bool lower = view.sessionMaximumBoundText().isNotEmpty();
                if (edge == Edge::stop) return exact && ! lower;
                if (edge == Edge::bypass) return ! exact && lower;
                // LISTEN/A-B END does not itself confer stop. The fixture stops separately.
                return exact || lower;
            }, "settled EBU coverage does not certify a host Stop or bypass MAX TP");
            if (edge == Edge::stop)
            {
                verifyPreStoppedMaximum (host.pre1(), tick, require);
                KirinObservatoryFrame fixtureFrame {};
                KirinMeterSessionV2 fixtureCoverage {};
                require (post.pollObservatoryFrame (fixtureFrame)
                         && source.session (fixtureCoverage) == KIRIN_SNAPSHOT_SUCCESS
                         && withCoverage (fixtureCoverage), "capture current stopped test fixture");
                auto readyFrame = fixtureFrame;
                readyFrame.lra_state = KIRIN_LRA_READY;
                auto ready = fixtureCoverage;
                ready.session.lufs_i = -23.0;
                ready.session.lra = 4.0;
                view.setObservatoryFrame (readyFrame, true);
                view.setSessionCoverage (ready);
                require (view.settledPausedCoverage() && view.stoppedMaximumCoverage()
                         && view.sessionSummaryScope().isEmpty(),
                         "all four stopped values have no extra text");
                auto incomplete = ready;
                incomplete.session.lra = std::numeric_limits<double>::quiet_NaN();
                view.setSessionCoverage (incomplete);
                require (view.sessionSummaryScope() == "LRA pending.",
                         "missing LRA must not be hidden by complete input coverage");
                {
                    const i18n::ScopedLanguage japanese (i18n::Language::japanese);
                    require (i18n::tr (view.sessionSummaryScope()) == juce::String::fromUTF8 (u8"LRAは未確定"),
                             "limited stopped measurement has the exact short Japanese label");
                }
                auto noPeak = ready;
                noPeak.reserved[0] = 0;
                noPeak.session.max_true_peak = std::numeric_limits<double>::quiet_NaN();
                view.setSessionCoverage (noPeak);
                require (view.sessionSummaryScope() == "Final peak pending."
                         && view.sessionMaximumBoundText().isEmpty(),
                         "confirmed stop without a finite prefix keeps its limitation and no TP lower bound");
                view.setSessionCoverage (ready);
                wall.advance (std::chrono::milliseconds (251));
                require (view.settledPausedCoverage() && ! view.sessionSummaryPending(),
                         "expired stop receipt leaves real EBU I/LRA coverage intact");
                require (! view.stoppedMaximumCoverage() && view.sessionMaximumBoundText().isNotEmpty(),
                         "no host callbacks cannot keep an exact stop witness");
                require (view.sessionSummaryScope() == "Checking DAW stop. MAX TP is a lower bound.",
                         "expired native stop evidence explains the retained lower bound");
                require (tick (juce::Time::getMillisecondCounterHiRes() + 8000.0)
                         && view.stoppedMaximumCoverage().has_value() && view.sessionSummaryScope().isEmpty(),
                         "a fresh stopped callback restores the exact readings without a status notice");
                require (withCoverage (fixtureCoverage), "restore the actual fixture coverage before live re-entry");
            }
        }
        else require (tick (juce::Time::getMillisecondCounterHiRes() + 8000.0), "offline host tick arrives"); // No fake pause.

        // Do not switch measurement/coverage modes or force a candidate return receipt. An A/B
        // blocked by an unverified original input must stay held; this fixture gives real clean A.
        post.getBypassParameter()->setValue (0.0f);
        post.setNonRealtime (false);
        playing (true);
        if (edge == Edge::stop)
        {
            // Keep the old Rust PAUSED packet deliberately; new host evidence must supersede it.
            require (tick (juce::Time::getMillisecondCounterHiRes() + 8000.0), "resume callback");
            require (! view.stoppedMaximumCoverage() && view.sessionMaximumBoundText().isNotEmpty(),
                     "first playing block cannot reuse the paused receipt");
            host.inputScale = 0.0f;
            host.render (300, false, false, false); // 3.2 s / 48 kHz; transport still runs
            require (post.isPlaying() && ! post.hasFreshHostStopForMaximumPeak()
                     && ! view.stoppedMaximumCoverage(), "musical silence is not a transport stop");
            host.inputScale = 1.0f;
        }
        const auto after = waitFor ([&] (const auto& frame) {
            return ! post.candidateMeasurementIsolated() && ! post.candidateTailPending()
                && frame.session.generation == before.session.generation
                && frame.session.measurement_epoch == before.session.measurement_epoch
                && frame.processed_frames > before.processed_frames
                && frame.summary_status == KIRIN_SESSION_SUMMARY_COMPLETE
                && std::isfinite (frame.session.max_true_peak)
                && withCoverage (frame) && ! view.sessionSummaryPending()
                && view.sessionMaximumBoundText().isEmpty();
        }, label);
        std::cout << "MAX_TP_RESUME " << label << " " << before.processed_frames
                  << " -> " << after.processed_frames << " COMPLETE\n";
    }
}
}
