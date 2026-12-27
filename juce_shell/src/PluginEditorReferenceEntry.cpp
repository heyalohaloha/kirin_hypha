#include "PluginEditor.h"
#include "HyphaAppNeedsTwoMix.h"
#include "HyphaUnavailableReason.h"
#if ! KIRIN_HYPHA_PRE_DISPLAY
#include "HyphaReferenceAppKeep.h"

// REFERENCE の本体の置き方と、入口・曲の問題の出し方（HyphaReferenceEntryChoice.h）。
void KirinHyphaEditor::layoutReferenceBody (juce::Rectangle<int> body)
{
   #if (defined (__APPLE__) || defined (_WIN32)) && defined (KIRIN_HYPHA_APP_REF_TRIAL)
    const bool referenceVisible = referenceView.isVisible() || referenceAccessView.isVisible();
    auto snapshot = referenceVisible && ! informationBlockedByBlind()
        ? referenceAppEntry.presented (processorRef.postAppSnapshot()) : hypha::app_compare::PostAppSnapshot {};
    // Kirin OS の曲が使えず APP も始まっていなければ、APP の列の代わりに 2 つの入口を出す。
    const bool choose = referenceVisible && snapshot.phase != hypha::app_compare::PostAppSnapshot::Phase::hidden
        && ! informationBlockedByBlind() && hypha::reference_ui::appEntryIdle (snapshot)
        && hypha::reference_ui::songNotUsable (referenceView.state())
        && ! (referenceAccessView.isVisible() && referenceAccessView.showingOwnerHelp());
    const bool appNeedsTwoMix = ! snapshot.twoMix;
    if (choose) snapshot.phase = hypha::app_compare::PostAppSnapshot::Phase::hidden;
    const auto& ref = referenceView.state();
    const bool keepReference = hypha::reference_ui::keepsReferenceBesideApp (ref);
    const bool returnControl = ref.bSelected || ref.heldAttenuationDb < 0.0 || ref.versionBlindArmed;
    const auto footer = observatoryView.footerBounds();
    const auto footerTop = feedbackStrip.clearOfCard (footer.isEmpty() ? -1
        : scaleRoot.getLocalPoint (&observatoryView, footer.getPosition()).getY(), footer);
    using DawView = hypha::app_compare::DawPlaybackView;
    using HostTransport = KirinHyphaProcessorBase::HostTransportReport;
    const auto transport = processorRef.heartbeatLive() ? processorRef.hostTransportReport() : HostTransport::absent;
    referenceAppEntry.setDawPlaybackView (transport == HostTransport::playing ? DawView::playing
        : transport == HostTransport::stopped ? DawView::stopped : DawView::unknown);
    body = referenceAppEntry.layoutIn (body, snapshot, keepReference, referenceAccessView.isVisible(), returnControl, footerTop,
                                       hypha::app_compare::appProtectionFacts (snapshot));
    // A covered Reference must not be reachable by keyboard behind APP.
    hypha::unavailable::set (referenceView, ! body.isEmpty(), "This view is not available here.");
    hypha::unavailable::set (referenceAccessView, ! body.isEmpty(), "This view is not available here.");
    auto& strip = referenceView.footerStatusStrip(); // may sit in the editor footer, outside the view
    hypha::unavailable::set (strip, ! body.isEmpty(), "End the APP comparison to use Reference.");
    for (auto* part : { static_cast<juce::Component*> (&referenceView), static_cast<juce::Component*> (&referenceAccessView),
                        static_cast<juce::Component*> (&strip) })
        part->setAccessible (! body.isEmpty());
    if (referenceAppEntry.isVisible()
        && (scaleRoot.getIndexOfChildComponent (&referenceAppEntry) < scaleRoot.getIndexOfChildComponent (&referenceView)
            || scaleRoot.getIndexOfChildComponent (&referenceAppEntry) < scaleRoot.getIndexOfChildComponent (&referenceAccessView)))
        referenceAppEntry.toFront (false);
    referenceView.setBounds (body);
    referenceAccessView.setBounds (body);
    // 選んである曲の問題は、APP に覆われていない時だけ同じ部品で言う（APP の列はそのまま）。
    const bool problem = ! choose && referenceView.isVisible() && ! body.isEmpty() && ! informationBlockedByBlind()
        && hypha::reference_ui::songHasProblem (referenceView.state());
    referenceEntryChoice.setVisible (choose || problem);
    if (choose || problem) layoutReferenceEntry (appNeedsTwoMix, problem);
   #else
    referenceView.setBounds (body);
    referenceAccessView.setBounds (body);
    const bool problem = referenceView.isVisible() && ! informationBlockedByBlind()
        && hypha::reference_ui::songHasProblem (referenceView.state());
    referenceEntryChoice.setVisible (problem);
    if (problem) layoutReferenceEntry (false, true);
   #endif
}

// 入口の置き場所と働き。利用の権利が無い画面は本体の全部、Kirin OS の画面は A・B・C・V と選ぶ欄の下。
void KirinHyphaEditor::layoutReferenceEntry (bool appNeedsTwoMix, bool problem)
{
    auto& choice = referenceEntryChoice;
    if (choice.getParentComponent() == nullptr)
    {
        scaleRoot.addChildComponent (choice);
        choice.onApp = [this]
        {
           #if (defined (__APPLE__) || defined (_WIN32)) && defined (KIRIN_HYPHA_APP_REF_TRIAL)
            if (referenceAppEntry.request) referenceAppEntry.request (hypha::app_compare::PostAppAction::choose);
           #endif
        };
        choice.onSong = [this]
        {
            using hypha::reference_ui::ActionKind;
            const auto& state = referenceView.state();
            if (state.osAccess == hypha::os_access::State::unowned)
            { if (referenceAccessView.onAbout) referenceAccessView.onAbout(); }
            else if (state.action.kind != ActionKind::none && state.action.kind != ActionKind::lowerAAndPlay
                     && state.action.kind != ActionKind::approveBlindLowerA)
            { if (referenceView.onAction) referenceView.onAction(); }
            else if (! processorRef.requestReferenceRecovery())
                showRefusal ("Kirin OS could not receive the request");
            else feedbackStrip.faults.resolved (hypha::fault::Id::link);
        };
        choice.onOwner = [this] { referenceAccessView.showOwnerHelp(); layoutBodyAndFeedback(); };
    }
    const bool access = referenceAccessView.isVisible();
    auto& host = access ? static_cast<juce::Component&> (referenceAccessView) : static_cast<juce::Component&> (referenceView);
    auto area = host.getBounds();
    if (! access)
    {
        int top = 0;
        for (auto* child : referenceView.getChildren())
            for (const auto* id : { "reference-a", "reference-b", "reference-c", "reference-ref", "reference-preset",
                                    "reference-check", "reference-version", "reference-song-set", "reference-song" })
                if (child->isVisible() && child->getComponentID() == id && child->getBottom() < host.getHeight() / 2)
                    top = juce::jmax (top, child->getBottom());
        area.removeFromTop (top > 0 ? top + 3 : 0);
    }
    // 覆った下は押すことも読み上げることもできない。権利の案内は次の置き直しで戻り、Kirin OS の画面の部品は次の更新で戻る。
    if (access)
    {
        hypha::unavailable::set (referenceAccessView, false, "This view is not available here.");
        referenceAccessView.setAccessible (false);
    }
    else
        for (auto* child : referenceView.getChildren())
            if (child->getBounds().translated (host.getX(), host.getY()).intersects (area))
                child->setVisible (false);
    choice.setBounds (area);
    using hypha::reference_ui::EntryMode;
    const auto& state = referenceView.state();
    const auto mode = problem ? EntryMode::problem
        : ! access && hypha::reference_ui::kirinOsClosed (state) ? EntryMode::songFirst : EntryMode::doors;
    const auto said = problem ? hypha::reference_ui::entryProblem (state)
        : hypha::reference_ui::EntryProblem { hypha::reference_ui::entryChoiceReason (state), {} };
    choice.show (hypha::presentation::forEditor (getWidth(), getHeight()), mode,
                 appNeedsTwoMix ? juce::String (hypha::reference_ui::appNeedsTwoMixReason) : juce::String {},
                 said.what, said.next, access);
    // 覆う相手（Reference の面）より下になった時だけ前へ出す。毎回前へ出すと、後から開いた物の上に出る。
    if (scaleRoot.getIndexOfChildComponent (&choice) < scaleRoot.getIndexOfChildComponent (&host))
        choice.toFront (false);
}
#endif
