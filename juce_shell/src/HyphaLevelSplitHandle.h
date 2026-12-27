#pragma once

#include "HyphaLanguage.h"
#include "HyphaLevelSplit.h"
#include "HyphaLevelSplitMenu.h"
#include "HyphaTheme.h"
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>
#include <juce_gui_basics/juce_gui_basics.h>

namespace hypha::level_split
{
// 数字の面と図の枠の境目の取っ手。当たりは 24px、見た目は細い実線と小さな印（点線は使わない）。
class Handle final : public juce::Component, public juce::SettableTooltipClient, private juce::ComponentListener
{
public:
    static constexpr int hitHeight = 24;
    Handle()
    {
        setWantsKeyboardFocus (true);
        setMouseCursor (juce::MouseCursor::DraggingHandCursor);
        setTitle ("LEVEL layout");
        setTooltip ("Drag to resize the LEVEL graph");
    }
    ~Handle() override { stopWatching(); }
    // 読み上げの今の値：定まった 4 つは MENU と同じ名、間の位置は「図を最大に」までの割合。
    juce::String valueDescription() const
    {
        for (std::size_t i = 0; i < presets.size(); ++i)
            if (presets[i] == current) return i18n::tr (names[i]);
        return juce::String ((current + 5) / 10) + "%";
    }
    int position() const noexcept { return current; }
    // DAW が project の状態を復元した回数と、今の保存の値。editor がつなぐ。
    struct Stored { std::uint32_t restores = 0; int position = defaultPosition; };
    std::function<Stored()> stored;
    // 保存の値を表示へ写す。引いている間は受けない：画面の見回りは、離すまで変わらない保存の値を持って何度も来る。
    // ただし引いている間に DAW が復元した時は、引いている操作を捨てて復元の値を出す。
    void setPosition (int next)
    {
        if (dropIfRestored()) return;
        if (! source) move (storedOrDefault (next));
    }
    // 通常の解放・操作の中断・キーや MENU での確定を同じ口へ。通知より先に取得を解く。
    void choose (int next)
    {
        if (dropIfRestored()) return;
        const int before = source ? startPosition : current;
        stopWatching();
        move (clamped (next));
        repaint();
        if (current != before && onChosen) onChosen (current);
    }
    void finishDrag()
    {
        if (source) choose (current);
    }
    // 表示の見回りで、mouseUp が来なかった場合も拾う。押したまま線の外へ出ただけなら続ける。
    void checkDragCapture()
    {
        if (! source || dropIfRestored()) return;
        auto* peer = getPeer();
        if (! source->isDragging() || source->getComponentUnderMouse() != this
            || source->getLastMouseDownTime() != pressedAt
            || (source->isMouse() && ! juce::ComponentPeer::getCurrentModifiersRealtime().isAnyMouseButtonDown())
            || (peer != nullptr && (! isShowing() || (peerFocused && ! peer->isFocused()))))
            finishDrag();
    }
    void setArea (int newAreaTop, int newAreaHeight, bool newInspection)
    {
        const bool resizedArea = areaTop != newAreaTop || areaHeight != newAreaHeight || inspection != newInspection;
        areaTop = newAreaTop; areaHeight = newAreaHeight; inspection = newInspection;
        if (resizedArea) rebaseDrag();
    }
    // 拡大率だけが変わる場合も、直近の指を新しい領域の座標に直す。
    void rebaseDrag()
    {
        if (source && previewLine >= 0)
            follow (getLocalPoint (nullptr, lastScreenPoint).y);
    }
    // 引く間も字を切らない。段が収まるまでは帯、帯も入らない時は図の見出しに置く。
    int numbers() const noexcept
    {
        if (previewLine < 0) return numbersHeight (current, areaHeight, inspection);
        return previewLine >= firstStripLine ? previewLine - gap / 2 : 0;
    }
    Form form() const noexcept { return formFor (numbers(), inspection); }
    int historyOffset() const noexcept
    {
        if (previewLine >= 0) return previewLine + (numbers() > 0 ? gap / 2 : topLine);
        return historyTop (numbers());
    }
    bool wide() const noexcept { return inspection; }
    // 段 0 の時に図の枠の中の上端へ取る高さ（1 行、200% は 2 行）。
    int headerExtra() const noexcept
    { return form() != Form::line ? 0 : inspection ? 22 : 40; }
    std::function<void()> onMoved;
    std::function<void (int)> onChosen;

    void paint (juce::Graphics& g) override
    {
        const bool lit = source.has_value() || isMouseOverOrDragging() || hasKeyboardFocus (false);
        const auto y = getHeight() * 0.5f;
        g.setColour (juce::Colour (lit ? 0xffcdbb93 : 0x59968c80));
        g.fillRect (4.0f, y - 0.5f, float (getWidth() - 8), lit ? 2.0f : 1.0f);
        g.setColour (juce::Colour (lit ? 0xfff0e2c0 : 0xffcdbb93));
        const float half = lit ? 34.0f : 22.0f;
        g.fillRoundedRectangle (getWidth() * 0.5f - half, y - (lit ? 4.0f : 2.5f), half * 2.0f,
                                lit ? 8.0f : 5.0f, lit ? 4.0f : 2.5f);
        // Short opposing chevrons clarify the vertical resize affordance.
        if (getWidth() >= 80 && getHeight() >= hitHeight)
        {
            const auto x = getWidth() * 0.5f;
            // 矢印は数字の面と図の間（±6）に収める。面の下の字に重ねない。
            const float base = lit ? 4.0f : 3.0f, tip = 5.0f;
            juce::Path arrows;
            arrows.startNewSubPath (x - 3.0f, y - base);
            arrows.lineTo (x, y - tip); arrows.lineTo (x + 3.0f, y - base);
            arrows.startNewSubPath (x - 3.0f, y + base);
            arrows.lineTo (x, y + tip); arrows.lineTo (x + 3.0f, y + base);
            g.strokePath (arrows, juce::PathStrokeType (1.0f));
        }
    }
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }
    void mouseDown (const juce::MouseEvent& event) override
    {
        // 引いている間に押された別の入力（2 本目の指やマウス）は受けず、最初の手を続ける。
        if (source && *source != event.source) return;
        finishDrag();
        startPosition = current;
        restoresAtPress = stored ? stored().restores : 0u;
        source = event.source;
        pressedAt = event.mouseDownTime;
        ignoredRelease.reset();
        peerFocused = getPeer() != nullptr && getPeer()->isFocused();
        for (auto* parent = getParentComponent(); parent != nullptr; parent = parent->getParentComponent())
        {
            parents.emplace_back (parent);
            parent->addComponentListener (this);
        }
    }
    void mouseDrag (const juce::MouseEvent& event) override
    {
        if (! matches (event)) return;
        lastScreenPoint = localPointToGlobal (event.position);
        follow (event.position.y);
    }
    void mouseUp (const juce::MouseEvent& event) override
    {
        if (! matches (event))
        {
            ignoredRelease = event.mouseDownTime;
            return;
        }
        if (previewLine >= 0 || event.getDistanceFromDragStartY() != 0) mouseDrag (event);
        finishDrag();
    }
    void visibilityChanged() override { if (! isVisible()) finishDrag(); }
    void mouseDoubleClick (const juce::MouseEvent& event) override
    {
        // JUCE は遅れた mouseUp の直後にもダブルクリックを送ることがある。
        if (! source && ignoredRelease != event.mouseDownTime) choose (defaultPosition);
    }
    bool keyPressed (const juce::KeyPress& key) override
    {
        if (key == juce::KeyPress::upKey) { choose (stepped (current, 1)); return true; }
        if (key == juce::KeyPress::downKey) { choose (stepped (current, -1)); return true; }
        return false;
    }
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
    {
        class Value final : public juce::AccessibilityValueInterface
        {
        public:
            explicit Value (Handle& h) : handle (h) {}
            bool isReadOnly() const override { return false; }
            double getCurrentValue() const override { return handle.position(); }
            juce::String getCurrentValueAsString() const override { return handle.valueDescription(); }
            void setValue (double next) override { handle.choose (juce::roundToInt (next)); }
            void setValueAsString (const juce::String& next) override
            { if (next.containsOnly ("0123456789") && next.isNotEmpty()) handle.choose (next.getIntValue()); }
            AccessibleValueRange getRange() const override { return { { 0.0, 1000.0 }, 100.0 }; }
        private:
            Handle& handle;
        };
        return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::slider,
            juce::AccessibilityActions(),
            juce::AccessibilityHandler::Interfaces { std::make_unique<Value> (*this) });
    }
    void focusGained (FocusChangeType) override { repaint(); }
    void focusLost (FocusChangeType) override { finishDrag(); repaint(); }

private:
    bool dropIfRestored()
    {
        if (! source || ! stored) return false;
        const auto now = stored();
        if (now.restores == restoresAtPress) return false;
        ignoredRelease = pressedAt; // この押下の mouseUp とダブルクリックも捨てる
        stopWatching();
        previewLine = -1;
        current = storedOrDefault (now.position);
        if (onMoved) onMoved();
        repaint();
        return true;
    }
    bool matches (const juce::MouseEvent& event) const
    {
        return source && *source == event.source && pressedAt == event.mouseDownTime;
    }
    void componentVisibilityChanged (juce::Component& parent) override
    {
        if (! parent.isVisible()) finishDrag();
    }
    void stopWatching()
    {
        source.reset();
        for (auto& parent : parents)
            if (parent != nullptr) parent->removeComponentListener (this);
        parents.clear();
    }
    void follow (float localY)
    {
        if (areaHeight <= 0 || dropIfRestored()) return;
        // 動いた取っ手を基準にした現在の指を、数字と図の領域へ写す。画面の拡大率は二度掛けない。
        const int line = juce::roundToInt (localY + float (getY() - areaTop));
        const int bottom = presetHeights (areaHeight, inspection)[0] + gap / 2;
        move (positionForDrag (startPosition, line, areaHeight, inspection),
              std::clamp (line, topLine, bottom));
    }
    void move (int next, int line = -1)
    {
        const bool changed = current != next;
        if (! changed && previewLine == line) return;
        previewLine = line;
        current = next;
        if (onMoved) onMoved();
        if (! changed) return;
        if (auto* handler = getAccessibilityHandler())
            handler->notifyAccessibilityEvent (juce::AccessibilityEvent::valueChanged);
    }
    int current = defaultPosition, areaTop = 0, areaHeight = 0, previewLine = -1, startPosition = defaultPosition;
    bool inspection = true, peerFocused = false;
    std::optional<juce::MouseInputSource> source;
    juce::Time pressedAt;
    std::uint32_t restoresAtPress = 0;
    std::optional<juce::Time> ignoredRelease;
    juce::Point<float> lastScreenPoint;
    std::vector<juce::Component::SafePointer<juce::Component>> parents;
};
}
