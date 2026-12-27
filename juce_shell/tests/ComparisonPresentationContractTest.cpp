#include <memory>
#include "ComparisonPresentationContractTest.h"

#include "../src/HyphaComparisonPresentation.h"
#include "../src/HyphaLiveCompareFooter.h"

namespace {
using MatchFooter = hypha::observatory::LiveCompareFooter;
static_assert (MatchFooter {}.heldMatchHelp() == nullptr);
constexpr auto heldMatchFooter = [] { MatchFooter f; f.matchHeld = true; return f; }();
static_assert (heldMatchFooter.heldMatchHelp() != nullptr);
constexpr auto offMatchFooter = [] { auto f = heldMatchFooter; f.matchOff = true; return f; }();
static_assert (offMatchFooter.heldMatchHelp() == nullptr);
}

#include "../src/HyphaObservatoryView.h"
#include "../src/HyphaLanguage.h"
#include "../src/HyphaTextStyle.h"

#include <cstdlib>
#include <iostream>

namespace hypha::tests::comparison_presentation_contract
{
namespace
{
void require (bool condition, const char* expression, int line)
{
    if (condition)
        return;
    std::cerr << "Comparison presentation contract failed at line " << line
              << ": " << expression << '\n';
    std::exit (EXIT_FAILURE);
}

std::uint64_t imageSignature (const juce::Image& image)
{
    std::uint64_t hash = 1469598103934665603ull;
    for (int y = 0; y < image.getHeight(); ++y)
        for (int x = 0; x < image.getWidth(); ++x)
        {
            hash ^= image.getPixelAt (x, y).getARGB();
            hash *= 1099511628211ull;
        }
    return hash;
}
}

#define KIRIN_COMPARISON_REQUIRE(expression) require ((expression), #expression, __LINE__)

void verifyPollRetention()
{
    for (const auto role : { observatory::Role::pre, observatory::Role::post })
    for (const auto language : { i18n::Language::english, i18n::Language::japanese })
    for (const auto scale : { 1.0, 1.25, 1.5 })
    {
        i18n::ScopedLanguage scoped (language);
        const std::unique_ptr<observatory::View> viewHeap (new observatory::View(role));
        auto& view = *viewHeap;
        view.setSize (static_cast<int> (300 * scale), static_cast<int> (200 * scale));
        view.setDomain (observatory::Domain::level);
        KirinObservatoryFrame frame {};
        frame.version = KIRIN_OBSERVATORY_FRAME_VERSION;
        frame.signal_state = KIRIN_SIGNAL_STATE_ACTIVE;
        frame.meter.state = KIRIN_METER_SESSION_ACTIVE;
        frame.meter.generation = 1u;
        frame.meter.measurement_epoch = 2u;
        frame.meter.sample_rate = 48000u;
        frame.meter.channels = 2u;
        frame.meter.observed_frames = 192000u;
        frame.meter.lufs_m = -20.0;
        frame.meter.lufs_s = -19.0;
        frame.delta_available = 1u;
        frame.delta.mode = KIRIN_DELTA_MODE_ACTIVE;
        frame.delta.lufs = 0.7;
        frame.delta.lufs_s = 0.5;
        frame.comparison_state = KIRIN_COMPARISON_STATE_ACTIVE;
        frame.comparison_reason = KIRIN_COMPARISON_REASON_NONE;
        frame.comparison_identity = 23u;
        frame.comparison_generation = 37u;
        view.setObservatoryFrame (frame, true);
        if (role == observatory::Role::post)
            view.setTarget (observatory::ObservationTarget::delta);
        juce::String before;
        {
            text_style::ShownTextLog log;
            KIRIN_COMPARISON_REQUIRE (view.createCaptureImage (view.getWidth(), view.getHeight()).isValid());
            before = log.texts().joinIntoString ("\n");
        }
        auto next = view.frameForPoll();
        next.meter.observed_frames += 4800u;
        next.meter.lufs_m = -22.0; // Independent absolute update, comparison acquisition busy.
        view.setObservatoryFrame (next, true);
        const auto& accepted = view.frameForPoll();
        KIRIN_COMPARISON_REQUIRE (accepted.meter.observed_frames == next.meter.observed_frames);
        KIRIN_COMPARISON_REQUIRE (accepted.meter.lufs_m == -22.0);
        KIRIN_COMPARISON_REQUIRE (accepted.delta.lufs == 0.7 && accepted.delta.lufs_s == 0.5);
        KIRIN_COMPARISON_REQUIRE (accepted.comparison_identity == 23u && accepted.comparison_generation == 37u);
        text_style::ShownTextLog log;
        KIRIN_COMPARISON_REQUIRE (view.createCaptureImage (view.getWidth(), view.getHeight()).isValid());
        if (role == observatory::Role::post)
            KIRIN_COMPARISON_REQUIRE (log.texts().joinIntoString ("\n") == before);
    }
}

// W5: draw the regular LEVEL surface, not the capture size's fixed layout.
static void verifyJoinStalledLevelAtEverySize()
{
    using namespace observatory;
    for (const auto language : { i18n::Language::english, i18n::Language::japanese })
    for (const auto preset : sizePresets)
    {
        i18n::ScopedLanguage scoped (language);
        const auto viewHeap = std::make_unique<View> (Role::post);
        auto& view = *viewHeap;
        view.setSize (preset.width, preset.height);
        view.setDomain (Domain::level);
        view.setTarget (ObservationTarget::delta);
        KirinObservatoryFrame frame {};
        frame.version = KIRIN_OBSERVATORY_FRAME_VERSION;
        frame.signal_state = KIRIN_SIGNAL_STATE_ACTIVE;
        frame.meter.state = KIRIN_METER_SESSION_ACTIVE;
        frame.meter.generation = 1u;
        frame.meter.measurement_epoch = 2u;
        frame.meter.channels = 2u;
        frame.meter.sample_rate = 48000u;
        frame.meter.active_frames = frame.meter.observed_frames = 192000u;
        frame.meter.lufs_m = -20.0;
        frame.meter.lufs_s = -19.0;
        frame.comparison_identity = 23u;
        frame.comparison_generation = 37u;
        frame.comparison_state = KIRIN_COMPARISON_STATE_PREPARING;
        frame.comparison_reason = KIRIN_COMPARISON_REASON_JOIN_STALLED;
        frame.delta.mode = KIRIN_DELTA_MODE_ACTIVE;
        const auto render = [&] (bool expectReason)
        {
            view.setObservatoryFrame (frame, true);
            juce::Image image (juce::Image::RGB, preset.width, preset.height, true);
            juce::Graphics g (image);
            text_style::ShownTextLog log;
            view.paintEntireComponent (g, true);
            // LEVEL's delta row states the condition with the next action (7cd7f7e73); where the
            // sentence does not fit, the short reason is drawn whole (never a cut sentence).
            const auto reason = text_style::shownText (comparison_presentation::levelCondition (
                KIRIN_COMPARISON_STATE_PREPARING, KIRIN_COMPARISON_REASON_JOIN_STALLED, false, false));
            const auto brief = text_style::shownText (comparison_presentation::statusText (
                KIRIN_COMPARISON_STATE_PREPARING, KIRIN_COMPARISON_REASON_JOIN_STALLED));
            const auto drawn = juce::jmax (log.texts().indexOf (reason), log.texts().indexOf (brief));
            KIRIN_COMPARISON_REQUIRE ((drawn >= 0) == expectReason);
            if (drawn >= 0)
            {
                KIRIN_COMPARISON_REQUIRE (! log.areas()[static_cast<size_t> (drawn)].isEmpty());
                KIRIN_COMPARISON_REQUIRE (view.getLocalBounds().toFloat().contains (
                    log.areas()[static_cast<size_t> (drawn)]));
            }
            return imageSignature (image);
        };
        frame.delta.lufs = 11.0; frame.delta.lufs_s = 12.0;
        frame.delta.true_peak = 13.0; frame.delta.crest = 14.0;
        const auto unproved = render (true);
        // A different stale payload must not reach any of the readings beside the reason.
        frame.delta.lufs = -11.0; frame.delta.lufs_s = -12.0;
        frame.delta.true_peak = -13.0; frame.delta.crest = -14.0;
        KIRIN_COMPARISON_REQUIRE (render (true) == unproved);
        frame.delta_available = 1u;
        frame.comparison_state = KIRIN_COMPARISON_STATE_ACTIVE;
        frame.comparison_reason = KIRIN_COMPARISON_REASON_NONE;
        KIRIN_COMPARISON_REQUIRE (render (false) != unproved);
    }
}

// 同じ組の差の履歴は、いまの瞬間が比べられない間（ループの折り返し等）も消さない。
static void verifyHistoryStaysWhileThePairIsMeasuring()
{
    using namespace observatory;
    for (const auto language : { i18n::Language::english, i18n::Language::japanese })
    {
        i18n::ScopedLanguage scoped (language);
        const auto viewHeap = std::make_unique<View> (Role::post);
        auto& view = *viewHeap;
        view.setSize (900, 600);
        view.setDomain (Domain::level);
        view.setTarget (ObservationTarget::delta);
        KirinObservatoryFrame frame {};
        frame.version = KIRIN_OBSERVATORY_FRAME_VERSION;
        frame.signal_state = KIRIN_SIGNAL_STATE_ACTIVE;
        frame.meter.state = KIRIN_METER_SESSION_ACTIVE;
        frame.meter.sample_rate = 48000u;
        frame.meter.channels = 2u;
        frame.meter.observed_frames = frame.meter.active_frames = 192000u;
        frame.comparison_state = KIRIN_COMPARISON_STATE_PREPARING;
        frame.comparison_reason = KIRIN_COMPARISON_REASON_AWAITING_MEASUREMENT;
        frame.comparison_identity = 23u;
        view.setObservatoryFrame (frame, true);
        std::vector<KirinMeterHistoryEntry> entries (40);
        for (std::size_t index = 0; index < entries.size(); ++index)
        {
            auto& entry = entries[index];
            entry.run_id = 1u;
            entry.first_observed_frames = entry.last_observed_frames = 4800u * (index + 1u);
            entry.observation_count = 1u;
            entry.lufs_m = { -6.0, -6.0, -6.0 };
        }
        view.setHistory (entries);
        const auto empty = text_style::shownText ("No measured history yet");
        const auto texts = [&]
        {
            text_style::ShownTextLog log;
            KIRIN_COMPARISON_REQUIRE (view.createCaptureImage (view.getWidth(), view.getHeight()).isValid());
            juce::Image image (juce::Image::RGB, view.getWidth(), view.getHeight(), true);
            juce::Graphics graphics (image);
            view.paintEntireComponent (graphics, true);
            return log.texts();
        };
        KIRIN_COMPARISON_REQUIRE (! texts().contains (empty));
        // A different pair's rows are never kept: without a pair the history is not shown.
        frame.comparison_state = KIRIN_COMPARISON_STATE_REJECTED;
        frame.comparison_reason = KIRIN_COMPARISON_REASON_NO_PAIR;
        view.setObservatoryFrame (frame, true);
        KIRIN_COMPARISON_REQUIRE (texts().contains (empty));
        frame.comparison_state = KIRIN_COMPARISON_STATE_PREPARING;
        frame.comparison_reason = KIRIN_COMPARISON_REASON_AWAITING_MEASUREMENT;
        view.setObservatoryFrame (frame, true);
        view.setHistory ({});
        KIRIN_COMPARISON_REQUIRE (texts().contains (empty));
    }
}

void verify()
{
    verifyPollRetention();
    verifyJoinStalledLevelAtEverySize();
    verifyHistoryStaysWhileThePairIsMeasuring();
    KIRIN_COMPARISON_REQUIRE (
        comparison_presentation::statusText (
            KIRIN_COMPARISON_STATE_REJECTED,
            KIRIN_COMPARISON_REASON_LAYOUT_MISMATCH).contains ("MATCH PRE / POST BUS"));
    KIRIN_COMPARISON_REQUIRE (
        comparison_presentation::statusText (
            KIRIN_COMPARISON_STATE_PREPARING,
            KIRIN_COMPARISON_REASON_STALE).contains ("WAITING"));
    KIRIN_COMPARISON_REQUIRE (
        comparison_presentation::statusText (
            KIRIN_COMPARISON_STATE_HOLDING,
            KIRIN_COMPARISON_REASON_STALE).contains ("PREVIOUS MATCHED"));
    KIRIN_COMPARISON_REQUIRE (
        comparison_presentation::notifiesExplicitAction (
            KIRIN_COMPARISON_STATE_REJECTED,
            KIRIN_COMPARISON_REASON_LAYOUT_UNKNOWN));
    KIRIN_COMPARISON_REQUIRE (
        ! comparison_presentation::notifiesExplicitAction (
            KIRIN_COMPARISON_STATE_HOLDING,
            KIRIN_COMPARISON_REASON_STALE));
    KIRIN_COMPARISON_REQUIRE (
        comparison_presentation::statusText (
            KIRIN_COMPARISON_STATE_REJECTED,
            KIRIN_COMPARISON_REASON_LOCAL_INACTIVE).contains ("POST stopped"));
    KIRIN_COMPARISON_REQUIRE (
        ! comparison_presentation::notifiesExplicitAction (
            KIRIN_COMPARISON_STATE_REJECTED,
            KIRIN_COMPARISON_REASON_LOCAL_INACTIVE));

    const std::unique_ptr<observatory::View> postHeap (new observatory::View(observatory::Role::post));
    auto& post = *postHeap;
    post.setSize (300, 200);
    const auto watchCapture = post.createCaptureImage (600, 400);
    KirinRecordDisplay record {};
    record.phase = KIRIN_RECORD_DISPLAY_RESULT_HOLD;
    record.has_measure = 1u;
    record.has_session = 1u;
    record.has_delta = 1u;
    record.pair_matches_current = 1u;
    record.generation = 42u;
    record.measure.lufs_m = -17.2;
    record.measure.lufs_s = -16.8;
    record.measure.psr = 9.4;
    record.measure.crest = 11.1;
    record.measure.sharpness = 1.3;
    record.session.max_true_peak = -0.8;
    record.session.lufs_i = -16.1;
    record.delta.mode = KIRIN_DELTA_MODE_ACTIVE;
    record.delta.lufs = 0.7;
    record.delta.lufs_s = 0.5;
    record.delta.psr = -0.4;
    record.delta.crest = 0.2;
    record.delta.sharpness = 0.1;
    post.setTarget (observatory::ObservationTarget::delta);
    post.setRecordDisplay (record, true);
    KIRIN_COMPARISON_REQUIRE (post.recordDisplayShowingForTest());
    const auto recordCapture = post.createCaptureImage (600, 400);
    KIRIN_COMPARISON_REQUIRE (imageSignature (recordCapture) != imageSignature (watchCapture));
    for (const auto phase : { KIRIN_RECORD_DISPLAY_FINALIZING,
                             KIRIN_RECORD_DISPLAY_RESULT_HOLD,
                             KIRIN_RECORD_DISPLAY_UNAVAILABLE })
    {
        record.phase = static_cast<std::uint8_t> (phase);
        post.setRecordDisplay (record, true);
        const auto notice = post.footerStatusForTest();
        KIRIN_COMPARISON_REQUIRE (notice.isNotEmpty() && notice != "WAITING");
        for (const auto domain : { observatory::Domain::time, observatory::Domain::frequency,
                                   observatory::Domain::space })
        {
            post.setDomain (domain);
            KIRIN_COMPARISON_REQUIRE (! post.recordDisplayShowingForTest());
            KIRIN_COMPARISON_REQUIRE (post.footerStatusForTest() == notice);
        }
        post.setDomain (observatory::Domain::level);
        KIRIN_COMPARISON_REQUIRE (post.recordDisplayShowingForTest());
    }
    post.setRecordDisplay ({}, false);
    KIRIN_COMPARISON_REQUIRE (! post.recordDisplayShowingForTest());
    KirinObservatoryFrame stopped {};
    stopped.version = KIRIN_OBSERVATORY_FRAME_VERSION;
    stopped.signal_state = KIRIN_SIGNAL_STATE_INACTIVE;
    stopped.meter.state = KIRIN_METER_SESSION_ACTIVE; // The Audio stop can precede Measure publication.
    stopped.meter.active_frames = stopped.meter.observed_frames = 192000;
    stopped.meter.sample_rate = 48000;
    stopped.meter.lufs_m = -18.2;
    stopped.meter.lufs_i = -18.4;
    stopped.meter.max_true_peak = -9.1;
    stopped.comparison_state = KIRIN_COMPARISON_STATE_REJECTED;
    stopped.comparison_reason = KIRIN_COMPARISON_REASON_LOCAL_INACTIVE;
    post.setTarget (observatory::ObservationTarget::absolute);
    post.setObservatoryFrame (stopped, true);
    KIRIN_COMPARISON_REQUIRE (post.footerStatusForTest() == "HOLD");
    stopped.signal_state = KIRIN_SIGNAL_STATE_BYPASSED;
    post.setObservatoryFrame (stopped, true);
    KIRIN_COMPARISON_REQUIRE (post.footerStatusForTest() == "BYPASSED");
    // LIVE only while the meter advances: an ACTIVE meter frozen for a second is held.
    auto live = stopped;
    live.signal_state = KIRIN_SIGNAL_STATE_ACTIVE;
    live.comparison_state = KIRIN_COMPARISON_STATE_ACTIVE;
    live.comparison_reason = KIRIN_COMPARISON_REASON_NONE;
    post.setObservatoryFrame (live, true);
    KIRIN_COMPARISON_REQUIRE (post.footerStatusForTest() == "LIVE");
    live.meter_stalled = 1u;
    post.setObservatoryFrame (live, true);
    KIRIN_COMPARISON_REQUIRE (post.footerStatusForTest() == "HOLD");
    live.meter_stalled = 0u;
    // A Record past its first pass says where its TRACE ends, also in the folded status strip.
    KirinRecordDisplay recordingPass {};
    recordingPass.phase = KIRIN_RECORD_DISPLAY_LIVE;
    recordingPass.generation = 9u;
    post.setRecordDisplay (recordingPass, true);
    post.setObservatoryFrame (live, true);
    KIRIN_COMPARISON_REQUIRE (post.footerStatusForTest() == "LIVE");
    live.record_first_pass_only = 1u;
    post.setObservatoryFrame (live, true);
    KIRIN_COMPARISON_REQUIRE (post.footerStatusForTest() == "LIVE / TRACE: FIRST PASS ONLY");
    KIRIN_COMPARISON_REQUIRE (post.footerStatus() == post.footerStatusForTest());
    live.meter_stalled = 1u;
    post.setObservatoryFrame (live, true);
    KIRIN_COMPARISON_REQUIRE (post.footerStatusForTest() == "HOLD");
    post.setRecordDisplay ({}, false);
    // MEASURING and unverified timing are distinct; stop/replay is not a guarantee.
    for (const auto language : { i18n::Language::english, i18n::Language::japanese })
    {
        i18n::ScopedLanguage scoped (language);
        const auto waiting = comparison_presentation::statusText (
            KIRIN_COMPARISON_STATE_PREPARING, KIRIN_COMPARISON_REASON_AWAITING_MEASUREMENT);
        const auto stalled = comparison_presentation::statusText (
            KIRIN_COMPARISON_STATE_PREPARING, KIRIN_COMPARISON_REASON_JOIN_STALLED);
        KIRIN_COMPARISON_REQUIRE (stalled.isNotEmpty() && stalled != waiting);
        KIRIN_COMPARISON_REQUIRE (! stalled.contains ("STOP AND PLAY"));
        KIRIN_COMPARISON_REQUIRE (stalled.contains ("CHECK PATH"));
        KIRIN_COMPARISON_REQUIRE (comparison_presentation::levelCondition (
            KIRIN_COMPARISON_STATE_PREPARING, KIRIN_COMPARISON_REASON_JOIN_STALLED, false, false).contains ("same passage"));
        KIRIN_COMPARISON_REQUIRE ((language == i18n::Language::japanese)
                                  == (text_style::shownText (stalled) != stalled));
        for (const auto& footer : { juce::String ("LIVE / TRACE: FIRST PASS ONLY"),
                                    juce::String ("TRACE: 1ST PASS") })
            KIRIN_COMPARISON_REQUIRE ((language == i18n::Language::japanese)
                                      == (text_style::shownText (footer) != footer));
    }
    KIRIN_COMPARISON_REQUIRE (comparison_presentation::statusText (
        KIRIN_COMPARISON_STATE_HOLDING, KIRIN_COMPARISON_REASON_STALE).contains ("PREVIOUS MATCHED"));
    KIRIN_COMPARISON_REQUIRE (! comparison_presentation::statusText (
        KIRIN_COMPARISON_STATE_PREPARING, KIRIN_COMPARISON_REASON_STALE).contains ("PREVIOUS MATCHED"));
    KIRIN_COMPARISON_REQUIRE (! comparison_presentation::notifiesExplicitAction (
        KIRIN_COMPARISON_STATE_PREPARING, KIRIN_COMPARISON_REASON_JOIN_STALLED));
    KIRIN_COMPARISON_REQUIRE (comparison_presentation::spectrumStatusText (
        KIRIN_COMPARISON_STATE_PREPARING, KIRIN_COMPARISON_REASON_JOIN_STALLED).isEmpty());
    // A retained exact pair is stopped, never a request to select that PRE again.
    for (const auto language : { i18n::Language::english, i18n::Language::japanese })
    {
        i18n::ScopedLanguage scoped (language);
        for (const auto reason : { KIRIN_COMPARISON_REASON_LOCAL_INACTIVE,
                                   KIRIN_COMPARISON_REASON_PRE_INACTIVE })
        {
            stopped.signal_state = KIRIN_SIGNAL_STATE_INACTIVE;
            stopped.comparison_reason = static_cast<uint8_t> (reason);
            post.setTarget (observatory::ObservationTarget::delta);
            post.setObservatoryFrame (stopped, true);
            for (const auto domain : { observatory::Domain::level, observatory::Domain::time })
            {
                post.setDomain (domain);
                text_style::ShownTextLog log;
                const auto image = post.createCaptureImage (600, 400);
                KIRIN_COMPARISON_REQUIRE (image.isValid());
                const auto text = log.texts().joinIntoString ("\n");
                KIRIN_COMPARISON_REQUIRE (! text.contains ("NO MATCHING PRE"));
                KIRIN_COMPARISON_REQUIRE (! text.contains (juce::String::fromUTF8 ("対応PREなし")));
                if (domain == observatory::Domain::level)
                    KIRIN_COMPARISON_REQUIRE (log.texts().contains (text_style::shownText (
                        comparison_presentation::statusText (stopped.comparison_state,
                                                              stopped.comparison_reason))));
            }
        }
        stopped.comparison_reason = KIRIN_COMPARISON_REASON_NO_PAIR;
        post.setDomain (observatory::Domain::level);
        post.setObservatoryFrame (stopped, true);
        text_style::ShownTextLog unbound;
        post.createCaptureImage (600, 400);
        // LEVEL's delta row names the next action for a missing PRE (7cd7f7e73).
        KIRIN_COMPARISON_REQUIRE (unbound.texts().contains (text_style::shownText (comparison_presentation::levelCondition (
            stopped.comparison_state, stopped.comparison_reason, stopped.meter_stalled != 0, false))));
    }
}
}
