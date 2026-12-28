#pragma once

#include "../src/HyphaCaptureHistoryGeometry.h"
#include "../src/HyphaLanguage.h"
#include "../src/HyphaObservatoryView.h"
#include "../src/HyphaTextStyle.h"

#include <cstdlib>
#include <memory>

namespace hypha::tests
{
template <typename Check>
void verifyDeltaHistoryClock (Check check)
{
    using namespace observatory;
    const i18n::ScopedLanguage japanese (i18n::Language::japanese);
    const auto view = std::make_unique<View> (Role::post);
    view->setSize (900, 600);
    view->setDomain (Domain::level);
    view->setTarget (ObservationTarget::delta);
    view->levelSplit.setPosition (level_split::standardPosition);

    KirinObservatoryFrame frame {};
    frame.version = KIRIN_OBSERVATORY_FRAME_VERSION;
    frame.comparison_identity = 23;
    frame.meter.sample_rate = 48000;
    frame.meter.channels = 2;
    frame.meter.lufs_m = -12.0;
    frame.delta.lufs = 6.0;
    std::vector<KirinMeterHistoryEntry> rows;
    const auto append = [&] (unsigned tick, unsigned run)
    {
        auto& row = rows.emplace_back();
        row.run_id = run;
        row.first_observed_frames = row.last_observed_frames = tick * 4800u;
        row.observation_count = 1;
        row.resolution = KIRIN_METER_HISTORY_10_HZ;
        row.lufs_m = { 6.0, 6.0, 6.0 };
    };
    for (unsigned tick = 1; tick <= 100; ++tick) append (tick, 1);

    struct Scene { juce::Image image; juce::StringArray words; };
    const auto renderAt = [&] (unsigned tick, bool pairedNow, bool paused = false)
    {
        frame.signal_state = paused ? KIRIN_SIGNAL_STATE_INACTIVE : KIRIN_SIGNAL_STATE_ACTIVE;
        frame.meter.state = paused ? KIRIN_METER_SESSION_PAUSED : KIRIN_METER_SESSION_ACTIVE;
        frame.meter.observed_frames = frame.meter.active_frames = tick * 4800u;
        frame.delta_available = pairedNow ? 1 : 0;
        frame.delta.mode = pairedNow ? KIRIN_DELTA_MODE_ACTIVE : KIRIN_DELTA_MODE_STALE;
        frame.comparison_state = pairedNow ? KIRIN_COMPARISON_STATE_ACTIVE : KIRIN_COMPARISON_STATE_PREPARING;
        frame.comparison_reason = pairedNow ? KIRIN_COMPARISON_REASON_NONE : KIRIN_COMPARISON_REASON_AWAITING_MEASUREMENT;
        view->setObservatoryFrame (frame, true);
        view->setHistory (rows);
        text_style::ShownTextLog log;
        juce::Image image (juce::Image::RGB, 900, 600, true);
        juce::Graphics graphics (image);
        view->paintEntireComponent (graphics, true);
        return Scene { image, log.texts() };
    };
    const auto live = renderAt (100, true);
    const auto plot = capture_history::layoutFor (view->levelHistoryBoundsForTest(), view->levelSplit.headerExtra()).sharedPlot;
    const auto x = [&] (float age) { return plot.getRight() - plot.getWidth() * age / 60.0f; };
    const auto y = plot.getY() + plot.getHeight() * 0.25f; // +6 LU on the ±12 scale
    const auto ink = [&] (const Scene& scene, float age, bool dot = false)
    {
        for (int i = -2; i <= 2; ++i)
            for (int j = -2; j <= 2; ++j)
            {
                const auto c = scene.image.getPixelAt (juce::roundToInt (x (age)) + i, juce::roundToInt (y) + j);
                if (dot ? c.getBlue() > c.getRed() + 32 : c.getRed() > 150 && c.getRed() > c.getBlue() + 45)
                    return true;
            }
        return false;
    };
    const auto badge = [] (const Scene& scene)
    {
        return std::any_of (scene.words.begin(), scene.words.end(), [] (const auto& word) {
            return word.startsWith ("NOW  ") || word.startsWith ("LAST  ");
        });
    };
    for (const auto behind : { 1u, 3u, 9u })
    {
        const auto late = renderAt (100 + behind, true);
        check (badge (late) && ink (late, static_cast<float> (behind) * 0.1f, true),
               "a pair that arrives a few cells late does not blink");
    }
    check (! badge (renderAt (111, true)), "a pair older than one second is not NOW");
    const auto five = renderAt (150, false);
    if (const auto* dir = std::getenv ("KIRIN_LEVEL_NOW_PICTURES"))
    {
        juce::FileOutputStream stream (juce::File (dir).getChildFile ("level-delta-ja-300.png"));
        check (stream.openedOk() && stream.setPosition (0) && stream.truncate().wasOk()
               && juce::PNGImageFormat().writeImageToStream (five.image, stream), "save LEVEL delta image");
    }
    check (live.words.contains (text_style::shownText ("NOW  +6.0")) && ink (live, 0, true), "current +6 LU at 10 s");
    check (ink (five, 5.2f) && ink (five, 14) && ! ink (five, 2) && ! ink (five, 0, true)
           && ! ink (five, 5, true) && ! badge (five), "POST at 15 s leaves five seconds blank");
    const auto paused = renderAt (150, false, true);
    check (ink (paused, 5.2f) && ink (paused, 14) && ! ink (paused, 2) && ! badge (paused),
           "pause holds the POST cutoff");
    const auto resumed = renderAt (170, false);
    check (ink (resumed, 7.2f) && ! ink (resumed, 5.2f), "resume scrolls from the paused cutoff");
    const auto edge = renderAt (700, false);
    check (! ink (edge, 59) && ! ink (edge, 60, true) && ! badge (edge), "sixty-second boundary is not NOW");
    const auto expired = renderAt (701, false);
    check (! ink (expired, 60) && ! ink (expired, 59) && ! ink (expired, 2)
           && ! ink (expired, 0, true) && ! badge (expired), "older than sixty seconds leaves no line or dot");

    // A new pass with a short gap, followed by a longer loss and a fresh run.
    rows.clear();
    for (unsigned tick = 702; tick <= 801; ++tick) append (tick, 2);
    const auto wrap = renderAt (802, false);
    check (ink (wrap, 4) && ! ink (wrap, 0, true) && ! badge (wrap), "wrap keeps the old trace without NOW");
    for (unsigned tick = 803; tick <= 810; ++tick) append (tick, 3);
    for (unsigned tick = 852; tick <= 862; ++tick) append (tick, 3);
    const auto back = renderAt (862, true);
    check (ink (back, 8) && ! ink (back, 3) && ink (back, 0, true) && badge (back),
           "fresh delta restarts at NOW without a bridge");

    const auto click = [&] (float age)
    {
        const juce::Point<float> point (x (age), y);
        const auto now = juce::Time::getCurrentTime();
        view->mouseDown ({ juce::Desktop::getInstance().getMainMouseSource(), point,
                           juce::ModifierKeys::leftButtonModifier, 0, 0, 0, 0, 0,
                           view.get(), view.get(), now, point, now, 1, false });
    };
    const auto late = renderAt (912, false);
    check (ink (late, 5.5f) && ! ink (late, 1), "last short run follows POST");
    click (1);
    check (! view->historyHeldForTest(), "empty time cannot be selected");
    click (5.5f);
    check (view->historyHeldForTest(), "select the shifted trace");
    const auto pinned = renderAt (962, false);
    check (ink (pinned, 5.2f) && ! ink (pinned, 1) && ! ink (pinned, 0, true),
           "manual hold retains the selected POST cutoff");
}
}
