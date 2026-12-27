#pragma once

#include "../src/HyphaLevelSplitHandle.h"

namespace hypha::tests
{
// 引いている間の別の入力は受けず、DAW が保存の値を復元したら引いている操作を捨てる。
template <typename Require>
void verifyLevelSplitOtherInput (Require require)
{
    using namespace level_split;
    const auto check = [&] (bool ok, const char* what) { require (ok, what, __LINE__); };
    // 2 つ目の入力元（macOS の JUCE は指を作れないのでペン）は、画面の口へ知らせを 1 回送ると作られる。
    juce::Component screen;
    screen.setSize (300, 400);
    screen.setVisible (true);
    screen.addToDesktop (0);
    check (screen.getPeer() != nullptr, "a window for the second input source");
    screen.getPeer()->handleMouseEvent (juce::MouseInputSource::InputSourceType::pen, { 1.0f, 1.0f },
        juce::ModifierKeys(), 0.0f, 0.0f, juce::Time::currentTimeMillis(), {}, 0);
    std::optional<juce::MouseInputSource> pen;
    for (const auto& source : juce::Desktop::getInstance().getMouseSources())
        if (source.getType() == juce::MouseInputSource::InputSourceType::pen) pen = source;
    screen.removeFromDesktop();
    check (pen.has_value(), "a second input source exists");

    Handle split;
    const int origin = dragLine (defaultPosition, 400, true);
    split.setBounds (0, origin - 12, 300, 24);
    split.setArea (0, 400, true);
    int saved = defaultPosition, calls = 0;
    std::uint32_t restores = 0;
    split.stored = [&] { return Handle::Stored { restores, saved }; };
    split.onChosen = [&] (int position) { saved = position; ++calls; };
    const auto event = [&] (const juce::MouseInputSource& source, int y, int stamp) {
        return juce::MouseEvent (source, { 10.0f, float (12 + y) }, juce::ModifierKeys::leftButtonModifier,
            1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &split, &split, juce::Time (stamp),
            { 10.0f, 12.0f }, juce::Time (stamp), 1, y != 0);
    };
    const auto mouse = juce::Desktop::getInstance().getMainMouseSource();

    split.mouseDown (event (mouse, 0, 1));
    split.mouseDrag (event (mouse, 60, 1));
    const int held = split.position();
    check (held != saved && calls == 0, "the first hand is dragging");
    split.mouseDown (event (*pen, 0, 2));
    check (calls == 0 && saved == defaultPosition && split.position() == held,
           "a second input neither saves the half-way layout nor takes over");
    split.mouseDrag (event (*pen, -60, 2));
    split.mouseUp (event (*pen, -60, 2));
    split.mouseDoubleClick (event (*pen, -60, 2));
    check (calls == 0 && split.position() == held, "the second input is ignored to its release");
    split.mouseDrag (event (mouse, 90, 1));
    const int last = split.position();
    split.mouseUp (event (mouse, 90, 1));
    check (calls == 1 && saved == last && last != defaultPosition, "the first hand finishes its own drag");

    // 復元：見回り、指の次の動き、離し、中断のどれが先に来ても、古い操作は復元の値を上書きしない。
    for (int first = 0; first < 4; ++first)
    {
        split.setPosition (saved = defaultPosition);
        const int count = calls, stamp = 10 + first;
        split.mouseDown (event (mouse, 0, stamp));
        split.mouseDrag (event (mouse, 60, stamp));
        saved = standardPosition;
        ++restores;
        if (first == 0) split.setPosition (saved);
        if (first == 1) split.mouseDrag (event (mouse, 70, stamp));
        if (first == 2) split.mouseUp (event (mouse, 60, stamp));
        if (first == 3) split.finishDrag();
        check (split.position() == standardPosition && saved == standardPosition && calls == count,
               "a restore during a drag wins");
        split.mouseDrag (event (mouse, 90, stamp));
        split.mouseUp (event (mouse, 90, stamp));
        check (split.position() == standardPosition && saved == standardPosition && calls == count,
               "the dropped drag stays dropped");
    }
    // ダブルクリックの 2 回目を押してから離すまでに復元が来た時も、初めの形で上書きしない。
    split.setPosition (saved = numbersLargePosition);
    const int count = calls;
    split.mouseDown (event (mouse, 0, 30));
    saved = standardPosition; ++restores;
    split.mouseUp (event (mouse, 0, 30));
    split.mouseDoubleClick (event (mouse, 0, 30));
    check (split.position() == standardPosition && saved == standardPosition && calls == count,
           "a restore between the presses of a double click wins");
    split.mouseDown (event (mouse, 0, 31)); split.mouseUp (event (mouse, 0, 31));
    split.mouseDoubleClick (event (mouse, 0, 31));
    check (saved == defaultPosition && calls == count + 1, "the next double click works again");
}
}
