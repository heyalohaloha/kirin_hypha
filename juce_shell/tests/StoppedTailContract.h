#pragma once

// 止めた時、まだ点になっていない端の頭打ちと True Peak を、LEVEL と RUN の表示が同じ数で言う（表の行 370）。
#include "../src/HyphaChannelClipText.h"
#include "../src/HyphaLanguage.h"
#include "../src/HyphaObservatoryView.h"
#include "../src/HyphaRunSummary.h"
#include "../src/HyphaTextStyle.h"
#include "UiRefinementContract.h"

namespace hypha::tests::stopped_tail
{
inline std::vector<KirinMeterHistoryEntry> rows()
{
    std::vector<KirinMeterHistoryEntry> result (40);
    for (size_t i = 0; i < result.size(); ++i)
    {
        auto& entry = result[i];
        entry.measurement_epoch = 3; entry.generation = 7; entry.run_id = 2;
        entry.first_observed_frames = entry.last_observed_frames = (i + 1) * 4'800;
        entry.observation_count = 1;
        entry.lufs_m = entry.lufs_s = { -14.2, -14.2, -14.2 };
        entry.psr = { 8.0, 8.0, 8.0 };
        entry.correlation = { 0.8, 0.8, 0.8 };
        entry.true_peak = { -0.6, -0.6, -0.6 };
    }
    result[10].clip_event_count[0] = 37; result[10].clip_event_count[1] = 29;
    return result;
}

// 点になった分は L37・R29、端は L4・R2 で最大 TP は端にだけある。
inline KirinObservatoryFrame stopped()
{
    KirinObservatoryFrame frame {};
    frame.version = KIRIN_OBSERVATORY_FRAME_VERSION; frame.signal_state = KIRIN_SIGNAL_STATE_INACTIVE;
    frame.lra_state = KIRIN_LRA_WARMING; frame.lra_elapsed_seconds = 4;
    auto& meter = frame.meter;
    meter.measurement_epoch = 3; meter.generation = 7; meter.sample_rate = 48'000; meter.channels = 2;
    meter.active_frames = meter.observed_frames = 48'000 * 4 + 2'000;
    meter.state = KIRIN_METER_SESSION_PAUSED;
    meter.lufs_m = meter.lufs_s = meter.lufs_i = -14.2; meter.max_lufs_m = -13.8;
    meter.true_peak = -0.6; meter.max_true_peak = -0.1;
    meter.clip_events[0] = 37; meter.clip_events[1] = 29;
    meter.tail_clip_events[0] = 4; meter.tail_clip_events[1] = 2;
    auto& extra = meter.run_extras[0];
    extra.run_id = 2; extra.true_peak_dbtp = -0.1;
    extra.clip_events[0] = 4; extra.clip_events[1] = 2;
    return frame;
}

inline void verify()
{
    using ui_refinement::check;
    const auto base = run_summary::summarize (rows());
    const auto frame = stopped();
    const auto shown = run_summary::withRunExtras (base, &frame.meter);
    for (std::size_t channel = 0; channel < 2; ++channel)
        check (shown.runs.back().clipEvents[channel] == channel_clip::shown (frame.meter, channel),
               "stopped: RUN and LEVEL say the same clip count");
    check (shown.runs.back().maximumTruePeak == frame.meter.max_true_peak, "stopped: RUN and LEVEL say the same max TP");

    // 再開して点が進んだ後：LEVEL は観測した回数だけ、止めた再生の行は同じ数のまま。
    auto resumed = frame; resumed.meter.state = KIRIN_METER_SESSION_ACTIVE;
    resumed.meter.clip_events[0] = 41; resumed.meter.clip_events[1] = 31;
    resumed.meter.tail_clip_events[0] = resumed.meter.tail_clip_events[1] = 0;
    for (std::size_t channel = 0; channel < 2; ++channel)
        check (run_summary::withRunExtras (base, &resumed.meter).runs.back().clipEvents[channel]
                   == channel_clip::shown (resumed.meter, channel),
               "resumed: the stopped run keeps its count");
    auto other = frame; other.meter.run_extras[0].run_id = 3;
    check (run_summary::withRunExtras (base, &other.meter).runs.back().clipEvents[0] == 37,
           "extras of another run are not added to this one");
    auto reset = frame; reset.meter.generation = 8;
    check (run_summary::withRunExtras (base, &reset.meter).runs.back().clipEvents[0] == 37,
           "extras of another measurement are not added");
    auto empty = frame; empty.meter.run_extras[0] = {};
    const auto same = run_summary::withRunExtras (base, &empty.meter).runs.back();
    check (same.clipEvents == base.runs.back().clipEvents
               && same.maximumTruePeak == base.runs.back().maximumTruePeak, "no extras change nothing");
    {
        // TRACK と 2MIX の切り替えは表示だけ：止めた再生の行の数は変わらない。
        const std::unique_ptr<observatory::View> view (new observatory::View (observatory::Role::post));
        view->setSize (900, 600);
        view->setDomain (observatory::Domain::time);
        view->setObservatoryFrame (frame, true);
        view->setRunSummaryMode (true);
        view->setHistory (rows());
        for (const auto context : { meter_context::MeterContext::trackStem, meter_context::MeterContext::twoMix })
        {
            view->setMeterContext (context);
            text_style::ShownTextLog ink;
            view->createComponentSnapshot (view->getLocalBounds());
            const auto drawn = ink.texts().joinIntoString ("|");
            check (drawn.contains ("41") && drawn.contains ("31"), "TRACK and 2MIX keep the run counts");
        }
    }

    const i18n::ScopedLanguage japanese (i18n::Language::japanese);
    for (const bool run : { false, true })
    {
        const std::unique_ptr<observatory::View> view (new observatory::View (observatory::Role::post));
        view->setSize (900, 600);
        view->setDomain (run ? observatory::Domain::time : observatory::Domain::level);
        view->setObservatoryFrame (frame, true);
        view->setRunSummaryMode (run);
        view->setHistory (rows());
        text_style::ShownTextLog ink;
        const auto image = view->createComponentSnapshot (view->getLocalBounds(), true, 2.0f);
        ui_refinement::save (image, run ? "stopped-tail-run-ja-900" : "stopped-tail-level-ja-900");
        const auto drawn = ink.texts().joinIntoString ("|");
        check (drawn.contains ("41") && drawn.contains ("31"), run ? "RUN draws the stopped counts"
                                                                   : "LEVEL draws the stopped counts");
    }
    std::cout << "Stopped tail: PASS\n";
}
}
