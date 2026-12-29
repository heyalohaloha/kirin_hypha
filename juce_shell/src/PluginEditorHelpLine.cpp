#include "PluginEditor.h"
#include "HyphaFaultTriggers.h"

#include "HyphaHelpLineText.h"
#include "HyphaQueuedStartText.h"

// 2026-10-04：300% 以上ではどの画面も同じ説明の行を使い、項目が何で、どう使うかまで言う。
// 300% 以上の LEVEL・TIME・FREQ・SPACE と REF の B・C・V で項目を指すと、
// その説明を足元に出し、離すと戻る（HyphaHelpLineBar.h）。幅が足りない説明は下端を固定して上へ広げ、全部の語を出す。
// 図・値・タブの説明は操作列の上に出す。足元のボタンの説明は左の状態欄だけに出す。説明は部品の今の
// 説明（吹き出しの文。LEVEL の値の欄と履歴は View の metricHelpAt、REF は helpAt）で、ここでは吹き出しを出さない
// （HoverHelpTooltipWindow がエディターの印を見る）。長すぎる説明は HyphaHelpLineText.h の版。REF の A・Blind の
// 画面と 200% 以下は今までどおり吹き出し。

bool KirinHyphaEditor::helpLineActive() const
{
    using namespace hypha::observatory;
    if (densityForWidth (displayViewport (getWidth(), getHeight()).width) != Density::inspection
        || observatoryView.hybridVuVisible() || observatoryView.footerBounds().isEmpty())
        return false;
    if (keysPanel.isVisible()) return false;
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    if (localBlindOpen || liveBlindOpen) return false;
    if (observatoryView.domain() == Domain::reference)
        return isPost && referenceView.isVisible() && referenceView.helpInLine();
   #endif
    return observatoryView.domain() != Domain::reference;
}

KirinHyphaEditor::HelpLine KirinHyphaEditor::helpLineAt (juce::Point<int> point)
{
    if (! helpLineActive() || ! hypha::HoverHelpPreference::shared().isEnabled()) return {};
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    // A REF status cut to fit the footer reads whole, across the footer row, while it is pointed at (2026-10-05).
    if (auto& strip = referenceView.footerStatusStrip(); isPost && strip.isShowing() && strip.getParentComponent() == &scaleRoot)
        if (const auto whole = referenceView.statusLineHelp (strip.getLocalPoint (this, point)); whole.isNotEmpty())
            return { whole, ! observatoryView.footerControlsInUse() };
   #endif
    // 押した操作の理由を見せている間は、状態の行そのものを指した時のほかは何も重ねない。
    if (refusalHeld() && ! pointsAtStatus (getComponentAt (point))) return {};
    // In the footer row only the footer's own controls speak, and only in the status at its left.
    const bool inFooter = getLocalArea (&scaleRoot, observatoryView.footerBounds()).contains (point);
    const bool wholeRow = ! inFooter && ! observatoryView.footerControlsInUse();
    // The key of what is pointed at goes beside its help (HyphaHelpLineBar.h).
    const auto* pointed = getComponentAt (point);
    auto mark = pointed != nullptr ? hypha::shortcuts::controlMark (*pointed) : juce::String();
    // 足元の釦を指している時の印はキーだけを言う。「BLIND E」は知らせが途中で切れた字に見える。
    if (inFooter && mark.isNotEmpty())
        mark = hypha::i18n::tr ("Key %1").replace ("%1", mark.fromLastOccurrenceOf (" ", false, false));
    for (auto* under = getComponentAt (point); under != nullptr && under != this; under = under->getParentComponent())
    {
        // The status tells its whole story there when it has one; otherwise its tooltip only repeats
        // the line it already shows, and the status is not a help.
        if (under == &feedbackStrip || under == &observatoryView.feedbackDetailsAnchor())
        {
            const auto story = statusStory();
            return story.isEmpty() ? HelpLine {} : HelpLine { story.joinIntoString (" "), ! observatoryView.footerControlsInUse() };
        }
        // A disabled measurement start speaks the same reason as a press, not the
        // action label nor its shortcut. Keep both short clauses on the full footer.
        const auto id = under->getComponentID();
        if (! under->isEnabled()
            && (id == "measure-signal-start" || id == "measure-auto-run" || id == "measure-repeat"))
            if (const auto reason = hypha::unavailable::reasonAt (under); reason.isNotEmpty())
                return { reason.replace ("\n", "  "), wholeRow, {} };
        if (const auto* next = under->getProperties().getVarPointer ("hyphaFooterHelp"))
            return { hypha::help_line::forLine (next->toString(), wholeRow), wholeRow, mark };
        juce::String text;
       #if ! KIRIN_HYPHA_PRE_DISPLAY
        if (under == &referenceView)
            text = referenceView.helpAt (referenceView.getLocalPoint (this, point));
        else
       #endif
        if (under == &observatoryView)
            text = observatoryView.metricHelpAt (observatoryView.getLocalPoint (this, point));
        else if (auto* client = dynamic_cast<juce::TooltipClient*> (under))
            text = client->getTooltip();
        if (text.isNotEmpty()) return { hypha::help_line::forLine (text, wholeRow), wholeRow, mark };
    }
    return mark.isNotEmpty() ? HelpLine { {}, wholeRow, mark } : HelpLine {};
}

void KirinHyphaEditor::updateHelpLine()
{
    const bool active = helpLineActive();
    const auto& property = hypha::reference_ui::help::shownInLineProperty;
    if (static_cast<bool> (getProperties().getWithDefault (property, false)) != active)
        getProperties().set (property, active);
    const auto line = active && tooltip.pointerBelongsToEditor() && isMouseOverOrDragging (true) ? helpLineAt (getMouseXYRelative()) : HelpLine {};
    const auto footer = observatoryView.footerBounds();
    const bool card = feedbackStrip.isVisible() && feedbackStrip.faultShown() != hypha::fault::Id::none;
    helpLineBar.keepClear = card ? feedbackStrip.getBounds() : juce::Rectangle<int>();
    if (line.wholeRow)
        return helpLineBar.showAboveControls (line.text, footer, observatoryView.footerMenuSizeStart(),
                                              logicalPresentationContext(), line.mark, observatoryView.footerSaysNothingNew());
    auto area = footer;
    if (line.text.isNotEmpty() || line.mark.isNotEmpty())
    {
        // The status at the left: up to the first control in the footer row, so none is hidden.
        std::vector<juce::Component*> owners { &observatoryView };
       #if ! KIRIN_HYPHA_PRE_DISPLAY
        if (isPost && referenceView.footerStatusStrip().getParentComponent() == &scaleRoot)
            owners.push_back (&referenceView.footerStatusStrip());
       #endif
        for (auto* owner : owners)
            for (auto* child : owner->getChildren())
                if (const auto bounds = scaleRoot.getLocalArea (owner, child->getBounds());
                    child->isVisible() && child != &observatoryView.feedbackDetailsAnchor()
                    && dynamic_cast<juce::Button*> (child) != nullptr && footer.contains (bounds.getCentre()))
                    area.setRight (juce::jmin (area.getRight(), bounds.getX() - 4));
    }
    helpLineBar.show (line.text, area, footer, logicalPresentationContext(), line.mark,
                      observatoryView.footerNoticeBeside (area.getRight()));
}

juce::StringArray KirinHyphaEditor::statusStory() const
{
    // Attach the recovery to the displayed notice, never to a stale tail or a dismissed toast.
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    if (! liveCompareStory.isEmpty() && (observatoryView.feedback() == liveCompareWarning
        || (observatoryView.feedback().containsChar ('\n') && observatoryView.feedback()
            .upToFirstOccurrenceOf ("\n", false, false) == hypha::i18n::tr (liveCompareWarning))))
        return liveCompareStory;
   #endif
    return {};
}

void KirinHyphaEditor::mouseMove (const juce::MouseEvent&) { updateHelpLine(); }
void KirinHyphaEditor::mouseEnter (const juce::MouseEvent&) { updateHelpLine(); }
void KirinHyphaEditor::mouseExit (const juce::MouseEvent&) { updateHelpLine(); }

bool KirinHyphaEditor::pointsAtStatus (const juce::Component* under)
{
    for (; under != nullptr && under != this; under = under->getParentComponent())
    {
        if (under == &feedbackStrip || under == &observatoryView.feedbackDetailsAnchor()) return true;
       #if ! KIRIN_HYPHA_PRE_DISPLAY
        if (under == &referenceView.footerStatusStrip()) return true;
       #endif
    }
    return false;
}

// 6 秒。ポインターを動かしても消さず、次の断りが来れば新しい理由で数え直す。6 秒の後は見回りが説明の行を戻す。
void KirinHyphaEditor::holdRefusal()
{
    refusalUntil = nowSecs() + refusalSeconds;
    if (! tooltip.heldBack)
        tooltip.heldBack = [this] (juce::Component& item) { return refusalHeld() && ! pointsAtStatus (&item); };
    tooltip.hideTip();
    updateHelpLine();
}

void KirinHyphaEditor::showRefusal (const juce::String& english) { showRefusal (english, {}); }

void KirinHyphaEditor::showRefusal (const juce::String& english, hypha::live_compare_ui::NamedMatchToastScope scope)
{
    showToast (english, scope);
    toastUntil = nowSecs() + refusalSeconds;
    refusalShown = toastText;
    holdRefusal();
}

bool KirinHyphaEditor::showFollowupNotice (const juce::String& english)
{
    if (refusalOnStatus()) { noticeAfterRefusal = english; return false; }
    showToast (english);
    return true;
}

void KirinHyphaEditor::sayNoticeAfterRefusal (double now)
{
    if (noticeAfterRefusal.isEmpty() || refusalHeld()) return;
    if (now < toastUntil && toastText != refusalShown) return; // after a newer notice has had its time
    namedMatchToastScope = {}; toastText = noticeAfterRefusal; noticeAfterRefusal.clear();
    feedbackStrip.faults.report (hypha::fault::trigger (toastText), now);
    toastUntil = now + 3.0;
    automaticPairNotice = false;
    comparisonNoticeReason = KIRIN_COMPARISON_REASON_NONE;
}

// 保存できた：同じ結果なら、別のタブを見ている間に終わっても「保存済み」にし、前の保存の失敗を終わらせる。
void KirinHyphaEditor::noteMeasureFileSaved (const hypha::measure_file::MeasureFileWorker::Intent& intent)
{
    feedbackStrip.faults.resolvedSave();
    if (intent.sound) observatoryView.markFinishedSoundSaved (intent.presentation);
    if (! intent.automatic) return;
    processorRef.noteCurrentAutoFileWritten (intent.presentation, intent.authority);
    observatoryView.setSavedAutoFilePresentation (processorRef.savedAutoFileFor (intent.presentation));
}

// 別の役を押した：前の断りを下げ、新しい結果に替える。
void KirinHyphaEditor::endRefusal()
{
    refusalUntil = 0.0;
    if (refusalShown.isNotEmpty() && toastText == refusalShown)
    {
        toastText.clear();
        toastUntil = 0.0;
        updateFeedback (nowSecs(), false, {});
    }
    refusalShown.clear();
}

#if ! KIRIN_HYPHA_PRE_DISPLAY
void KirinHyphaEditor::holdIfAuditionNotStarted()
{
    if (referenceView.state().pendingAudition.stage != hypha::reference_audition::PendingAuditionView::Stage::none)
        holdRefusal();
}

// 押した役が始まらないと後で分かる（音量が無い・読めない）こともある：新しい押し、または待ちが停止に変わった時。
void KirinHyphaEditor::followAuditionRefusal (std::uint64_t intent)
{
    const auto& pending = referenceView.state().pendingAudition;
    const bool none = pending.stage == hypha::reference_audition::PendingAuditionView::Stage::none;
    const bool waiting = ! none && pending.waiting();
    if (! none && (intent != refusalIntent || (refusalIntentWaiting && ! waiting))) holdRefusal();
    refusalIntent = none ? 0 : intent;
    refusalIntentWaiting = waiting;
}
#endif
