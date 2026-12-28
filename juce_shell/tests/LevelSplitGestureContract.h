#pragma once

#include "../src/HyphaObservatoryView.h"
#include "../src/HyphaTextStyle.h"
#include "CompactReviewShowcase.h"
#include <algorithm>
#include <iostream>
#include <set>
#include <optional>

namespace hypha::tests
{
// 取っ手自体が動く。JUCE と同じく、押下点もその都度いまの部品の座標に直す。
struct SplitGesture
{
    juce::Component& screen;
    level_split::Handle& handle;
    juce::Point<float> origin;
    juce::Time pressed;
    SplitGesture (juce::Component& parent, level_split::Handle& split, int stamp = 1)
        : screen (parent), handle (split), origin (centre()), pressed (stamp) {}
    juce::Point<float> centre() const
    {
        return screen.getLocalPoint (&handle, handle.getLocalBounds().toFloat().getCentre());
    }
    juce::MouseEvent event (int pixels, int clicks = 1) const
    {
        return { juce::Desktop::getInstance().getMainMouseSource(),
                 handle.getLocalPoint (&screen, origin.translated (0.0f, float (pixels))),
                 juce::ModifierKeys::leftButtonModifier, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                 &handle, &handle, pressed, handle.getLocalPoint (&screen, origin),
                 pressed, clicks, pixels != 0 };
    }
};

// View の描画で記録した文字の矩形を、取っ手の写しの不透明な部分（線・つまみ・矢印）と照合する。
template <typename Check>
void verifySplitInk (observatory::View& view, float scale, Check check, std::optional<float> pointerY = {})
{
    auto& split = view.levelSplit;
    text_style::ShownTextLog log;
    const auto picture = view.createComponentSnapshot (view.getLocalBounds(), true, scale);
    const auto ink = split.createComponentSnapshot (split.getLocalBounds(), true, scale);
    const auto centre = split.getBounds().getCentre();
    check (picture.isValid() && ink.isValid() && ink.getPixelAt (ink.getWidth() / 2, ink.getHeight() / 2).isOpaque(),
           "snapshot includes the grip");
    const auto pixel = picture.getPixelAt (juce::roundToInt (centre.x * scale), juce::roundToInt (centre.y * scale));
    check (pixel == juce::Colour (0xffcdbb93) || pixel == juce::Colour (0xfff0e2c0), "grip visible in LEVEL");
    if (pointerY)
    {
        // 矢印を避け、描かれたつまみの上下端から中心を求める。端の半透明の画素は含めない。
        const int x = juce::roundToInt ((centre.x + 12) * scale);
        const auto grip = juce::Colour (0xfff0e2c0);
        int first = juce::roundToInt (centre.y * scale), last = first;
        check (picture.getPixelAt (x, first) == grip, "drag snapshot contains the active grip");
        while (first > 0 && picture.getPixelAt (x, first - 1) == grip) --first;
        while (last + 1 < picture.getHeight() && picture.getPixelAt (x, last + 1) == grip) ++last;
        check (std::abs ((first + last + 1) * 0.5f - *pointerY) <= 2.0f,
               "the painted grip follows the pointer including pixel coverage at its edges");
    }
    bool readings = false;
    for (const auto& box : log.areas())
    {
        if (box.isEmpty()) continue;
        if (view.bodyBounds().contains (box.getCentre().roundToInt()) && box.getCentreX() < split.getRight())
            readings = true;
        const auto local = box.translated (-float (split.getX()), -float (split.getY()));
        const auto overlap = (local * scale).getSmallestIntegerContainer().getIntersection (ink.getBounds());
        for (int y = overlap.getY(); y < overlap.getBottom(); ++y)
            for (int x = overlap.getX(); x < overlap.getRight(); ++x)
                check (ink.getPixelAt (x, y).isTransparent(),
                       "no painted text touches the divider");
    }
    check (readings, "text was actually painted in the LEVEL body");
}

template <typename Check>
void verifySplitInterruptions (juce::Component& screen, observatory::View& view, int width,
                               int& saved, int& calls, Check check)
{
    using namespace level_split;
    auto& split = view.levelSplit;
    const auto port = observatory::displayViewport (width, width * 2 / 3);
    const int pull = juce::roundToInt ((width == 600 ? 103 : 190) * port.scale);
    const auto interrupt = [&] (auto change) {
        split.setPosition (saved = defaultPosition);
        const int count = calls;
        const SplitGesture drag (screen, split, 1);
        split.mouseDown (drag.event (0));
        split.mouseDrag (drag.event (pull));
        const int last = split.position();
        check (last != saved && split.form() == Form::tiers && calls == count, "interruption starts with visible rows");
        change();
        check (calls == count + 1 && saved == last && split.position() == last, "interruption saves the last choice once");
        split.setPosition (graphLargestPosition);
        check (split.position() == graphLargestPosition, "poll works even before a late release");
        split.mouseDrag (drag.event (0));
        split.mouseUp (drag.event (0, 2));
        split.mouseDoubleClick (drag.event (0, 2));
        check (calls == count + 1 && saved == last && split.position() == graphLargestPosition,
               "late drag and release cannot overwrite the saved choice or a newer poll");
        split.setPosition (saved);
        const SplitGesture next (screen, split, 2);
        // 次の操作は、初めの形の線（前の押下の起点）まで引き戻す。
        const int back = juce::roundToInt (drag.origin.y - next.origin.y);
        split.mouseDown (next.event (0));
        split.mouseDrag (next.event (back));
        split.mouseUp (drag.event (pull));
        split.setPosition (saved);
        check (calls == count + 1 && split.position() == defaultPosition, "an old release cannot end a new drag");
        split.mouseUp (next.event (back));
        check (calls == count + 2 && saved == defaultPosition, "the new gesture saves independently");
    };
    interrupt ([&] { view.setDomain (observatory::Domain::time); view.setDomain (observatory::Domain::level); });
    interrupt ([&] { view.setTarget (observatory::ObservationTarget::delta);
                     view.setTarget (observatory::ObservationTarget::absolute); });
    interrupt ([&] { view.setSurroundMeasurementOnly (true); view.setSurroundMeasurementOnly (false); });
    interrupt ([&] { view.setVisible (false); view.setVisible (true); });
    interrupt ([&] { screen.setVisible (false); screen.setVisible (true); });
    interrupt ([&] { split.focusLost (juce::Component::focusChangedDirectly); });
    // 合成した押下では入力元は取っ手を取得していない。解放通知を送らず、実際の見回りの口を使う。
    interrupt ([&] { split.checkDragCapture(); split.checkDragCapture(); });

    // 200→300% は領域の高さも変わる。300%以上では同じ領域を拡大する。
    const int other = width == 600 ? 900 : width == 900 ? 1350 : width == 1350 ? 1800 : 1350;
    const auto resize = [&] (int w) {
        const auto v = observatory::displayViewport (w, w * 2 / 3);
        screen.setSize (w, w * 2 / 3);
        view.setTransform (juce::AffineTransform::scale (v.scale));
        view.setDisplayedEditorSize (w, w * 2 / 3);
        view.setSize (v.width, v.height);
    };
    // 大きさを変えても線が指の下に残るかは、引ける幅のある一番上の線から見る。
    split.setPosition (saved = graphLargestPosition);
    const SplitGesture drag (screen, split);
    const int count = calls;
    const int dy = width == 600 ? 100 : width == 900 ? 175 : 220;
    split.mouseDown (drag.event (0));
    split.mouseDrag (drag.event (dy));
    for (const int w : { other, width })
    {
        resize (w);
        const auto close = [&] (int px) { return std::abs (drag.centre().y - drag.origin.y - px) <= 1.0f; };
        check (close (dy), "resizing rebases the divider at the last finger position");
        for (const int px : { dy, dy + 1, dy + 10, dy })
        {
            split.mouseDrag (drag.event (px));
            split.setPosition (saved);
            check (close (px) && calls == count, "a resized drag keeps following the pointer without saving");
        }
    }
    const auto last = split.position();
    split.mouseUp (drag.event (dy));
    check (last != defaultPosition && saved == last && calls == count + 1, "resize and release save only the final choice");
}

template <typename Require>
void verifySplitGestures (Require require)
{
    using namespace level_split;
    using namespace observatory;
    enum class Face { post, delta, pre, surround };
    for (const auto lang : { i18n::Language::english, i18n::Language::japanese })
    for (const int width : { 600, 900, 1350, 1800 })
    for (const auto face : { Face::post, Face::delta, Face::pre, Face::surround })
    {
        const i18n::ScopedLanguage shown (lang);
        const auto port = displayViewport (width, width * 2 / 3);
        const auto scale = port.scale;
        juce::Component screen;
        screen.setSize (width, width * 2 / 3);
        screen.setVisible (true);
        const auto view = std::make_unique<View> (face == Face::pre ? Role::pre : Role::post);
        screen.addAndMakeVisible (*view);
        view->setSize (port.width, port.height);
        view->setTransform (juce::AffineTransform::scale (scale));
        view->setDisplayedEditorSize (width, width * 2 / 3);
        view->setDomain (Domain::level);
        if (face == Face::delta) view->setTarget (ObservationTarget::delta);
        auto frame = compact_review::frame();
        if (face == Face::surround)
        {
            view->setSurroundMeasurementOnly (true);
            frame.meter.channels = 6;
            const std::array<uint8_t, 6> channels { KIRIN_CHANNEL_ROLE_LEFT, KIRIN_CHANNEL_ROLE_RIGHT,
                KIRIN_CHANNEL_ROLE_CENTRE, KIRIN_CHANNEL_ROLE_LFE, KIRIN_CHANNEL_ROLE_LEFT_SURROUND,
                KIRIN_CHANNEL_ROLE_RIGHT_SURROUND };
            std::copy (channels.begin(), channels.end(), frame.meter.channel_positions);
        }
        view->setObservatoryFrame (frame, true);
        view->setWatchDisplay (compact_review::watch(), true);
        view->setHistory (compact_review::history());
        auto& split = view->levelSplit;
        const auto check = [&] (bool ok, const char* what) {
            if (! ok) std::cerr << "LEVEL " << width << " face " << int (face) << " lang " << int (lang)
                                << " position " << split.position() << " y " << split.getY() << std::endl;
            require (ok, what, __LINE__); };
        check (split.isVisible() && split.position() == defaultPosition && split.form() == Form::strip,
               "every face opens with one row of readings above the graph");
        const auto top = view->bodyBounds().getY() + 4;
        const int maxHeight = width == 600 ? 112 : juce::roundToInt (view->bodyBounds().getHeight() * 0.55);
        const int bottom = view->bodyBounds().getY() + maxHeight + 6;
        int saved = defaultPosition, calls = 0;
        split.onChosen = [&] (int value) { ++calls; saved = parsed (juce::String (value)); };
        const SplitGesture opening (screen, split);
        split.mouseDown (opening.event (0));
        const int up = int (88 * scale);
        for (int px = 1; px <= up; ++px)
        {
            split.mouseDrag (opening.event (-px));
            split.setPosition (saved);
            check (calls == 0 && std::abs (opening.centre().y - std::max (top * scale, opening.origin.y - px))
                       <= scale * 0.5f, "the first upward drag starts at the visible line");
        }
        split.mouseUp (opening.event (-up));
        check (calls == 1 && saved == graphLargestPosition, "drag up from the default reaches Largest graph");
        for (const int direction : { 1, -1 })
        {
            const SplitGesture drag (screen, split);
            const int before = calls;
            const int target = direction > 0 ? numbersLargePosition : graphLargestPosition;
            check (std::abs (drag.origin.y - scale * (direction > 0 ? top : bottom)) < 0.01f,
                   "start at the actual line on the scaled screen");
            split.mouseDown (drag.event (0));
            const int length = juce::roundToInt ((bottom - top + (direction > 0 ? 9 : 21)) * scale);
            int previous = split.position();
            std::set<int> visited { previous };
            for (int px = 1; px <= length; ++px)
            {
                const int dy = direction * px;
                split.mouseDrag (drag.event (dy));
                const int now = split.position();
                const auto y = drag.centre().y;
                split.setPosition (saved);
                check (split.position() == now && drag.centre().y == y && calls == before, "poll keeps the live preview");
                check ((previous - now) * direction >= 0, "choice follows the drag direction");
                const auto expected = std::clamp (drag.origin.y + dy, top * scale, bottom * scale);
                check (std::abs (expected - y) <= scale * 0.5f, "line tracks the finger to half a logical pixel");
                if (now != previous || px == length / 2)
                {
                    split.mouseDrag (drag.event (dy));
                    split.setPosition (saved);
                    check (now == split.position() && y == drag.centre().y, "a pause never changes the layout");
                }
                if (direction > 0)
                {
                    const int rows = width == 600 ? 102 : 142;
                    for (const int edge : { 63, 64, 93, 94, 95, rows - 1, rows })
                        if (px == juce::roundToInt (edge * scale))
                            verifySplitInk (*view, scale, check, drag.origin.y + dy);
                }
                visited.insert (now);
                previous = now;
            }
            for (const int preset : presets) check (visited.count (preset) == 1, "drag visits every menu position");
            split.mouseUp (drag.event (direction * length));
            check (calls == before + 1 && saved == target && split.position() == saved, "one release saves the chosen position");
            split.setPosition (standardPosition);
            check (split.position() == standardPosition, "poll resumes after release");
            split.setPosition (saved);
        }
        for (const int preset : presets)
        {
            split.setPosition (preset);
            verifySplitInk (*view, scale, check);
        }
        const SplitGesture twice (screen, split);
        split.mouseDown (twice.event (0, 2));
        split.mouseUp (twice.event (0, 2));
        split.mouseDoubleClick (twice.event (0, 2));
        check (calls == 4 && saved == defaultPosition && split.position() == saved, "double click saves the default once");
        for (const int index : { 1, 0, 1, 2, 3 })
        {
            const auto key = presets[index] > saved ? juce::KeyPress::upKey : juce::KeyPress::downKey;
            const int before = calls;
            check (split.keyPressed (juce::KeyPress (key)) && calls == before + 1 && saved == presets[index]
                   && split.position() == saved, "keys save the adjacent preset");
        }
        // 一番上の線から下に引き、境界を越えて戻り、途中の位置で離す。
        split.setPosition (saved = graphLargestPosition);
        const SplitGesture turn (screen, split);
        split.mouseDown (turn.event (0));
        const int stop = juce::roundToInt ((width == 600 ? 103 : 190) * scale);
        const int before = calls;
        for (const int offset : { 1, 2, 60, 61, 62, 63, 64, 63, 64, 92, 93, 94, 95, 94, 93, 92, 102, 101, 102, 75, 72, 70, 72, 75 })
        {
            const int dy = juce::roundToInt (offset * scale);
            split.mouseDrag (turn.event (dy));
            split.setPosition (saved);
            check (std::abs (turn.centre().y - turn.origin.y - dy) <= 0.5f * scale, "no line jump on reversal");
        }
        split.mouseDrag (turn.event (stop));
        const auto chosen = split.position();
        split.mouseUp (turn.event (stop));
        check (calls == before + 1 && saved == chosen && saved != graphLargestPosition, "a partial drag saves its preview");
        split.setPosition (graphLargestPosition);
        split.setPosition (saved);
        check (split.position() == chosen, "partial choice survives restoration");
        // 中央を越えたら近い形へ。押したままの線と、離した後の線の距離を別に測る。
        const int half = 32;
        for (const int offset : { half - 1, half })
        {
            split.setPosition (graphLargestPosition);
            saved = graphLargestPosition;
            const SplitGesture edge (screen, split);
            const int dy = int (std::ceil (offset * scale));
            split.mouseDown (edge.event (0));
            split.mouseDrag (edge.event (dy));
            const auto preview = edge.centre().y;
            split.mouseUp (edge.event (dy));
            check (std::abs (edge.centre().y - preview) <= half * scale, "release snaps no further than half the gap");
            check ((split.getBounds().getCentreY() > top) == (offset == half), "release selects the nearest height");
        }
        split.setPosition (chosen);
        saved = chosen;
        // 当たりの外寄りでつかんでも、線を中心から引いた時と同じく指の下へ合わせる。
        for (const int grab : { -10, 10 })
        {
            split.setPosition (saved = standardPosition);
            SplitGesture offset (screen, split);
            offset.origin.y += grab * scale;
            split.mouseDown (offset.event (0));
            for (const int px : { -22, -23, -24, -25 })
            {
                split.mouseDrag (offset.event (px));
                split.setPosition (saved);
                check (std::abs (offset.centre().y - offset.origin.y - px) <= 1.0f,
                       "an off-centre grip tracks the actual pointer within one screen pixel");
            }
            split.mouseUp (offset.event (-25));
        }
        // 初めの形から下へ引いて標準、もっと下で数字を大きく、上へ引いて最大、戻すと初めの形。
        {
            const int area = view->bodyBounds().getHeight();
            const bool wide = view->getWidth() >= 900;
            split.setPosition (saved = defaultPosition);
            const SplitGesture tour (screen, split);
            split.mouseDown (tour.event (0));
            const auto to = [&] (int position) {
                const int dy = juce::roundToInt ((dragLine (position, area, wide) - dragLine (defaultPosition, area, wide)) * scale);
                split.mouseDrag (tour.event (dy));
                split.setPosition (saved);
                check (std::abs (tour.centre().y - tour.origin.y - dy) <= 0.5f * scale + 0.01f, "the line stays under the finger"); };
            if (wide) // 200% は標準と数字を大きくが同じ高さ。下へもう少し引いて数字を大きく（上の通しで確かめる）。
            {
                to (standardPosition);
                check (split.position() == standardPosition, "down from the default reaches Standard");
            }
            to (numbersLargePosition);
            check (split.position() == (wide ? numbersLargePosition : standardPosition), "further down reaches the taller readings");
            to (graphLargestPosition);
            check (split.position() == graphLargestPosition, "up reaches Largest graph");
            to (defaultPosition);
            check (split.position() == defaultPosition, "back to the default line returns Larger graph");
            split.mouseUp (tour.event (0));
            check (saved == defaultPosition && split.position() == defaultPosition, "release keeps Larger graph");
        }
        if (face == Face::post)
            verifySplitInterruptions (screen, *view, width, saved, calls, check);
    }
}
}
