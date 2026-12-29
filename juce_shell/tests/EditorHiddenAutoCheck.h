#pragma once
#include "EditorProductChecks.h"
#include <cstring>
#include <stdexcept>
#include "TestProcessorStorage.h"
#include "../src/HyphaRecordBindingNotice.h"
#include "../src/HyphaReferenceAccessPanel.h"
namespace hypha::tests::editor_product
{
struct AutoNoticePage { using Type = analysis_navigation::Page KirinHyphaEditor::*; friend Type privateMember (AutoNoticePage); };
template struct PrivateAccess<AutoNoticePage, &KirinHyphaEditor::analysisPage>;
struct AutoNoticeSetPage { using Type = void (KirinHyphaEditor::*) (analysis_navigation::Page); friend Type privateMember (AutoNoticeSetPage); };
template struct PrivateAccess<AutoNoticeSetPage, &KirinHyphaEditor::setAnalysisPage>;
struct DrumRestoreDomain { using Type = observatory::Domain KirinHyphaEditor::*; friend Type privateMember (DrumRestoreDomain); };
template struct PrivateAccess<DrumRestoreDomain, &KirinHyphaEditor::observatoryDomain>;
struct DrumRestoreTabs { using Type = TimePageNavigation KirinHyphaEditor::*; friend Type privateMember (DrumRestoreTabs); };
template struct PrivateAccess<DrumRestoreTabs, &KirinHyphaEditor::timePageNavigation>;
struct DrumRestoreRefresh { using Type = void (KirinHyphaEditor::*)(); friend Type privateMember (DrumRestoreRefresh); };
template struct PrivateAccess<DrumRestoreRefresh, &KirinHyphaEditor::refreshObservatory>;
struct AutoNoticeFeedback { using Type = void (KirinHyphaEditor::*) (double, bool, const juce::String&); friend Type privateMember (AutoNoticeFeedback); };
template struct PrivateAccess<AutoNoticeFeedback, &KirinHyphaEditor::updateFeedback>;
struct AutoNoticeShown { using Type = juce::String KirinHyphaEditor::*; friend Type privateMember (AutoNoticeShown); };
template struct PrivateAccess<AutoNoticeShown, &KirinHyphaEditor::shownNotice>;
struct AutoNoticeCall { using Type = void (KirinHyphaEditor::*) (const juce::String&, bool); friend Type privateMember (AutoNoticeCall); };
template struct PrivateAccess<AutoNoticeCall, &KirinHyphaEditor::showAutomaticNotice>;
struct AutoNoticeUntil { using Type = double KirinHyphaEditor::*; friend Type privateMember (AutoNoticeUntil); };
template struct PrivateAccess<AutoNoticeUntil, &KirinHyphaEditor::toastUntil>;

inline void verifyAutomaticNoticeDelivery()
{
    const auto require = [] (bool ok, const char* reason) { if (! ok) throw std::runtime_error (reason); };
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_VST3);
    Processor processor (Processor::Role::Post);
    processor.setMeterContextPreference (meter_context::MeterContext::trackStem, false);
    hypha::tests::prepareFixtureProcessor (processor, 48'000, 960);
    std::unique_ptr<juce::AudioProcessorEditor> owner (processor.createEditorIfNeeded());
    auto* editor = dynamic_cast<KirinHyphaEditor*> (owner.get());
    require (editor != nullptr, "shipping editor exists");
    using Page = analysis_navigation::Page;
    for (const auto context : { meter_context::MeterContext::trackStem, meter_context::MeterContext::twoMix })
    {
        processor.setMeterContextPreference (context, false);
        (editor->*privateMember (AutoNoticeSetPage {})) (Page::attack);
        require (editor->*privateMember (AutoNoticePage {}) == Page::meters,
                 "shipping editor denies DRUM in both meter contexts");
    }
    // A legacy TIME state has no child-page field. Stay in the same TIME
    // domain throughout: a LEVEL to TIME switch must not satisfy the test.
    processor.setObservatoryDomainPreference (observatory::stateValue (observatory::Domain::time));
    (editor->*privateMember (DrumRestoreRefresh {})) ();
    require (editor->*privateMember (DrumRestoreDomain {}) == observatory::Domain::time, "already in TIME");
    juce::MemoryBlock saved;
    processor.getStateInformation (saved);
    (editor->*privateMember (AutoNoticeSetPage {})) (Page::perceptual);
    auto& tabs = editor->*privateMember (DrumRestoreTabs {});
    require (tabs.page() == Page::perceptual, "SHARP visible before legacy TIME restore");
    processor.setStateInformation (saved.getData(), static_cast<int> (saved.getSize()));
    (editor->*privateMember (DrumRestoreRefresh {})) ();
    require (editor->*privateMember (DrumRestoreDomain {}) == observatory::Domain::time
                 && editor->*privateMember (AutoNoticePage {}) == Page::meters
                 && tabs.page() == Page::meters, "same-domain legacy TIME restore visibly opens HISTORY");
    require (processor.requestedAnalysisDemand() == analysis::Demand {}, "legacy TIME restore requests no analyzer");
    for (const auto page : { Page::meters, Page::run, Page::perceptual, Page::absolute })
    {
        (editor->*privateMember (AutoNoticeSetPage {})) (page);
        (editor->*privateMember (DrumRestoreRefresh {})) ();
        require (editor->*privateMember (AutoNoticePage {}) == page,
                 "ordinary TIME selection remains unchanged while refresh retires only closed DRUM");
    }

    // An open native chooser carries project authority separately from view mode.
    hypha::live_compare::Authority context;
    const auto before = context.ticket();
    require (decltype (context)::sameSettledTicket (before, context.ticket()), "same settled project can save");
    {
        const auto r = context.restoringState();
        require (! decltype (context)::sameSettledTicket (before, context.ticket()), "old chooser cannot save during restore");
        require (! decltype (context)::sameSettledTicket (context.ticket(), context.ticket()), "matching transient restore ticket is not settled");
    }
    require (! decltype (context)::sameSettledTicket (before, context.ticket())
             && decltype (context)::sameSettledTicket (context.ticket(), context.ticket()),
             "same visible mode cannot authorise old callback after restoring, fresh interaction may proceed");

    // A version-shaped control, not actual saved 1.1.59 bytes.
    juce::XmlElement stateShape ("KirinHyphaState");
    stateShape.setAttribute ("display_state_version", 5);
    stateShape.setAttribute ("observatory_domain", static_cast<int> (observatory::stateValue (observatory::Domain::measure)));
    for (const auto* literal : { "absent", "", "0", "1", "2", "1unexpected", "3", "-1", "01" })
    {
        stateShape.removeAttribute ("measure_view_mode");
        const juce::String value (literal);
        const bool absent = value == "absent";
        if (! absent) stateShape.setAttribute ("measure_view_mode", value);
        juce::MemoryBlock encoded;
        juce::AudioProcessor::copyXmlToBinary (stateShape, encoded);
        processor.setStateInformation (encoded.getData(), static_cast<int> (encoded.getSize()));
        const bool valid = value.length() == 1 && value.containsOnly ("012");
        require (processor.measureModePreference() == (valid ? value.getIntValue() : 0)
                    && processor.restoredMeasureModeDefaulted() == (! valid && ! absent),
                 "a project from before the setting opens at the default without a notice; a malformed one says so");
    }
    require (! processor.projectStateCouldNotBeRead(),
             "a recognized state with a missing or invalid MEASURE view is not an unreadable project chunk");
    juce::XmlElement unrelated ("NotHyphaState");
    juce::MemoryBlock wrongProduct;
    juce::AudioProcessor::copyXmlToBinary (unrelated, wrongProduct);
    processor.setStateInformation (wrongProduct.getData(), static_cast<int> (wrongProduct.getSize()));
    require (processor.projectStateCouldNotBeRead(), "a non-empty foreign chunk must be reported as unreadable");
    processor.setStateInformation (saved.getData(), static_cast<int> (saved.getSize()));
    require (! processor.projectStateCouldNotBeRead(), "an accepted restore clears the unreadable chunk notice");
    processor.setStateInformation (saved.getData(), static_cast<int> (saved.getSize()));
    (editor->*privateMember (DrumRestoreRefresh {})) ();

    const auto now = juce::Time::getMillisecondCounterHiRes() * 0.001;
    const auto automatic = privateMember (AutoNoticeCall {});
    (editor->*privateMember (ShowToast {})) ("Earlier notice");
    (editor->*automatic) ("Mode notice", true);
    (editor->*privateMember (AutoNoticeFeedback {})) (now, false, "Earlier notice");
    require (editor->*privateMember (AutoNoticeShown {}) == "Earlier notice", "earlier notice retains priority");
    (editor->*privateMember (AutoNoticeUntil {}) = 0.0);
    (editor->*privateMember (AutoNoticeFeedback {})) (now, false, {});
    (editor->*privateMember (AutoNoticeFeedback {})) (now, false, {});
    require (editor->*privateMember (AutoNoticeShown {}) == "Mode notice",
             "deferred change notice names the actual page");
    (editor->*privateMember (ShowToast {})) ("Earlier notice");
    (editor->*automatic) ("First queued", true);
    (editor->*automatic) ("Withdrawn", true);
    (editor->*automatic) ("Withdrawn", false);
    (editor->*automatic) ("Second queued", true);
    const auto expire = [&] {
        editor->*privateMember (AutoNoticeUntil {}) = 0.0;
        (editor->*privateMember (AutoNoticeFeedback {})) (now, false, {});
        (editor->*privateMember (AutoNoticeFeedback {})) (now, false, {});
    };
    expire(); require (editor->*privateMember (AutoNoticeShown {}) == "First queued", "first waiting notice appears");
    expire(); require (editor->*privateMember (AutoNoticeShown {}) == "Second queued", "later notice appears after the first");
    expire(); require ((editor->*privateMember (AutoNoticeShown {})).isEmpty(), "withdrawn notice is not shown");
    (editor->*privateMember (ShowToast {})) ("Earlier notice");
    (editor->*automatic) ("Reverted mode", true);
    (editor->*automatic) ("Reverted mode", false);
    expire(); require ((editor->*privateMember (AutoNoticeShown {})).isEmpty(), "reverting the change withdraws its waiting notice");
    (editor->*privateMember (ShowToast {})) ("Earlier notice");
    (editor->*automatic) ("First queued", true);
    editor->*privateMember (AutoNoticeUntil {}) = 0.0;
    (editor->*privateMember (AutoNoticeFeedback {})) (now, false, {});
    (editor->*automatic) ("Second queued", true);
    (editor->*privateMember (AutoNoticeFeedback {})) (now, false, {});
    require (editor->*privateMember (AutoNoticeShown {}) == "First queued", "new arrivals do not overtake a waiting notice");
    expire(); require (editor->*privateMember (AutoNoticeShown {}) == "Second queued", "the later notice follows in order");
    expire();
    const juce::String wavWaiting = "Measurements saved; waiting for Kirin OS audio (auto link)";
    (editor->*privateMember (AutoNoticeFeedback {})) (now, false, wavWaiting);
    (editor->*automatic) ("Page notice", true);
    (editor->*privateMember (AutoNoticeFeedback {})) (now, false, wavWaiting);
    require (editor->*privateMember (AutoNoticeShown {}) == "Page notice", "audio wait never hides a page-change notice");
    editor->*privateMember (AutoNoticeUntil {}) = 0.0;
    (editor->*privateMember (AutoNoticeFeedback {})) (now, false, wavWaiting);
    require (editor->*privateMember (AutoNoticeShown {}) == wavWaiting, "audio wait returns after the page notice");
}

inline int runAutomaticNoticeDelivery()
{
    try { verifyAutomaticNoticeDelivery(); }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return EXIT_FAILURE; }
    return EXIT_SUCCESS;
}

struct HiddenAutoAccess {};
void enableHiddenAuto (KirinHyphaEditor&, HiddenAutoAccess);
bool hiddenAutoOn (const KirinHyphaEditor&, HiddenAutoAccess);
bool hiddenAutoNotice (const KirinHyphaEditor&, HiddenAutoAccess);
double& hiddenAutoPeak (KirinHyphaEditor&, HiddenAutoAccess);
template <auto Member> struct HiddenAutoMember
{
    friend void enableHiddenAuto (KirinHyphaEditor& e, HiddenAutoAccess) { (e.*Member).on = true; }
    friend bool hiddenAutoOn (const KirinHyphaEditor& e, HiddenAutoAccess) { return (e.*Member).on; }
    friend bool hiddenAutoNotice (const KirinHyphaEditor& e, HiddenAutoAccess)
    { return (e.*Member).hiddenStopNoticePending; }
    friend double& hiddenAutoPeak (KirinHyphaEditor& e, HiddenAutoAccess) { return (e.*Member).peakDbtp; }
};
template struct HiddenAutoMember<&KirinHyphaEditor::liveCompareAuto>;
struct HiddenTimer
{
    using Type = void (KirinHyphaEditor::*)();
    friend Type privateMember (HiddenTimer);
};
template struct PrivateAccess<HiddenTimer, &KirinHyphaEditor::timerCallback>;
struct FollowWaiting
{
    using Type = void (KirinHyphaEditor::*) (const live_compare::Status&, double);
    friend Type privateMember (FollowWaiting);
};
template struct PrivateAccess<FollowWaiting, &KirinHyphaEditor::followLiveCompare>;
struct HiddenToast
{
    using Type = juce::String KirinHyphaEditor::*;
    friend Type privateMember (HiddenToast);
};
template struct PrivateAccess<HiddenToast, &KirinHyphaEditor::toastText>;
struct HiddenToastUntil
{
    using Type = double KirinHyphaEditor::*;
    friend Type privateMember (HiddenToastUntil);
};
template struct PrivateAccess<HiddenToastUntil, &KirinHyphaEditor::toastUntil>;
struct WaitListenUntil { using Type = double KirinHyphaEditor::*; friend Type privateMember (WaitListenUntil); };
template struct PrivateAccess<WaitListenUntil, &KirinHyphaEditor::liveCompareStartAfterReturnUntil>;
struct WaitListenBlind { using Type = bool KirinHyphaEditor::*; friend Type privateMember (WaitListenBlind); };
template struct PrivateAccess<WaitListenBlind, &KirinHyphaEditor::liveCompareStartAfterReturnBlind>;
struct WaitListenKey { using Type = juce::String KirinHyphaEditor::*; friend Type privateMember (WaitListenKey); };
template struct PrivateAccess<WaitListenKey, &KirinHyphaEditor::liveCompareStartAfterReturnKey>;
struct WaitMatchUntil { using Type = double KirinHyphaEditor::*; friend Type privateMember (WaitMatchUntil); };
template struct PrivateAccess<WaitMatchUntil, &KirinHyphaEditor::referenceRematchUntil>;
struct WaitAfterTail { using Type = live_compare_ui::AfterTailWait KirinHyphaEditor::*; friend Type privateMember (WaitAfterTail); };
template struct PrivateAccess<WaitAfterTail, &KirinHyphaEditor::afterTail>;
struct WaitMatchNext { using Type = double KirinHyphaEditor::*; friend Type privateMember (WaitMatchNext); };
template struct PrivateAccess<WaitMatchNext, &KirinHyphaEditor::referenceRematchNextAt>;
struct WaitMatchKey { using Type = juce::String KirinHyphaEditor::*; friend Type privateMember (WaitMatchKey); };
template struct PrivateAccess<WaitMatchKey, &KirinHyphaEditor::referenceRematchKey>;
struct WaitMenu { using Type = juce::PopupMenu (KirinHyphaEditor::*)(const KirinHyphaProcessorBase::DeviceBufferMenu&); friend Type privateMember (WaitMenu); };
template struct PrivateAccess<WaitMenu, &KirinHyphaEditor::operationsMenu>;
struct WaitView { using Type = observatory::View KirinHyphaEditor::*; friend Type privateMember (WaitView); };
template struct PrivateAccess<WaitView, &KirinHyphaEditor::observatoryView>;
struct WaitPairKey { using Type = juce::String (KirinHyphaEditor::*)() const; friend Type privateMember (WaitPairKey); };
template struct PrivateAccess<WaitPairKey, &KirinHyphaEditor::waitingPairKey>;

// Queued LISTEN and C MATCH remain scoped to the original pair.
// never after the window hid or a Stop: the real editor handlers check those before any side effect.
inline void verifyWaitingRequests()
{
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_VST3);
    Processor processor (Processor::Role::Post);
    hypha::tests::prepareFixtureProcessor (processor, 48'000, 512);
    std::unique_ptr<juce::AudioProcessorEditor> owner (processor.createEditor());
    auto* e = dynamic_cast<KirinHyphaEditor*> (owner.get());
    require (e != nullptr, "shipping editor for waiting requests");
    e->setVisible (true);
    const auto now = [] { return juce::Time::getMillisecondCounterHiRes() * 0.001; };
    const auto tick = [&] { (e->*privateMember (HiddenTimer {}))(); };
    const auto pairKey = (e->*privateMember (WaitPairKey {})) ();  // the PRE, its name and the restore ticket
    // Restore revokes the ticket even for the same pair.
    // editor compares the processor's restore and pair generation, not only the PRE id and name.
    {
        juce::MemoryBlock same;
        processor.getStateInformation (same);
        const auto key = pairKey;
        e->*privateMember (HiddenToast {}) = {};
        e->*privateMember (WaitListenUntil {}) = now() + 5.0; e->*privateMember (WaitListenKey {}) = key;
        processor.setStateInformation (same.getData(), static_cast<int> (same.getSize()));
        tick();
        require (e->*privateMember (WaitListenUntil {}) <= 0.0
                     && (e->*privateMember (HiddenToast {})).isEmpty() && ! processor.liveCompareStatus().active,
                 "restore drops the pending LISTEN");
    }
    // V, C or B waiting for the A/B tail: another pair drops it without starting anything.
    {
        auto& waiting = e->*privateMember (WaitAfterTail {});
        waiting.action = live_compare_ui::AfterTail::referenceC; waiting.pairKey = "another PRE|"; tick();
        require ((e->*privateMember (WaitAfterTail {})).action == live_compare_ui::AfterTail::none
                     && ! processor.referenceAuditionSnapshot().bSelected,
                 "a press waiting for the A/B tail is dropped when the pair changes");
    }
    // LISTEN after RETURN and C MATCH: another target drops the press without starting or matching.
    e->*privateMember (HiddenToast {}) = {};
    e->*privateMember (WaitListenUntil {}) = now() + 5.0; e->*privateMember (WaitListenKey {}) = "another PRE|";
    e->*privateMember (WaitMatchUntil {}) = now() + 5.0; e->*privateMember (WaitMatchNext {}) = 0.0;
    e->*privateMember (WaitMatchKey {}) = "another C"; tick();
    require (e->*privateMember (WaitListenUntil {}) <= 0.0 && ! processor.liveCompareStatus().active,
             "a LISTEN press for another pair is dropped without starting LISTEN");
    require (e->*privateMember (WaitMatchUntil {}) <= 0.0 && (e->*privateMember (HiddenToast {})).isEmpty(),
             "a MATCH for another C is dropped without matching");
    // A waiting C MATCH has no deadline: it never asks for MATCH again. It ends only with its C
    // (no C sounds here, so it ends quietly).
    e->*privateMember (HiddenToast {}) = {};
    e->*privateMember (WaitMatchUntil {}) = 1.0; e->*privateMember (WaitMatchNext {}) = 0.0;
    e->*privateMember (WaitMatchKey {}) = {}; tick();
    require (e->*privateMember (WaitMatchUntil {}) <= 0.0 && (e->*privateMember (HiddenToast {})).isEmpty(),
             "a waiting C MATCH never asks for another press");
    e->*privateMember (WaitListenBlind {}) = true;
    e->*privateMember (WaitListenUntil {}) = now() + 5.0; e->*privateMember (WaitListenKey {}) = "another PRE|"; tick();
    require (e->*privateMember (WaitListenUntil {}) <= 0.0 && processor.liveBlindStatus().stage == live_compare::BlindStage::idle,
             "a BLIND press for another pair is dropped without starting BLIND");
    e->*privateMember (WaitListenBlind {}) = false;
    // Hiding the window drops every press that has not started.
    e->*privateMember (WaitListenUntil {}) = now() + 5.0;
    e->*privateMember (WaitMatchUntil {}) = now() + 5.0;
    (e->*privateMember (WaitAfterTail {})).action = live_compare_ui::AfterTail::referenceB;
    e->setVisible (false); tick();
    require (e->*privateMember (WaitListenUntil {}) <= 0.0
                 && e->*privateMember (WaitMatchUntil {}) <= 0.0
                 && (e->*privateMember (WaitAfterTail {})).action == live_compare_ui::AfterTail::none,
             "a hidden window drops every waiting press");
    processor.editorBeingDeleted (owner.get());
    owner.reset();
    processor.releaseResources();
}

// INV-LC16 with an actual LISTEN (the notice rig): a closed window's AUTO belongs to its LISTEN. A loop
// wrap and a playback gap while it is closed move sessionGeneration, not the LISTEN: the reopened
// window continues AUTO.
template <typename Rig> void verifyClosedAutoAcrossTimeline (Rig& r)
{
    require (hiddenAutoOn (*r.editor, {}), "AUTO is on as the window closes");
    const auto before = r.post->liveCompareStatus().sessionGeneration;
    r.close();
    r.clock.position = 0; r.advance (0.2);  // the host's loop returns to its start
    r.clock.playing = false; r.advance (0.05); r.clock.playing = true; r.advance (0.3);
    const auto closed = r.post->liveCompareStatus();
    require (closed.active && closed.sessionGeneration != before,
             "a loop wrap and a playback gap keep LISTEN and move sessionGeneration");
    r.open(); r.advance (0.03);
    require (hiddenAutoOn (*r.editor, {}) && ! hiddenAutoNotice (*r.editor, {}),
             "a reopened window continues AUTO across a loop wrap and a playback gap");
}

// END while the window is closed ends AUTO with the LISTEN; the reopened window says AUTO stopped
// instead of showing MATCH silently.
template <typename Rig> void verifyClosedAutoEnded (Rig& r)
{
    enableHiddenAuto (*r.editor, {});
    r.close(); r.post->finishLiveCompare(); r.advance (3.3);
    r.open(); r.advance (0.03);
    require (! hiddenAutoOn (*r.editor, {}) && r.view().feedback() == "AUTO stopped while hidden. Retry",
             "END while closed does not continue AUTO, and the reopened window says AUTO stopped");
    r.editor.get()->*privateMember (HiddenToastUntil {}) = 0.0; r.advance (0.03);
}

inline void verifyHiddenAutoStops()
{
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_VST3);
    Processor processor (Processor::Role::Post);
    hypha::tests::prepareFixtureProcessor (processor, 48'000, 512);
    std::unique_ptr<juce::AudioProcessorEditor> owner (processor.createEditor());
    auto* editor = dynamic_cast<KirinHyphaEditor*> (owner.get());
    require (editor != nullptr, "shipping editor for hidden AUTO fixture");
    const auto before = processor.liveCompareStatus();
    auto waiting = before;
    waiting.active = true; waiting.matched = false; waiting.matchHeld = true;
    waiting.matchReady = false; waiting.verdict = live_compare::Verdict::calibrating;
    enableHiddenAuto (*editor, {});
    (editor->*privateMember (FollowWaiting {})) (waiting, 1000.0);
    require (hiddenAutoOn (*editor, {}) && processor.liveCompareStatus().gain == before.gain
             && processor.liveCompareStatus().postTarget == before.postTarget,
             "AUTO waits without moving gain until timing is verified");
    waiting.matchReady = true; waiting.verdict = live_compare::Verdict::accepted;
    waiting.observation = live_compare::RecoveryReason::clockMissing;
    (editor->*privateMember (FollowWaiting {})) (waiting, 1000.0);
    require (hiddenAutoOn (*editor, {}) && processor.liveCompareStatus().gain == before.gain
             && processor.liveCompareStatus().postTarget == before.postTarget,
             "an unverified observation cannot move AUTO gain");
    enableHiddenAuto (*editor, {});
    editor->setVisible (false);
    for (int n = 0; n < 5; ++n) (editor->*privateMember (HiddenTimer {}))();
    require (hiddenAutoOn (*editor, {}) && ! hiddenAutoNotice (*editor, {}),
             "a hidden window rests AUTO across hidden ticks without a stop notice");
    const auto after = processor.liveCompareStatus();
    require (std::memcmp (&after.gain, &before.gain, sizeof (after.gain)) == 0
             && std::memcmp (&after.postTarget, &before.postTarget, sizeof (after.postTarget)) == 0,
             "resting hidden AUTO preserves the approved PRE gain and POST attenuation");
    editor->*privateMember (HiddenToast {}) = "Capture could not be attached";
    editor->*privateMember (HiddenToastUntil {}) = juce::Time::getMillisecondCounterHiRes() * 0.001 + 3.0;
    editor->setVisible (true);
    (editor->*privateMember (HiddenTimer {}))();
    require (! hiddenAutoNotice (*editor, {})
             && editor->*privateMember (HiddenToast {}) == "Capture could not be attached",
             "a notice with no actual LISTEN session is discarded without overwriting Capture failure");
    editor->*privateMember (HiddenToastUntil {}) = 0.0;
    (editor->*privateMember (HiddenTimer {}))();
    require (! hiddenAutoOn (*editor, {}) && ! hiddenAutoNotice (*editor, {})
             && (editor->*privateMember (HiddenToast {})).isEmpty(),
             "an inactive session ends AUTO without a notice");
    editor->setVisible (false);
    (editor->*privateMember (HiddenTimer {}))();
    require (! hiddenAutoNotice (*editor, {}), "hiding without AUTO adds no stop notice");
    processor.editorBeingDeleted (owner.get());
    owner.reset();
    processor.releaseResources();
    verifyWaitingRequests();
}

// Exercise the real editor boundary with an isolated processor: the ongoing Record notice is
// suppressed only on compact B/C/V, while a user-action toast and the other surfaces keep working.
inline void verifyCompactReferenceNotices()
{
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_VST3);
    Processor processor (Processor::Role::Post);
    hypha::tests::prepareFixtureProcessor (processor, 48'000, 960);
    std::unique_ptr<juce::AudioProcessorEditor> owner (processor.createEditorIfNeeded());
    auto* editor = dynamic_cast<KirinHyphaEditor*> (owner.get());
    require (editor != nullptr, "compact notice editor exists");
    editor->setSize (300, 200);
    auto* view = component<observatory::View> (*editor);
    auto* panel = component<reference_ui::Component> (*editor);
    auto* access = component<reference_ui::AccessPanel> (*editor);
    auto* strip = component<FeedbackStrip> (*editor);
    require (view && panel && strip, "compact notice surfaces exist");
    view->setDomain (observatory::Domain::reference);
    if (access) access->setVisible (false);
    panel->setVisible (true);
    const auto update = privateMember (AutoNoticeFeedback {});
    const auto now = juce::Time::getMillisecondCounterHiRes() * 0.001;
    for (const int slot : { 3, 2, 1 })
    {
        auto state = panel->state(); state.separateComparisons = true; state.comparisonSlot = slot;
        panel->setState (state);
        editor->*privateMember (AutoNoticeUntil {}) = 0.0;
        (editor->*update) (now, false, record_ui::wavWaiting);
        require (view->feedback().isEmpty() && ! strip->isVisible(), "Record waiting notice is hidden on compact B, C and V");
        require (view->analysisBodyBounds().getBottom() > view->statusStripBounds().getY(),
                 "hidden notice releases its folded footer space");
        (editor->*privateMember (ShowToast {})) ("Capture saved");
        (editor->*update) (now, false, record_ui::wavWaiting);
        require (view->feedback() == "Capture saved" && strip->isVisible()
                     && view->statusStripBounds().getHeight() < 25,
                 "a direct action still produces one visible line");
    }
    editor->*privateMember (AutoNoticeUntil {}) = 0.0;
    auto state = panel->state(); state.comparisonSlot = 0; panel->setState (state);
    (editor->*update) (now, false, record_ui::wavWaiting);
    require (view->feedback() == record_ui::wavWaiting, "the A page keeps the Record notice");
    editor->setSize (450, 300); state.comparisonSlot = 3; panel->setState (state); panel->setVisible (true);
    (editor->*update) (now, false, record_ui::wavWaiting);
    require (view->feedback() == record_ui::wavWaiting, "150% keeps the Record notice");
    panel->setVisible (false); view->setDomain (observatory::Domain::level); editor->setSize (300, 200);
    (editor->*update) (now, false, record_ui::wavWaiting);
    require (view->feedback() == record_ui::wavWaiting, "other surfaces keep the Record notice");
    processor.editorBeingDeleted (owner.get()); owner.reset(); processor.releaseResources();
}

}
