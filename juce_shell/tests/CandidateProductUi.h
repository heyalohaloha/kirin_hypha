#pragma once
#include <memory>
#include <vector>
#include "ReferenceSelectionReopenTest.h"
#include "../src/PluginEditor.h"
#include <functional>
#include "../src/HyphaPairLabels.h"
#include <iostream>
#include "../src/HyphaLiveBlindComponent.h"
#include "../src/HyphaTextStyle.h"
#include "../src/HyphaObservatoryView.h"

namespace hypha::tests
{
inline juce::String candidateMenuExpectedText; // one extra line the next real PRE2 menu must show
// Only schedule the actual editor timer deterministically. Choices still enter through buttons
// and their native menus; no alternate product start or output implementation is installed.
struct CandidateEditorTick
{
    using Type = void (KirinHyphaEditor::*)();
    friend Type candidateEditorTick (CandidateEditorTick);
};
template<class Tag, typename Tag::Type Member> struct CandidateEditorAccess
{ friend typename Tag::Type candidateEditorTick (Tag) { return Member; } };
template struct CandidateEditorAccess<CandidateEditorTick, &KirinHyphaEditor::timerCallback>;
struct CandidateEditorDeadline
{
    using Type = double KirinHyphaEditor::*;
    friend Type candidateEditorTick (CandidateEditorDeadline);
};
template struct CandidateEditorAccess<CandidateEditorDeadline, &KirinHyphaEditor::liveCompareStartAfterReturnUntil>;
inline void expireCandidateEntryDeadline (juce::AudioProcessorEditor& editor)
{ dynamic_cast<KirinHyphaEditor&> (editor).*candidateEditorTick (CandidateEditorDeadline {}) = 1.0; }
inline bool candidateEntryPending (juce::AudioProcessorEditor& editor)
{ return dynamic_cast<KirinHyphaEditor&> (editor).*candidateEditorTick (CandidateEditorDeadline {}) > 0.0; }
inline double& candidateEntryDeadline (juce::AudioProcessorEditor& editor)
{ return dynamic_cast<KirinHyphaEditor&> (editor).*candidateEditorTick (CandidateEditorDeadline {}); }
struct CandidateEditorWarning
{
    using Type = juce::String KirinHyphaEditor::*;
    friend Type candidateEditorTick (CandidateEditorWarning);
};
template struct CandidateEditorAccess<CandidateEditorWarning, &KirinHyphaEditor::liveCompareWarning>;
struct CandidateEditorToast
{
    using Type = juce::String KirinHyphaEditor::*;
    friend Type candidateEditorTick (CandidateEditorToast);
};
template struct CandidateEditorAccess<CandidateEditorToast, &KirinHyphaEditor::toastText>;
struct CandidateEditorWaitTail
{
    using Type = bool (KirinHyphaEditor::*) (hypha::output_owner::Activity, hypha::live_compare_ui::AfterTail);
    friend Type candidateEditorTick (CandidateEditorWaitTail);
};
template struct CandidateEditorAccess<CandidateEditorWaitTail, &KirinHyphaEditor::waitsForAbTail>;
struct CandidateEditorServiceTail
{
    using Type = void (KirinHyphaEditor::*)();
    friend Type candidateEditorTick (CandidateEditorServiceTail);
};
template struct CandidateEditorAccess<CandidateEditorServiceTail, &KirinHyphaEditor::serviceAfterTailPress>;
struct CandidateEditorTailState
{
    using Type = hypha::live_compare_ui::AfterTailWait KirinHyphaEditor::*;
    friend Type candidateEditorTick (CandidateEditorTailState);
};
template struct CandidateEditorAccess<CandidateEditorTailState, &KirinHyphaEditor::afterTail>;
struct CandidateEditorDomain
{
    using Type = hypha::observatory::Domain KirinHyphaEditor::*;
    friend Type candidateEditorTick (CandidateEditorDomain);
};
template struct CandidateEditorAccess<CandidateEditorDomain, &KirinHyphaEditor::observatoryDomain>;
inline juce::String candidateToast (juce::AudioProcessorEditor& editor)
{ return dynamic_cast<KirinHyphaEditor&> (editor).*candidateEditorTick (CandidateEditorToast {}); }
inline void candidateTick (juce::AudioProcessorEditor& editor)
{ (dynamic_cast<KirinHyphaEditor&> (editor).*candidateEditorTick (CandidateEditorTick {}))(); }

inline juce::Component* candidateControl (juce::Component& component, const juce::String& id)
{
    if (component.getComponentID() == id) return &component;
    for (auto* child : component.getChildren())
        if (auto* found = candidateControl (*child, id)) return found;
    return nullptr;
}

inline const observatory::View* candidateView (const juce::Component& component)
{
    if (const auto* view = dynamic_cast<const observatory::View*> (&component)) return view;
    for (const auto* child : component.getChildren())
        if (const auto* found = candidateView (*child)) return found;
    return nullptr;
}

inline juce::String candidateMenuText (juce::Component& component)
{
    auto text = component.getAccessibilityHandler() ? component.getAccessibilityHandler()->getTitle() : component.getTitle();
    for (auto* child : component.getChildren()) text += "\n" + candidateMenuText (*child);
    return text;
}

inline bool candidatePressMenuItem (juce::Component& component, const juce::String& label)
{
    if (auto* handler = component.getAccessibilityHandler(); handler && handler->getTitle() == label
        && handler->getActions().invoke (juce::AccessibilityActionType::press)) return true;
    for (auto* child : component.getChildren()) if (candidatePressMenuItem (*child, label)) return true;
    return false;
}

template<class Require> void pressComparisonMenuEntry (juce::AudioProcessorEditor& editor,
                                                      const juce::String& label, Require require)
{
    auto* menu = dynamic_cast<juce::Button*> (candidateControl (editor, "observatory-menu"));
    require (menu && menu->isVisible() && menu->onClick, "the actual MENU remains available during return");
    require (juce::MessageManager::callAsync ([menu] { menu->onClick(); }), "open the product MENU");
    require (afterQueuedMessages ([&]
    {
        auto& modal = *juce::ModalComponentManager::getInstance();
        require (modal.getNumModalComponents() == 1 && candidatePressMenuItem (*modal.getModalComponent (0), label),
                 "activate the requested comparison through the actual MENU item");
    }), "deliver the MENU selection");
}

template<class Require> void verifyCandidateRecovery (KirinHyphaProcessorBase& post, Require require, bool bypassed)
{
    auto editor = std::unique_ptr<juce::AudioProcessorEditor> (post.createEditorIfNeeded());
    require (editor != nullptr, "open the actual recovery surface");
    editor->setVisible (true); candidateTick (*editor);
    const auto warning = dynamic_cast<KirinHyphaEditor&> (*editor).*candidateEditorTick (CandidateEditorWarning {});
    require (warning == (bypassed ? "A/B: enable PRE2; bypass is on"
                                  : "A/B: timing unavailable; check PRE1 and PRE2"),
             "actual recovery distinguishes known bypass from an unverified placement without ending A/B");
    require (post.candidateCompareActive(), "recovery guidance retains the explicit comparison");
    post.editorBeingDeleted (editor.get());
}

template<class Require> void enterCandidateThroughEditor (KirinHyphaProcessorBase& post, Require require,
    std::function<void(juce::AudioProcessorEditor&)> completeReturn = {}, juce::MemoryBlock* beforeStart = nullptr,
    bool throughKey = false, bool cancelPlacement = false)
{
    auto editor = std::unique_ptr<juce::AudioProcessorEditor> (post.createEditorIfNeeded());
    require (editor != nullptr, "A/B opens the real product editor");
    editor->setSize (900, 600); editor->setVisible (true);
    // A key reaches only a showing window, as a host gives it.
    juce::DocumentWindow keysWindow ("Keys", juce::Colours::black, juce::DocumentWindow::minimiseButton);
    if (throughKey)
    {
        keysWindow.setContentNonOwned (editor.get(), true);
        keysWindow.setVisible (true);
        editor->grabKeyboardFocus();
        require (editor->getPeer() != nullptr && editor->isShowing(), "A/B's key needs its native window");
    }
    candidateTick (*editor); // publish the processor's current state before inspecting its controls
    if (beforeStart) post.getStateInformation (*beforeStart);
    const auto preview = juce::SystemStats::getEnvironmentVariable ("KIRIN_HYPHA_CANDIDATE_PREVIEW", {});
    if (preview.isNotEmpty())
    {
        const auto file = juce::File (preview).getChildFile ("product-entry-" + juce::String (int (i18n::current())) + ".png");
        auto stream = file.createOutputStream();
        require (stream && stream->setPosition (0) && stream->truncate().wasOk()
            && juce::PNGImageFormat().writeImageToStream (editor->createComponentSnapshot (editor->getLocalBounds()), *stream),
            "actual A/B entry preview is rendered");
    }
    auto* button = dynamic_cast<juce::Button*> (candidateControl (*editor, "observatory-candidate-compare"));
    require (button != nullptr && button->onClick, "A/B is an actual product button");
    require (button->isEnabled(), "A/B entry stays usable while an approved level is held");
    auto& modal = *juce::ModalComponentManager::getInstance();
    int choiceIndex = 0;
    const auto choose = [&]
    {
        if (modal.getNumModalComponents() != 1)
        {
            std::cerr << "candidate menu " << choiceIndex << ": modal=" << modal.getNumModalComponents()
                << ", candidates=" << post.enumeratePreCandidates().size() << ", record=" << post.isRecording()
                << ", isolated=" << post.candidateMeasurementIsolated() << '\n';
            if (const auto* view = candidateView (*editor))
                std::cerr << "candidate entry feedback: " << view->feedback() << '\n';
        }
        require (modal.getNumModalComponents() == 1, "the requested choice opens once");
        auto* menu = modal.getModalComponent (0);
        require (menu != nullptr, "the actual menu is present");
        const auto root = juce::SystemStats::getEnvironmentVariable ("KIRIN_HYPHA_CANDIDATE_PREVIEW", {});
        if (root.isNotEmpty())
        {
            const auto file = juce::File (root).getChildFile ("entry-" + juce::String (int (i18n::current()))
                + "-" + juce::String (choiceIndex) + ".png");
            auto stream = file.createOutputStream();
            require (stream && stream->setPosition (0) && stream->truncate().wasOk()
                && juce::PNGImageFormat().writeImageToStream (menu->createComponentSnapshot (menu->getLocalBounds()), *stream),
                "actual candidate menu preview is rendered");
        }
        const auto text = candidateMenuText (*menu);
        if (choiceIndex == 1)
        {
            require (text.contains (juce::String::fromUTF8 (u8"PRE1 → A → PRE2 → B → POST")),
                     "the real placement menu preserves every UTF-8 arrow");
            const auto hardware = text_style::shownText ("One track. Hardware in A or B.");
            require (text.contains (hardware) || text.contains ("One track. Hardware in A or B."),
                     "the actual placement menu permits hardware on either side");
            require (hardware == (i18n::current() == i18n::Language::english ? "One track. Hardware in A or B."
                : juce::String::fromUTF8 (u8"同じトラック。実機はA・Bどちらにも。")),
                "the hardware placement line renders the complete meaning in either language");
        }
        else
        {
            for (const auto& candidate : post.enumeratePreCandidatesForMenu())
                if (candidate.instanceId != post.pairedPreInstanceId())
                    require (text.contains (hypha::pair_labels::menuLabel (post.enumeratePreCandidatesForMenu(), candidate)),
                             "the real PRE2 menu uses the normal pair label");
            require (text.contains (candidateMenuExpectedText), "the real PRE2 menu shows the expected mark");
        }
        require (std::abs (menu->getScreenBounds().getCentreX() - button->getScreenBounds().getCentreX()) < 300,
                 "both native menus are anchored to the A/B button");
        ++choiceIndex;
        if (cancelPlacement && choiceIndex == 2)
        {
            menu->keyPressed (juce::KeyPress (juce::KeyPress::escapeKey));
            return;
        }
        menu->keyPressed (juce::KeyPress (juce::KeyPress::upKey));
        menu->keyPressed (juce::KeyPress (juce::KeyPress::returnKey));
    };
    // This background native host deliberately never takes OS focus. Keep each real menu's
    // opening and keyboard choice in one GUI batch, before its focus-loss timer dismisses it.
    if (throughKey)
        require (juce::MessageManager::callAsync ([peer = editor->getPeer()]
        {
            peer->handleKeyPress (juce::KeyPress ('W'));
            peer->handleKeyUpOrDown (false);
        }), "queue the actual W press");
    else if (button->isVisible())
        require (juce::MessageManager::callAsync ([button] { button->onClick(); }), "queue the actual A/B press");
    else pressComparisonMenuEntry (*editor, "A/B", require);
    // The placement menu opens from the first menu's queued result. Its choice is posted behind
    // that result, before any later timer message: a loaded machine cannot dismiss it first.
    const auto place = [&]
    {
        require (! post.candidateCompareActive(), "selecting PRE2 alone does not start replacement");
        choose();
    };
    require (afterQueuedMessages ([&]
    {
        choose();
        require (juce::MessageManager::callAsync ([&place] { place(); }), "queue the placement choice");
    }), "choose PRE2 in the product menu");
    require (afterQueuedMessages ([] {}), "complete the placement menu");
    require (afterQueuedMessages ([] {}), "deliver the placement menu result");
    if (cancelPlacement)
    {
        require (!post.candidateCompareActive() && !post.candidateMeasurementIsolated()
                    && !candidateEntryPending (*editor),
                 "escaping the placement prompt starts no replacement, isolation or deferred press");
        if (throughKey) keysWindow.clearContentComponent();
        post.editorBeingDeleted (editor.get());
        return;
    }
    if (completeReturn) completeReturn (*editor);
    if (!post.candidateCompareActive())
    {
        std::cerr << "candidate start diagnostic: returning=" << post.candidateReturning()
            << " isolated=" << post.candidateMeasurementIsolated() << " finishing=" << post.liveCompareStatus().finishing
            << " admission=" << int (post.liveCompareAdmission (false)) << " blind=" << int (post.liveBlindStatus().stage)
            << " recording=" << post.isRecording()
            << " source=" << post.liveComparePreInstance() << '\n';
        if (const auto* view = candidateView (*editor))
            std::cerr << "candidate final feedback: " << view->feedback() << '\n';
    }
    require (post.candidateCompareActive(), "confirmed product button starts A/B");
    if (throughKey) keysWindow.clearContentComponent();
    post.editorBeingDeleted (editor.get()); editor.reset();
    require (post.candidateCompareActive(), "closing the editor keeps this explicit comparison");
}

template<class Require> void verifyCandidateSurfaces (Require require)
{
    for (const auto language : { i18n::Language::english, i18n::Language::japanese })
    {
        const i18n::ScopedLanguage scoped (language);
        const std::unique_ptr<observatory::View> viewHeap (new observatory::View(observatory::Role::post));
        auto& view = *viewHeap; view.setVisible (true);
        observatory::LiveCompareFooter footer;
        footer.entryEnabled = footer.blindAvailable = footer.active = footer.candidate = true;
        footer.matched = true; footer.preGainTenthsDb = -60;
        view.setLiveCompareFooter (footer);
        for (const auto size : observatory::sizePresets)
        {
            view.setSize (size.width, size.height);
            for (const auto gain : { -240, -60, 0, 60, 240 })
                for (const auto held : { -240, -60, 0 })
                    for (const bool matched : { false, true })
                    {
                        footer.preGainTenthsDb = gain; footer.postHeldTenthsDb = held; footer.matched = matched;
                        view.setLiveCompareFooter (footer);
                        const auto* a = candidateControl (view, "observatory-live-pre");
                        const auto* b = candidateControl (view, "observatory-live-post");
                        if (a && b && (!a->isVisible() || !b->isVisible() || a->getWidth() != b->getWidth()))
                            std::cerr << "A/B footer: " << size.width << "x" << size.height << " gain=" << gain
                                << " held=" << held << " matched=" << matched << " A=" << a->getWidth()
                                << "/" << a->isVisible() << " B=" << b->getWidth() << "/" << b->isVisible() << '\n';
                        require (a && b && a->isVisible() && b->isVisible() && a->getWidth() == b->getWidth(),
                                 "A and B stay visible and exactly equal in width at every size and gain boundary");
                        for (const auto* id : { "observatory-live-pre", "observatory-live-post", "observatory-live-end" })
                        {
                            auto* button = dynamic_cast<juce::Button*> (candidateControl (view, id));
                            require (button && button->isVisible(), "candidate controls use the common LIVE surface");
                            const auto font = labelFont (view.presentationContext(), typography::TextRole::action);
                            require (text_style::shownWidth (font, button->getButtonText()) + 6.0f <= button->getWidth(),
                                     "candidate text fits every visible size and gain boundary");
                            require (!button->getButtonText().contains ("PRE") && !button->getButtonText().contains ("POST"),
                                     "candidate controls name A and B");
                        }
                    }
            footer.preGainTenthsDb = -60; footer.postHeldTenthsDb = 0; footer.matched = true;
            view.setLiveCompareFooter (footer);
            require (candidateControl (view, "observatory-local-blind")->isVisible(), "A/B keeps BLIND in the footer at every size");
            const auto root = juce::SystemStats::getEnvironmentVariable ("KIRIN_HYPHA_CANDIDATE_PREVIEW", {});
            if (root.isNotEmpty())
            {
                const auto file = juce::File (root).getChildFile ("ab-" + juce::String (int (language)) + "-" + juce::String (size.width) + ".png");
                auto stream = file.createOutputStream();
                require (stream && stream->setPosition (0) && stream->truncate().wasOk()
                    && juce::PNGImageFormat().writeImageToStream (view.createComponentSnapshot (view.getLocalBounds()), *stream),
                    "candidate preview is rendered");
            }
        }
        footer.active = footer.candidate = false;
        view.setLiveCompareFooter (footer);
        const auto* blind = candidateControl (view, "observatory-local-blind");
        require (blind && blind->getTitle() == "PRE / POST Blind Compare",
                 "END restores the ordinary BLIND accessibility name");
        struct Choice { juce::String name, instanceId; bool hasName; juce::String hostName; int chainPosition = -1; };
        const std::array<Choice, 3> choices {{ { "Tone", "12345678-rest", true, {}, -1 },
            { "Tone", "87654321-rest", true, {}, -1 }, { {}, "abcdefgh-rest", false, {}, -1 } }};
        require (hypha::pair_labels::menuLabel (choices, choices[0]) == "Tone (#1) / ID 12345678"
            && hypha::pair_labels::menuLabel (choices, choices[1]) == "Tone (#2) / ID 87654321"
            && hypha::pair_labels::menuLabel (choices, choices[2]) == "Unnamed candidate / ID abcdefgh",
                 "name collisions retain a stable suffix, while a unique unnamed PRE stays explicit");
        // A user can literally name a track like the unnamed fallback. Both rendered
        // rows must remain distinguishable without changing the underlying track names.
        const std::array<Choice, 2> fallbackName {{ { "Unnamed candidate", "12345678a-id", true, {}, -1 },
            { {}, "12345678b-id", false, {}, -1 } }};
        require (hypha::pair_labels::menuLabel (fallbackName, fallbackName[0]) == "Unnamed candidate (#1) / ID 12345678a"
            && hypha::pair_labels::menuLabel (fallbackName, fallbackName[1]) == "Unnamed candidate (#2) / ID 12345678b",
                 "literal track and fallback with the same final text retain distinct stable identities");
        const std::array<Choice, 2> colliding {{ { "Tone", "12345678a-rest", true, {}, -1 },
            { "Tone", "12345678b-rest", true, {}, -1 } }};
        require (hypha::pair_labels::menuLabel (colliding, colliding[0]).endsWith ("ID 12345678a")
            && hypha::pair_labels::menuLabel (colliding, colliding[1]).endsWith ("ID 12345678b"),
                 "a short identical prefix extends until it differentiates real instances");
        juce::String fullDetails;
        require (hypha::pair_labels::menuLabel (colliding, colliding[0], false, &fullDetails) == "Tone (#1) / ID 12345678a"
                     && fullDetails == "Tone (#1) / ID " + colliding[0].instanceId,
                 "the normal row keeps its stable short ID while detail shows exactly one full ID");
        const std::array<Choice, 2> moved {{ colliding[1], colliding[0] }};
        require (hypha::pair_labels::menuLabel (moved, moved[1]) == "Tone (#2) / ID 12345678a",
                 "ordinal can move; the identity for the exact instance does not");
        const std::array<Choice, 2> described {{ { "Tone", "12345678-rest", true, "Stereo Out", 2 },
            { "Tone", "87654321-rest", true, "Stereo Out", 4 } }};
        require (hypha::pair_labels::menuLabel (described, described[0]) == "Stereo Out / FX 3 / Tone"
            && hypha::pair_labels::menuLabel (described, described[1]) == "Stereo Out / FX 5 / Tone",
                 "known host tracks and actual insert position precede the PRE display name");
        require (hypha::pair_labels::menuLabel (described, described[0], false, &fullDetails) == "Stereo Out / FX 3 / Tone"
                     && fullDetails == "Stereo Out / FX 3 / Tone / ID " + described[0].instanceId,
                 "the details hold one ID for a unique candidate without adding it to the normal row");
        auto partialTrack = described;
        partialTrack[0].chainPosition = -1;
        require (hypha::pair_labels::menuLabel (partialTrack, partialTrack[0]) == "Stereo Out / Tone / ID 12345678",
                 "a known track with an unknown slot still carries the exact short PRE identity");
        auto partialSlot = described;
        partialSlot[0].hostName.clear();
        require (hypha::pair_labels::menuLabel (partialSlot, partialSlot[0]) == "FX 3 / Tone / ID 12345678",
                 "a known slot with an unknown track still carries the exact short PRE identity");

        const std::array<Choice, 3> differentlyCased {{ { "Vocal", "tst00001-pre", true, {}, -1 },
            { "VOCAL", "tst00002-pre", true, {}, -1 }, { "Vocal", "tst00003-pre", true, "Bus", 0 } }};
        require (hypha::pair_labels::menuLabel (differentlyCased, differentlyCased[0]) == "Vocal (#1) / ID tst00001"
            && hypha::pair_labels::menuLabel (differentlyCased, differentlyCased[1]) == "VOCAL (#2) / ID tst00002"
            && hypha::pair_labels::menuLabel (differentlyCased, differentlyCased[2]) == "Bus / FX 1 / Vocal",
                 "case-only name differences are visually ambiguous but distinct locations are not");
        const std::array<Choice, 3> reloaded {{ differentlyCased[1], differentlyCased[2], differentlyCased[0] }};
        require (hypha::pair_labels::menuLabel (reloaded, reloaded[2]) == "Vocal (#2) / ID tst00001"
            && hypha::pair_labels::menuLabel (reloaded, reloaded[0]) == "VOCAL (#1) / ID tst00002"
            && reloaded[0].instanceId == differentlyCased[1].instanceId,
                 "reorder keeps the original spelling and same exact identities");
        auto blankVisible = choices[2];
        blankVisible.hostName = " \t ";
        blankVisible.name = " \t ";
        blankVisible.hasName = true;
        require (hypha::pair_labels::displayName (blankVisible).isEmpty()
                 && hypha::pair_labels::needsLocationGuide (blankVisible),
                 "blank host/name does not turn an unnamed candidate into a blank row");
        auto paddedDuplicate = described[0];
        paddedDuplicate.name = " Stereo Out ";
        paddedDuplicate.hostName = "Stereo Out";
        require (hypha::pair_labels::displayName (paddedDuplicate) == "Stereo Out / FX 3"
                 && paddedDuplicate.instanceId == described[0].instanceId,
                 "whitespace duplicate host label is not repeated and original identity is unchanged");
        const auto stoppedNext = i18n::tr (pair_labels::emptyMenuNextStep (true));
        const auto playbackNext = i18n::tr (pair_labels::emptyMenuNextStep (false));
        require (stoppedNext != playbackNext && stoppedNext.contains ("AUTO") && playbackNext.contains ("POST"),
                 "no-candidate menu does not prescribe stopped-signal setup for normal audio playback");
        for (const int count : { 1, 2, 5, 20 }) { std::vector<Choice> many; for (int i = 0; i < count; ++i) many.push_back({ "Tone", "exact-id-" + juce::String(i), true, {}, -1 }); juce::StringArray labels; for (const auto& item : many) labels.addIfNotAlreadyThere (pair_labels::menuLabel (many, item)); require (labels.size() == count, "each duplicate row has a unique identity"); }
        std::array<Choice, 8> eight;
        for (std::size_t i = 0; i < eight.size(); ++i)
            eight[i] = { "Tone", "test-id-" + juce::String (static_cast<int> (i)), true, {}, -1 };
        const std::array<Choice, 2> nameLooksLikeId {{ { "print 12345678 yesterday", "12345678a-rest", true, {}, -1 },
            { "other take", "12345678b-rest", true, {}, -1 } }};
        const auto recoveryIds = pair_labels::recoveryPairLabels (nameLooksLikeId,
            nameLooksLikeId[0].instanceId, nameLooksLikeId[1].instanceId);
        require (recoveryIds.first.endsWith (" / ID 12345678a") && recoveryIds.second.endsWith (" / ID 12345678b"),
                 "a track name is not a recovery identity field; colliding prefixes extend even for different names");
        const auto swapped = pair_labels::recoveryPairLabels (eight, eight[7].instanceId, eight[0].instanceId);
        require (swapped.first.contains ("Tone (#8)") && swapped.second.contains ("Tone (#1)"),
                 "the recovery carries two exact IDs even with eight identical labels");
        const auto lost = pair_labels::recoveryPairLabels (eight, "vanished-original", eight[5].instanceId);
        require (lost.first.isEmpty() && lost.second.contains ("Tone (#6)"),
                 "an unavailable PRE does not become another same-name PRE");
        auto whitespaceHost = described[0];
        whitespaceHost.hostName = "  ";
        require (hypha::pair_labels::needsLocationGuide (choices[0])
            && hypha::pair_labels::needsLocationGuide (choices[2])
            && hypha::pair_labels::needsLocationGuide (whitespaceHost)
            && ! hypha::pair_labels::needsLocationGuide (described[0]),
                 "a missing host location is explained without modifying identity or candidate order");
        {
            const auto location = [] (const Choice& c) {
                const auto* hint = pair_labels::locationDetail (c.hostName.trim().isNotEmpty(), c.chainPosition);
                return hint ? juce::String (hint) : juce::String {};
            };
            auto partial = described;
            require (location (partial[0]).isEmpty(), "a full row never gets a missing-location detail");
            partial[0].hostName = "  ";
            require (location (partial[0]) == "Track not shown: check the DAW" && location (partial[1]).isEmpty(),
                     "a missing track is explained for that row, not the other row");
            partial[0].chainPosition = -1;
            require (location (partial[0]) == "Track and insert not shown", "both missing facts remain distinct");
            partial[0] = described[0]; partial[0].chainPosition = -1;
            require (location (partial[0]) == "Insert not shown: check the DAW", "a known track has no missing-track notice");
            partial = described;
            partial[0].hostName.clear();
            require (juce::String (pair_labels::locationHint (partial)).contains ("track name"),
                     "known insert never requests an insert lookup");
            partial = described; partial[1].chainPosition = -1;
            require (juce::String (pair_labels::locationHint (partial)).contains ("insert position"),
                     "known track never requests a track lookup");
            partial[0].hostName.clear();
            require (juce::String (pair_labels::locationHint (partial)).contains ("track and insert")
                     && pair_labels::locationHint (described) == nullptr,
                     "mixed metadata gets one combined hint; no hint when every position is known");
        }
        live_compare::LiveBlindStatus progress;
        progress.candidate = true; progress.stage = live_compare::BlindStage::preparing;
        progress.matchSecondsRemaining = 5;
        require (live_blind_ui::screenFor (progress, true, 1.0f).instruction == "MATCH: 5 s remaining",
                 "BLIND shows the measured MATCH countdown");
        for (const auto stage : { live_compare::BlindStage::active, live_compare::BlindStage::approval })
            for (const float level : { 1.0f, 0.5f })
            {
                live_compare::LiveBlindStatus status;
                status.candidate = true; status.stage = stage; status.lowerPostDb = -6.0;
                const auto screen = live_blind_ui::screenFor (status, true, level);
                blind_ui::ScreenComponent surface ("candidate-localized");
                surface.setScreen (screen); surface.setSize (900, 600);
                auto* detail = dynamic_cast<juce::Label*> (candidateControl (surface, "candidate-localized-text-3"));
                require (detail != nullptr, "actual BLIND detail label exists");
                const auto shown = text_style::shownText (detail->getText());
                const auto expected = language == i18n::Language::english ? screen.detail
                    : juce::String::fromUTF8 (stage == live_compare::BlindStage::approval
                        ? u8"6.0 dB下げます。終了時に同じ量だけ上がり、A→Bの接続に戻ります"
                        : level == 1.0f ? u8"ENDで通常の音量とA→Bの接続に戻ります"
                        : u8"クリッピングを避けて6.0 dB下げました。ENDで音量とA→Bの接続が戻ります");
                require (shown == expected, "actual BLIND detail translates the complete level and chain explanation");
                require (stage != live_compare::BlindStage::active || level == 1.0f
                             || screen.detail == "Lowered 6.0 dB to avoid clipping; END restores it and the A to B chain",
                         "a lowered BLIND says why it is lower and what END gives back");
                auto* approve = candidateControl (surface, "candidate-localized-approve");
                require (approve && text_style::shownText (approve->getDescription()) == expected,
                         "the approval description uses the same complete translation");
            }
        for (const bool firstA : { false, true })
        {
            live_compare::LiveBlindStatus status;
            status.candidate = true; status.stage = live_compare::BlindStage::active;
            status.trial.firstPre = firstA; status.trial.played = 3;
            const auto anonymous = live_blind_ui::screenFor (status, true, 1.0f);
            require (anonymous.detail == "END restores normal level and the A to B chain"
                         && anonymous.endTitle == "End A/B and restore the chain",
                     "candidate BLIND explains the restored level and connection in one sentence");
            require (anonymous.sourceOne == "SOURCE 1" && anonymous.sourceTwo == "SOURCE 2",
                     "neither assignment leaks into anonymous source labels");
            status.trial.revealed = true;
            const auto revealed = live_blind_ui::screenFor (status, true, 1.0f);
            require (revealed.sourceOne == (firstA ? "1: A" : "1: B")
                && revealed.sourceTwo == (firstA ? "2: B" : "2: A"), "REVEAL names A and B");
        }
    }
}
}
