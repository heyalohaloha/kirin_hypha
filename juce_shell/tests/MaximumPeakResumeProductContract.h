#pragma once

#include "../src/HyphaObservatoryView.h"
#include "../src/HyphaSnapshotSource.h"
#include "CandidateProductHost.h"
#include "FixtureTickNotification.h"
#include <chrono>
#include <cmath>
#include <iostream>

namespace hypha::tests
{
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
    observatory::View view (observatory::Role::post);
    view.setSize (600, 400);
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
            waitFor ([&] (const auto& frame) {
                return frame.session.generation == before.session.generation
                    && frame.summary_status == KIRIN_SESSION_SUMMARY_PENDING_TAIL
                    && withCoverage (frame) && view.sessionSummaryPending()
                    && view.sessionMaximumBoundText().isNotEmpty();
            }, "stopped or bypassed finite subchunk is honestly shown as a lower bound");
        }
        else require (tick (juce::Time::getMillisecondCounterHiRes() + 8000.0), "offline host tick arrives"); // No fake pause.

        // Do not switch measurement/coverage modes or force a candidate return receipt. An A/B
        // blocked by an unverified original input must stay held; this fixture gives real clean A.
        post.getBypassParameter()->setValue (0.0f);
        post.setNonRealtime (false);
        playing (true);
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
