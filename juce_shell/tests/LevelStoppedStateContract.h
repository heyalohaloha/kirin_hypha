#pragma once

#include "../src/HyphaLevelSplit.h"
#include "../src/HyphaObservatoryView.h"
#include "../src/HyphaTextStyle.h"

#include <array>
#include <memory>
#include <vector>

// 再生の状態ごとに、LEVEL の図が「今」（NOW・LIVE）と「最後」（LAST・HOLD）と欠測（---）を取り違えないこと。
namespace hypha::tests
{
template <typename Check>
void checkLevelStoppedStates (const Check& check)
{
    struct State
    {
        const char* footer;
        std::uint8_t signal, meter, stalled;
        bool hasValue, following, now, last;
    };
    const std::array<State, 4> states { {
        { "LIVE", KIRIN_SIGNAL_STATE_ACTIVE, KIRIN_METER_SESSION_ACTIVE, 0, true, true, true, false },
        { "HOLD", KIRIN_SIGNAL_STATE_INACTIVE, KIRIN_METER_SESSION_PAUSED, 0, true, false, false, true },
        { "HOLD", KIRIN_SIGNAL_STATE_ACTIVE, KIRIN_METER_SESSION_ACTIVE, 1, true, false, false, true },
        { "WAITING", KIRIN_SIGNAL_STATE_INACTIVE, KIRIN_METER_SESSION_EMPTY, 0, false, true, false, false },
    } };
    std::vector<KirinMeterHistoryEntry> history (40);
    for (std::size_t i = 0; i < history.size(); ++i)
    {
        auto& entry = history[i];
        entry = {};
        entry.first_observed_frames = entry.last_observed_frames = 4'800u * (i + 1u);
        entry.observation_count = 1u;
        entry.lufs_m = { -14.0, -14.0, -14.0 };
        entry.true_peak = { -6.0, -6.0, -6.0 };
    }
    for (const auto& state : states)
    {
        const std::unique_ptr<observatory::View> view (new observatory::View (observatory::Role::post));
        view->setSize (900, 600);
        view->levelSplit.setPosition (level_split::standardPosition);
        KirinObservatoryFrame frame {};
        frame.version = KIRIN_OBSERVATORY_FRAME_VERSION;
        frame.signal_state = state.signal;
        frame.meter_stalled = state.stalled;
        frame.meter.state = state.meter;
        frame.meter.sample_rate = 48'000;
        frame.meter.channels = 2;
        view->setObservatoryFrame (frame, true);
        if (state.hasValue) view->setHistory (history);
        juce::Image image (juce::Image::ARGB, 900, 600, true);
        juce::Graphics graphics (image);
        text_style::ShownTextLog log;
        view->paintEntireComponent (graphics, true);
        const auto words = log.texts().joinIntoString ("|") + "|";
        const bool now = words.contains ("|NOW|") || words.contains ("|NOW  ");
        const bool last = words.contains ("|LAST|") || words.contains ("|LAST  ");
        check (view->footerStatusForTest() == state.footer, "footer names the playback state");
        // 目盛の右端の字は、値が無い時も NOW のまま（時間の軸の名）。
        check (state.hasValue ? now == state.now && last == state.last : ! last,
               "NOW is said only while playing, LAST only for a held value");
        if (! state.hasValue) continue;
        if (auto* live = dynamic_cast<juce::Button*> (view->findChildWithID ("history-live")))
            check (! live->isVisible(), "LIVE (back to now) is offered only while a point is held");
        else
            check (false, "the LIVE button exists");
    }
}
}
