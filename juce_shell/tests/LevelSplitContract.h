#pragma once

#include "../src/HyphaCaptureHistoryGeometry.h"
#include "../src/HyphaCaptureHistoryPainter.h"
#include "../src/HyphaCaptureHistoryTruePeak.h"
#include "../src/HyphaLevelSplitPreference.h"
#include "../src/HyphaMonotoneCurve.h"
#include "LevelSplitGestureContract.h"
#include "LevelSplitHeightContract.h"
#include "LevelSplitInputContract.h"
#include "CompactReviewShowcase.h"
#include <cmath>
#include <iostream>
#include <set>

// L-002: LEVEL の数字と図の割合。位置の計算は全部の位置・高さで、画面は実物の View で確かめる。
namespace hypha::tests
{
// 言語や描画環境に依らず、実際の位置計算を構文検査の段階でも確かめる。
constexpr bool splitDragBoundaries()
{
    using namespace level_split;
    // 高さ400・300%以上：4 つの形の線は全部ちがう高さ（上から最大・図を大きく・標準・数字を大きく）。
    const int origin = dragLine (667, 400, true);
    if (origin != 92 || dragLine (1000, 400, true) != 4 || dragLine (333, 400, true) != 170
        || dragLine (0, 400, true) != 226) return false;
    // 線の近くは初めの形のまま。離れた形の線まで引くと、その形。
    for (int dy : { -8, -1, 1, 8 })
        if (positionForDrag (667, origin + dy, 400, true) != 667) return false;
    if (positionForDrag (667, 170, 400, true) != 333 || positionForDrag (667, 226, 400, true) != 0
        || positionForDrag (667, 4, 400, true) != 1000) return false;
    const auto standard = positionForDrag (667, 170, 400, true);
    for (int dy : { 1, 2, 1, 0 })
        if (positionForDrag (667, 170 + dy, 400, true) != standard) return false;
    // 最大へ移る境目と、200% の同じ高さの2位置。
    return positionForDrag (667, 35, 400, true) == 1000 && positionForDrag (667, 36, 400, true) != 1000
        && positionForDrag (333, 126, 270, false) == 333 && positionForDrag (333, 127, 270, false) == 0;
}
static_assert (splitDragBoundaries(), "LEVEL divider transitions");

template <typename Require>
void verifyLevelSplitModel (Require require)
{
    using namespace level_split;
    const auto check = [&] (bool ok, const char* what) { require (ok, what, __LINE__); };
    for (const bool inspection : { false, true })
        for (int area = 150; area <= 1000; ++area)
        {
            const auto heights = presetHeights (area, inspection);
            check (heights[0] >= heights[1] && heights[1] >= heights[2] && heights[2] >= heights[3] && heights[3] == 0,
                   "the four layouts give the graph more room in order");
            int previous = heights[0];
            for (int position = 0; position <= 1000; ++position)
            {
                const int numbers = numbersHeight (position, area, inspection);
                check (numbers >= 0 && numbers <= previous, "dragging never moves the numbers backwards");
                check (numbers == 0 || numbers >= std::min (stripMinimum, heights[0]), "no height too small for the eight items");
                previous = numbers;
            }
            for (std::size_t i = 0; i < 4; ++i)
            {
                check (numbersHeight (presets[i], area, inspection) == numbersHeight (positionForHeight (heights[i], area, inspection), area, inspection),
                       "a drag to a preset height lands on that preset");
            }
        }
    // 同じ保存位置なら 200% と 300% で段・帯の形が同じ（窓の領域が足りる大きさ）。
    for (int position = 0; position <= graphLargePosition; ++position)
        check ((formFor (numbersHeight (position, 270, false), false) == Form::tiers)
                   == (formFor (numbersHeight (position, 480, true), true) == Form::tiers),
               "a saved position keeps its form from 200% to 300%");
    check (defaultPosition == presets[2], "the first layout is Larger graph");
    check (presetHeights (600, false)[0] == presetHeights (600, false)[1], "200% has no larger-numbers layout");
    check (stepped (defaultPosition, 1) == presets[3] && stepped (presets[3], 1) == presets[3]
               && stepped (defaultPosition, -1) == presets[1] && stepped (presets[0], -1) == presets[0]
               && stepped (500, 1) == presets[2] && stepped (500, -1) == presets[1], "arrow keys step through the layouts");
    for (const auto* bad : { "", "abc", "-1", "1001", "5.5", "66700" })
        check (parsed (bad) == defaultPosition, "a missing or invalid saved value gives the first layout");
    check (parsed ("0") == 0 && parsed ("1000") == 1000 && parsed ("512") == 512, "saved positions return");
}

template <typename Require>
void verifyLevelSplitDrag (Require require)
{
    using namespace level_split;
    const auto check = [&] (bool ok, const char* what) { require (ok, what, __LINE__); };
    for (const auto language : { i18n::Language::english, i18n::Language::japanese })
    {
        const i18n::ScopedLanguage shown (language);
        // 225 と 270 は幅 525 と 600 の窓の領域の高さ。
        for (const int height : { 225, 270, 400, 800 })
        {
            Handle split;
            // 取っ手の中央を初めの形の線に置く。下の y は、そこからの指の移動。
            const int origin = dragLine (defaultPosition, height, height >= 300);
            split.setBounds (0, origin - 12, 300, 24);
            split.setArea (0, height, height >= 300);
            int saved = defaultPosition, calls = 0;
            split.onChosen = [&] (int position) { saved = position; ++calls; };
            const auto event = [&] (int y) {
                return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(),
                    { 10.0f, float (12 + y) }, juce::ModifierKeys::leftButtonModifier,
                    1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &split, &split, juce::Time(),
                    { 10.0f, 12.0f }, juce::Time(), 1, true);
            };
            // 300%、高さ400。小さい動きは形を変えず、線は指と同じだけ動く。
            if (height == 400)
            {
                check (split.position() == 667 && split.form() == Form::strip, "start at 667 with the one row of readings");
                split.mouseDown (event (0));
                for (const int y : { 1, 2, 3 })
                {
                    split.mouseDrag (event (y));
                    split.setPosition (saved);
                    check (split.position() == 667 && split.form() == Form::strip && split.historyOffset() == origin + 6 + y,
                           "a small move keeps the layout and moves the divider one pixel at a time");
                }
                split.mouseUp (event (3));
                check (calls == 0 && saved == 667, "an unchanged selection does not rewrite the preference");
            }
            split.mouseDown (event (0));
            int previous = split.position();
            std::set<int> visited { previous };
            const auto step = [&] (int y, int direction) {
                split.mouseDrag (event (y));
                const int moved = split.position();
                split.setPosition (saved);
                check (split.position() == moved, "poll does not undo a drag");
                check ((previous - moved) * direction >= 0, "down and up remain monotonic");
                previous = moved;
                visited.insert (moved);
                check (calls == 0, "drag does not save before release"); };
            for (int y = 1; y <= height; ++y) step (y, 1);
            for (int y = height - 1; y >= -origin - 40; --y) step (y, -1);
            check (visited.count (graphLargePosition) && visited.count (graphLargestPosition), "both graph presets are reachable");
            check (visited.size() > 3 && visited.count (standardPosition) && visited.count (numbersLargePosition),
                   "all four presets are reachable even at equal heights");
            split.mouseUp (event (-origin - 40));
            check (calls == 1 && saved == split.position(), "release saves exactly once");
            split.setPosition (standardPosition);
            check (split.position() == standardPosition, "poll works after release");
            // 同じ高さでの繰り返しが段と見出しの間を往復しない。
            split.setPosition (defaultPosition);
            split.mouseDown (event (0));
            const int threshold = tiersMinimum (height >= 300) * 2 / 3;
            split.mouseDrag (event (threshold));
            const int stable = split.position();
            split.mouseDrag (event (threshold));
            check (split.position() == stable, "the boundary stays stable while held still");
            split.mouseUp (event (threshold));
        }
    }
}

template <typename Require>
void verifyLevelSplitView (Require require)
{
    using namespace level_split;
    const auto check = [&] (bool ok, const char* what) { require (ok, what, __LINE__); };
    for (const auto size : { juce::Point<int> (600, 400), juce::Point<int> (900, 600) })
    {
        const auto viewport = observatory::displayViewport (size.x, size.y);
        const std::unique_ptr<observatory::View> view (new observatory::View (observatory::Role::post));
        view->setVisible (true);
        view->setSize (viewport.width, viewport.height);
        view->setDomain (observatory::Domain::level);
        const auto frame = compact_review::frame();
        view->setObservatoryFrame (frame, true);
        view->setWatchDisplay (compact_review::watch(), true);
        view->setHistory (compact_review::history());
        auto& split = view->levelSplit;
        check (split.position() == defaultPosition, "LEVEL opens with Larger graph");
        check (split.isVisible() && split.getHeight() >= 24 && split.getMouseCursor() == juce::MouseCursor (juce::MouseCursor::DraggingHandCursor),
               "the handle has a 24 px target and a hand cursor");
        int graphBefore = 0;
        for (const int preset : presets)
        {
            split.choose (preset);
            view->createComponentSnapshot (view->getLocalBounds());
            std::set<juce::String> helps;
            for (int y = 0; y < view->getHeight(); y += 3)
                for (int x = 0; x < view->getWidth(); x += 5)
                    if (const auto text = view->metricHelpAt ({ x, y }); text.isNotEmpty()) helps.insert (text);
            if (helps.size() < 8u) std::cerr << "LEVEL split " << size.x << " position " << preset << " help " << helps.size() << std::endl;
            check (helps.size() >= 8u, "every layout keeps all eight readings");
            // 値が無い時は、どの形でも 8 つ全部が「---」で残る（古い値も作った値も出さず、黙って消さない）。
            auto none = frame;
            none.meter = KirinMeterSession {};
            none.signal_state = KIRIN_SIGNAL_STATE_INACTIVE;
            for (auto* value : { &none.meter.lufs_m, &none.meter.lufs_s, &none.meter.lufs_i, &none.meter.true_peak,
                                 &none.meter.max_true_peak, &none.meter.lra, &none.meter.plr, &none.meter.max_lufs_m,
                                 &none.meter.song_psr })
                *value = std::numeric_limits<double>::quiet_NaN();
            const std::unique_ptr<observatory::View> empty (new observatory::View (observatory::Role::post));
            empty->setVisible (true);
            empty->setSize (viewport.width, viewport.height);
            empty->setDomain (observatory::Domain::level);
            empty->setObservatoryFrame (none, true);
            empty->levelSplit.choose (preset);
            empty->createComponentSnapshot (empty->getLocalBounds());
            std::set<juce::String> missing;
            for (int y = 0; y < empty->getHeight(); y += 3)
                for (int x = 0; x < empty->getWidth(); x += 5)
                    if (const auto text = empty->metricHelpAt ({ x, y }); text.isNotEmpty()) missing.insert (text);
            if (missing.size() < 8u) std::cerr << "LEVEL split " << size.x << " position " << preset << " missing " << missing.size() << std::endl;
            check (missing.size() >= 8u, "a reading without a value stays on screen as ---");
            const auto graph = view->levelHistoryBoundsForTest();
            check (graph.getHeight() >= graphBefore, "each layout gives the graph at least as much room");
            graphBefore = graph.getHeight();
            check (view->frameForPoll().meter.lufs_m == frame.meter.lufs_m, "the layout does not change the measurement");
        }
        check (split.getDescription().isNotEmpty() && split.getTooltip() == split.getDescription()
                   && split.getDescription().containsIgnoreCase ("Up/Down"), "the handle says the keys and the double click");
        const auto spoken = split.createAccessibilityHandler(); // 画面に出さない試験では直接作る
        check (spoken != nullptr && spoken->getValueInterface() != nullptr
                   && spoken->getRole() == juce::AccessibilityRole::slider, "the handle reads as a slider");
        for (std::size_t i = 0; i < 4; ++i)
        {
            split.choose (presets[i]);
            check (spoken->getValueInterface()->getCurrentValueAsString() == i18n::tr (names[i]), "a preset reads its menu name");
        }
        split.choose (500);
        check (spoken->getValueInterface()->getCurrentValueAsString() == "50%", "between the layouts it reads the share");
        split.choose (presets[1]);
        check (split.keyPressed (juce::KeyPress (juce::KeyPress::upKey)) && split.position() == presets[2], "up: larger graph");
        check (split.keyPressed (juce::KeyPress (juce::KeyPress::downKey)) && split.position() == presets[1], "down: larger numbers");
        split.choose (presets[3]);
        const juce::MouseEvent twice (juce::Desktop::getInstance().getMainMouseSource(), { 10.0f, 12.0f }, {}, 1.0f, 0.0f,
                                      0.0f, 0.0f, 0.0f, &split, &split, juce::Time(), { 10.0f, 12.0f }, juce::Time(), 2, false);
        split.mouseDoubleClick (twice);
        check (split.position() == defaultPosition, "double click returns to Larger graph");

        // 止めて見ている区間と Δ は割合を変えても変わらない。
        view->createComponentSnapshot (view->getLocalBounds());
        const auto graph = view->levelHistoryBoundsForTest();
        const auto plot = capture_history::layoutFor (graph, split.headerExtra()).sharedPlot;
        const auto at = juce::Point<float> (plot.getRight() - 4.0f, plot.getCentreY());
        view->mouseDown (juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), at, juce::ModifierKeys::leftButtonModifier, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                           view.get(), view.get(), juce::Time(), at, juce::Time(), 1, false));
        check (view->historyHeldForTest(), "a click on the graph holds that moment");
        for (const int preset : presets)
        {
            split.choose (preset);
            check (view->historyHeldForTest(), "changing the layout keeps the held moment");
        }
        view->setTarget (observatory::ObservationTarget::delta);
        for (const int preset : presets)
        {
            split.choose (preset);
            view->createComponentSnapshot (view->getLocalBounds());
            check (view->preferredTarget() == observatory::ObservationTarget::delta, u8"changing the layout keeps Δ");
        }
    }
    // 超えの印: 24 px の当たり、近い方。
    auto history = compact_review::history();
    history.resize (600, history.back());
    for (std::size_t i = 0; i < history.size(); ++i)
    {
        auto& e = history[i];
        e.first_observed_frames = i * 4800u; e.last_observed_frames = e.first_observed_frames + 4799u;
        e.true_peak.min = e.true_peak.max = e.true_peak.mean = i == 200u || i == 212u ? -0.4 : -6.0;
        if (i > 200u && i < 212u) e.true_peak.max = -6.0;
    }
    const juce::Rectangle<int> area (0, 0, 880, 340);
    const auto plot = capture_history::layoutFor (area).sharedPlot;
    const auto x = [&] (std::size_t i) { return plot.getX() + plot.getWidth()
        * static_cast<float> (capture_history::normalizedHistoryX (history, time_history::selectAxis (history), history[i], i, 48000)); };
    // 2026-12-25: 上限を超えた所の印は図の上端の小さな目印（高さは値によらない）。
    const auto y = capture_history::true_peak::markY (plot);
    const auto hit = [&] (float px, float py) { return capture_history::hitTestEvent (area, history, { px, py }, 48000); };
    check (hit (x (200) - 11.0f, y) == std::optional<std::size_t> (200) && hit (x (200), y + 11.0f) == std::optional<std::size_t> (200),
           "a peak mark answers within 24 px");
    check (! hit (x (200) - 13.0f, y) && ! hit (x (200), y - 13.0f), "outside the 24 px target there is no peak mark");
    check (hit (x (200) + 1.0f, y) == std::optional<std::size_t> (200) && hit (x (212) - 1.0f, y) == std::optional<std::size_t> (212),
           "between two close marks the nearer one answers");
}

// M の線: 測った点を全部通り、隣り合う 2 点の値の外へ出ない。
template <typename Require>
void verifyLevelHistoryLine (Require require)
{
    const auto check = [&] (bool ok, const char* what) { require (ok, what, __LINE__); };
    const std::vector<juce::Point<float>> points { { 0, 50 }, { 2, 10 }, { 4, 90 }, { 6, 90 }, { 8, 30 }, { 9, 31 }, { 12, 80 } };
    juce::Path path;
    path.startNewSubPath (points.front());
    monotone_curve::appendThrough (path, points);
    std::vector<bool> passed (points.size(), false);
    passed.front() = true;
    juce::PathFlatteningIterator it (path, {}, 0.01f);
    while (it.next())
    {
        for (std::size_t i = 0; i < points.size(); ++i)
            if (points[i].getDistanceFrom ({ it.x2, it.y2 }) < 0.05f) passed[i] = true;
        for (std::size_t i = 0; i + 1 < points.size(); ++i)
            if (it.x2 > points[i].x && it.x2 < points[i + 1].x)
                check (it.y2 >= std::min (points[i].y, points[i + 1].y) - 0.05f
                           && it.y2 <= std::max (points[i].y, points[i + 1].y) + 0.05f, "the line never leaves its two points");
    }
    check (std::all_of (passed.begin(), passed.end(), [] (bool b) { return b; }), "the line passes through every point");
}

template <typename Require>
void verifyLevelSplit (Require require)
{
    verifyLevelSplitModel (require);
    verifyLevelSplitDrag (require);
    verifyLevelSplitOtherInput (require);
    verifySplitGestures (require);
    verifyLevelGraphHeights (require);
    verifyLevelSplitView (require);
    verifyLevelHistoryLine (require);
    std::cout << "LEVEL split: layouts, drag, keys, held moment, delta and peak marks PASS" << std::endl;
}
}
