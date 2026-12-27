#include "ContentAnalysisProductFixture.h"
#include "LiveBlindStatusProductChecks.h"
#include "ReaperAlignProductTest.h"
#include "ReaperW5AcceptedCoverageTest.h"
#include "ReaperW5LinearRangeTest.h"
using namespace content_analysis_product;
using namespace hypha::live_compare;
int main (int argc, char** argv)
try
{
    const auto started = hypha::tests::AnalysisTestClock::now();
    require (argc == 2, "explicit mono/stereo layout");
    ReferenceValidationStorageSandbox sandbox;
    hypha::pre_display::Controller::placeUnderForTest (sandbox.directory());
    juce::ScopedJuceInitialiser_GUI initialise;
    // Match this CTest item's 90-second watchdog, including setup and all waits.
    const int channels = juce::String (argv[1]) == "mono" ? 1 : 2;
    {
        Fixture fixture (channels, "missing", false, true,
                         hypha::tests::analysisPhaseDeadline (started, 90));
        auto& post = *fixture.post;
        fixture.until ([&] { return post.setPairCandidate (fixture.pre->instanceId(), {}); }, "select PRE");
        require (post.startLiveCompare() == StartResult::started, "REAPER LISTEN starts");
        post.selectLiveComparePre (true); fixture.auditionAllowed = true;
        fixture.until ([&] { return post.liveCompareStatus().preAudible; }, "compensated project calibrates PRE");
        fixture.postClock.positionAvailable = false;
        fixture.auditionAllowed = false; // the entire missing block must be bit-identical POST
        fixture.block();
        require (! post.liveCompareStatus().preAudible, "one missing project block removes named PRE immediately");
        fixture.postClock.positionAvailable = true;
        fixture.auditionAllowed = true;
        require (post.liveCompareStatus().preSelected, "missing position retains explicit PRE selection");
        fixture.until ([&] { return post.liveCompareStatus().preAudible; }, "named PRE automatically reacquires proof");
        MatchResult measured;
        fixture.until ([&] { measured = post.measureLiveCompare(); return measured.ok(); }, "REAPER MATCH window");
        require (std::abs (measured.measuredDb) < 0.01, "same physical content MATCH is zero dB");
        const auto plan = planMatch (measured, 0.0);
        require (post.applyLiveCompareMatch (plan, MatchChoice::basis), "explicit MATCH applies");
        fixture.until ([&] { return post.liveCompareStatus().matched; }, "MATCH current receipt");
        require (post.beginLiveBlind() == StartResult::started, "MATCH to BLIND");
        fixture.until ([&] { post.serviceLiveBlind(); return post.liveBlindStatus().stage == BlindStage::active; }, "BLIND active");
        require (post.selectLiveBlind (1), "anonymous source 1");
        fixture.until ([&] { post.serviceLiveBlind(); return LiveTimingFixtureAccess::audible (post) == 1; }, "source 1 receipt");
        require (post.selectLiveBlind (2), "anonymous source 2");
        fixture.until ([&] { post.serviceLiveBlind(); return LiveTimingFixtureAccess::audible (post) == 2; }, "source 2 receipt");
        const auto command = LiveTimingFixtureAccess::command (post);
        require (post.selectLiveBlind (command.firstPre() ? 1 : 2), "choose anonymous PRE before proof loss");
        fixture.until ([&] { return post.liveCompareStatus().preAudible; }, "anonymous PRE audible");
        const auto trial = post.liveBlindStatus().trial;
        const auto gain = post.liveCompareStatus().gain;
        fixture.postClock.positionAvailable = false;
        fixture.auditionAllowed = false;
        const auto beforeMissing = fixture.callbacks;
        const auto beforeNanos = fixture.wallClock.nanos();
        fixture.block();
        require (fixture.callbacks == beforeMissing + 1
            && fixture.wallClock.nanos() - beforeNanos >= 21'333'333
            && fixture.wallClock.nanos() - beforeNanos <= 21'333'334,
            "exactly one ordinary 2048-frame callback at 96 kHz, without a wall gap");
        require (post.liveCompareStatus().observation == RecoveryReason::projectClockMissing,
                 "the callback records the missing project witness as a recoverable observation");
        // One 2048-frame callback at 96 kHz (21.3 ms) of POST is too brief to disclose; the second (42.7 ms in all) is.
        for (int i = 0; i < 2; ++i)
        {
            const auto waiting = post.liveBlindStatus();
            require (waiting.stage == BlindStage::active && waiting.trial.epoch == trial.epoch
                && waiting.trial.selected == trial.selected && waiting.trial.firstPre == trial.firstPre
                && waiting.trial.usedPostFallback == (i == 1) && !post.liveCompareStatus().preAudible,
                "missing proof outputs POST while preserving the anonymous assignment; only an audible run is a fallback fact");
            post.serviceLiveBlind();
            if (i == 0) fixture.block();
        }
        fixture.postClock.positionAvailable = true;
        fixture.auditionAllowed = true;
        fixture.until ([&] { post.serviceLiveBlind(); return post.liveCompareStatus().preAudible; },
                       "fresh proof automatically restores anonymous PRE");
        const auto recoveredGain = post.liveCompareStatus().gain;
        require (post.liveBlindStatus().trial.epoch == trial.epoch
            && std::memcmp (&recoveredGain, &gain, sizeof (gain)) == 0,
                 "recovered BLIND keeps its epoch and approved gain");
        post.finishLiveCompare();
        fixture.until ([&] { return !post.liveCompareStatus().finishing; }, "END completes");

        fixture.auditionAllowed = false; // Fixture::process checks every original PCM sample.
        auto& watch = LiveTimingFixtureAccess::w5Watch (post);
        W5Admission row;
        while (watch.read.load() != watch.write.load()) watch.pop (row);
        fixture.until ([&] { return watch.pop (row); }, "ordinary Watch admits the selected live PRE");
        static struct {
            KirinHyphaProcessorBase* post = nullptr;
            unsigned writes = 0;
            bool crossed = false;
        } restore;
        restore.post = &post;
        beforeW5PeerCheckForTest = [] (RingHeader&) {
            restore.writes = LiveTimingFixtureAccess::w5Watch (*restore.post).write.load();
            LiveTimingFixtureAccess::completeW5RestoreFence (*restore.post);
            restore.crossed = true;
        };
        fixture.until ([] { return restore.crossed; }, "POST restore crosses PRE's Watch recheck");
        beforeW5PeerCheckForTest = nullptr;
        restore.post = nullptr;
        require (watch.write.load() == restore.writes && watch.invalidThrough.load() == post.hostProcessHeartbeatValue(),
                 "POST restore invalidates this callback without publishing its stale receipt");
        while (watch.read.load() != watch.write.load()) watch.pop (row);
        fixture.until ([&] { return watch.pop (row); }, "new POST ticket admits ordinary Watch again");
        const auto writes = watch.write.load();
        static bool changed = false;
        beforeW5PeerCheckForTest = [] (RingHeader& header) {
            // Mono advances PRE's timing generation. Stereo publishes PRE's close flag.
            if (header.w5Channels.load() == 1)
                header.timing.generation.fetch_add (1, std::memory_order_release);
            else
                header.ownerClosed.store (1, std::memory_order_release);
            changed = true;
        };
        fixture.until ([] { return changed; }, "PRE changes between observation and Watch commit");
        beforeW5PeerCheckForTest = nullptr;
        require (watch.write.load() == writes && watch.invalidThrough.load() == post.hostProcessHeartbeatValue(),
                 "changed PRE invalidates this callback without publishing its stale receipt");
    } // End this host before another fixture owns the synthetic callback clock.
    reaper_w5_coverage_test::check();
    w5_linear_range_test::run();
    for (const auto origin : { std::int64_t (1) << 40, -(std::int64_t (1) << 40) })
        reaper_align_product::check (channels, origin);
    std::cout << "REAPER LISTEN/MATCH/BLIND product " << argv[1] << " PASS\n";
}
catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
