#include <memory>
#include "LiveCompareFooterContractTest.h"
#include "LiveCompareActionNoticeContractTest.h"
#include "FooterNoticeContractChecks.h"
#include "../src/HyphaLanguage.h"
#include "../src/HyphaObservatoryView.h"
#include "../src/HyphaTextStyle.h"
#include "../src/HyphaLiveCompareRecoveryText.h"
#include "../src/HyphaNamedMatchToastScope.h"
#include <cstdlib>
#include <iostream>
#include <vector>
// The live PRE / POST compare in the Observatory footer (INV-LC4, plan section 9): the entry beside
// Blind at the large POST sizes, a running session's POST and END at every size, a PRE control that
// retains PRE and its MATCH gain in text, and slots that a boundary never moves.
namespace hypha::tests
{
namespace
{
void require (bool condition, const char* what)
{
    if (condition)
        return;
    std::cerr << "Live compare footer contract failed: " << what << '\n';
    std::exit (EXIT_FAILURE);
}
juce::Button* control (observatory::View& view, const char* id)
{
    auto* button = dynamic_cast<juce::Button*> (view.findChildWithID (id));
    require (button != nullptr && button->onClick != nullptr, id);
    return button;
}

bool readable (observatory::View& view, const juce::Button& button)
{
    const auto font = labelFont (view.presentationContext(), typography::TextRole::action);
    return text_style::shownWidth (font, button.getButtonText()) + 6.0f <= static_cast<float> (button.getWidth());
}
#include "ReferenceLiveBlindFooterTest.h"
#include "NamedComparisonEvidenceFixture.h"
std::vector<juce::Rectangle<int>> boundsOf (const std::vector<juce::Component*>& controls)
{
    std::vector<juce::Rectangle<int>> bounds;
    for (const auto* component : controls)
        bounds.push_back (component->isVisible() ? component->getBounds() : juce::Rectangle<int>());
    return bounds;
}

void recoveryPreview (observatory::View& view, const juce::String& name)
{
    const auto dir = juce::SystemStats::getEnvironmentVariable ("KIRIN_HYPHA_COMPOSITE_PREVIEW_DIR", {});
    if (dir.isEmpty()) return;
    auto stream = juce::File (dir).getChildFile (name + ".png").createOutputStream();
    require (stream != nullptr && stream->setPosition (0) && stream->truncate().wasOk()
        && juce::PNGImageFormat().writeImageToStream (
        view.createComponentSnapshot (view.getLocalBounds()), *stream), "recovery preview renders");
}
}
void verifyLiveCompareFooterContract()
{
    verifyLiveCompareActionNotices();
    require (footer_notice::guideAndChainNotices(), "Guide and chain-on keep bounded notices and chain preference at every size/language");
    const std::unique_ptr<observatory::View> postHeap (new observatory::View(observatory::Role::post));
    auto& post = *postHeap; post.setVisible (true);
    verifyNamedComparisonEvidence (post);
    const std::unique_ptr<observatory::View> preHeap (new observatory::View(observatory::Role::pre));
    auto& pre = *preHeap;
    for (auto language : { i18n::Language::english, i18n::Language::japanese })
    {
        const i18n::ScopedLanguage scoped (language);
        for (auto preset : observatory::sizePresets)
        {
            post.setSize (preset.width, preset.height);
            live_compare::Status renewed;
            renewed.active = renewed.matchHeld = renewed.preSelected = renewed.preWaiting = true;
            renewed.timingReentryPending = true;
            renewed.observation = live_compare::RecoveryReason::loopUnproven;
            const auto renewing = live_compare_ui::namedPresentation (renewed);
            require (renewing.action == live_compare_ui::RecoveryAction::none && *renewing.instruction == 0,
                     "short timing renewal is quiet and needs no action");
            const auto readableRecovery = [&] (const char* instruction)
            {
                post.setFeedback (instruction);
                if (*instruction == 0) return;
                require (footer_notice::retainedInFooter (post, instruction),
                         "fresh-proof and retained-MATCH notices keep full details and bounded footer paint");
            };
            readableRecovery (renewing.instruction);
            recoveryPreview (post, "named-renew-" + juce::String (static_cast<int> (language))
                + "-" + juce::String (preset.width));
            renewed.timingReentryPending = false;
            renewed.preSelected = renewed.preWaiting = false;
            renewed.observation = live_compare::RecoveryReason::none;
            const auto retained = live_compare_ui::namedPresentation (renewed);
            require (retained.action == live_compare_ui::RecoveryAction::none && *retained.instruction == 0,
                     "retained MATCH does not demand reselection or remeasurement");
            readableRecovery (retained.instruction);
            for (auto reason : { live_compare::RecoveryReason::callbackGap, live_compare::RecoveryReason::clockMissing,
                                 live_compare::RecoveryReason::offline, live_compare::RecoveryReason::bypassed })
            {
                renewed.interrupted = false; renewed.preSelected = renewed.preWaiting = true;
                renewed.prolongedWait = true; renewed.observation = reason;
                const auto waiting = live_compare_ui::namedPresentation (renewed);
                require (waiting.action != live_compare_ui::RecoveryAction::checkPre
                            && *waiting.instruction != 0 && ! juce::String (waiting.instruction).contains ("END"),
                         "transient loss keeps the selected PRE without ending the comparison");
                readableRecovery (waiting.instruction);
            }
            for (auto reason : { live_compare::RecoveryReason::foreignRing, live_compare::RecoveryReason::formatChanged })
            {
                renewed.reason = reason; renewed.interrupted = true;
                renewed.observation = live_compare::RecoveryReason::loopUnproven;
                const auto interrupted = live_compare_ui::namedPresentation (renewed);
                require (interrupted.reason == reason && interrupted.action == live_compare_ui::RecoveryAction::checkPre,
                         "retained actual interruption outranks generic LOOP-unproven and keeps its recovery action");
                readableRecovery (interrupted.instruction);
            }
            for (int code = 0; code <= static_cast<int> (live_compare::RecoveryReason::loopClockUnavailable); ++code)
                for (int phase = 0; phase < 4; ++phase)
                {
                    live_compare::Status recovery;
                    recovery.reason = static_cast<live_compare::RecoveryReason> (code);
                    recovery.observation = recovery.reason;
                    recovery.active = phase < 2;
                    recovery.prolongedWait = true; // exhaustive long-loss text, short losses checked above
                    if (phase == 3) recovery.postTarget = recovery.postActual = 0.5f;
                    recovery.preSelected = recovery.preWaiting = phase == 0;
                    recovery.matched = recovery.reason == live_compare::RecoveryReason::loopWaiting;
                    recovery.interrupted = phase == 1;
                    recovery.contentHeld = recovery.reason == live_compare::RecoveryReason::contentChanged;
                    recovery.compensationOff = recovery.reason == live_compare::RecoveryReason::compensationOff;
                    const auto* notice = live_compare_ui::namedRecovery (recovery);
                    if (recovery.active && ! recovery.interrupted && (recovery.observation == live_compare::RecoveryReason::loopTooShort
                        || recovery.observation == live_compare::RecoveryReason::loopClockUnavailable))
                        require (live_compare_ui::namedPresentation (recovery).action
                            == (recovery.observation == live_compare::RecoveryReason::loopClockUnavailable
                                ? live_compare_ui::RecoveryAction::loopOff : live_compare_ui::RecoveryAction::none)
                            && juce::String (notice).contains ("POST"),
                            "a structural loop failure gives the applicable remedy");
                    if (recovery.active && ! recovery.interrupted && ! recovery.contentHeld
                        && ! recovery.compensationOff && recovery.observation == live_compare::RecoveryReason::loopUnproven)
                        require (live_compare_ui::namedPresentation (recovery).action
                            == live_compare_ui::RecoveryAction::automatic && juce::String (notice).contains ("POST"),
                            "unconfirmed PRE timing gives its waiting reason without claiming structural unavailability");
                    observatory::LiveCompareFooter footer;
                    footer.active = recovery.active;
                    footer.preSelected = recovery.preSelected;
                    footer.preWaiting = recovery.preWaiting;
                    footer.matched = recovery.matched;
                    footer.entryEnabled = true;
                    footer.postHeldTenthsDb = phase == 3 ? -60 : 0;
                    post.setLiveCompareFooter (footer);
                    post.setFeedback (notice);
                    if (phase == 0 && (recovery.reason == live_compare::RecoveryReason::loopWaiting
                        || recovery.reason == live_compare::RecoveryReason::loopUnproven
                        || recovery.reason == live_compare::RecoveryReason::loopClockUnavailable))
                        recoveryPreview (post, "loop-" + juce::String (code) + "-"
                            + juce::String (static_cast<int> (language)) + "-" + juce::String (preset.width));
                    if (juce::String (notice).contains ("RETURN"))
                        require (post.findChildWithID ("observatory-live-return")->isVisible(), "recovery RETURN exists");
                    if (! recovery.active)
                        require (! juce::String (notice).contains ("END"), "inactive recovery never points to missing END");
                    require (footer_notice::retainedInFooter (post, notice),
                             "recovery retains accessible details and fixed bounded footer paint");
                }
        }
    }
    post.setFeedback ({});
    post.setLiveCompareFooter ({});
    auto* entry = control (post, "observatory-live-compare");
    auto* preEntry = control (pre, "observatory-live-compare");
    auto* preButton = control (post, "observatory-live-pre");
    auto* postButton = control (post, "observatory-live-post");
    auto* match = control (post, "observatory-live-match");
    auto* end = control (post, "observatory-live-end");
    auto* blind = control (post, "observatory-local-blind");
    auto* menu = &post.operationsMenuAnchor();
    verifyReferenceLiveBlindFooter (post, *blind);
    observatory::LiveCompareFooter state;
    for (const auto preset : observatory::sizePresets)
    {
        post.setSize (preset.width, preset.height);
        require (! entry->isVisible(), "no entry until the processor offers the live compare");
    }
    state.entryEnabled = true;
    post.setLiveCompareFooter (state);
    pre.setLiveCompareFooter (state);
    post.setLocalBlindEntryEnabled (true);
    for (const auto preset : observatory::sizePresets)
    {
        post.setSize (preset.width, preset.height);
        pre.setSize (preset.width, preset.height);
        require (entry->isVisible() == (preset.width >= 600), "the entry sits beside Blind at the large sizes");
        require (! preEntry->isVisible(), "PRE never offers the live compare");
        require (! preButton->isVisible() && ! postButton->isVisible() && ! end->isVisible(),
                 "no session controls before a session");
        if (entry->isVisible())
            require (readable (post, *entry) && blind->isVisible()
                         && ! entry->getBounds().intersects (blind->getBounds())
                         && ! entry->getBounds().intersects (menu->getBounds()),
                     "the entry reads whole and overlaps neither Blind nor MENU");
    }

    int started = 0, ended = 0, matched = 0, selectedPre = 0, selectedPost = 0;
    post.onLiveCompareStart = [&] { ++started; };
    post.onLiveCompareEnd = [&] { ++ended; };
    post.onLiveCompareMatch = [&] { ++matched; };
    post.onLiveCompareSelect = [&] (bool choosePre) { ++(choosePre ? selectedPre : selectedPost); };
    post.setSize (900, 600);
    entry->onClick();
    require (started == 1, "the entry asks the editor to start a session");

    state.active = true;
    post.setLiveCompareFooter (state);
    const std::vector<juce::Component*> rail { preButton, postButton, match, end, menu };
    for (const auto preset : observatory::sizePresets)
    {
        post.setSize (preset.width, preset.height);
        require (postButton->isVisible() && end->isVisible(), "POST and END stay at every size");
        require (! entry->isVisible() && ! blind->isVisible(), "a session replaces the comparison entries");
        if (preset.width >= 600)
            require (preButton->isVisible() && match->isVisible() && menu->isVisible(),
                     "the large rail keeps PRE, MATCH and MENU");
        std::cout << "Live compare footer " << preset.label << ":";
        for (auto* component : rail)
            if (component->isVisible())
                std::cout << ' ' << component->getComponentID();
        std::cout << '\n';
        for (std::size_t i = 0; i < rail.size(); ++i)
        {
            if (! rail[i]->isVisible())
                continue;
            require (post.getLocalBounds().contains (rail[i]->getBounds()), "each control lies in the editor");
            if (auto* button = dynamic_cast<juce::Button*> (rail[i]); button != nullptr && rail[i] != menu)
                require (readable (post, *button), "each control reads whole");
            for (std::size_t j = i + 1; j < rail.size(); ++j)
                require (! rail[j]->isVisible() || ! rail[i]->getBounds().intersects (rail[j]->getBounds()),
                         "controls never overlap");
        }
        require (postButton->getToggleState() && ! preButton->getToggleState(), "POST is the selected source");

        const auto before = boundsOf (rail);
        state.preSelected = true;
        state.preWaiting = true;
        post.setLiveCompareFooter (state);
        require (boundsOf (rail) == before, "WAIT never moves a control");
        require (! preButton->isVisible() || !preButton->getButtonText().contains ("WAIT"),
                 "PRE choice stays visible during quiet recovery");
        require (preButton->getToggleState() && ! postButton->getToggleState(), "PRE is the selected source");
        state.preWaiting = false;
        post.setLiveCompareFooter (state);
        require (boundsOf (rail) == before, "the proof returning never moves a control");
        require (! preButton->isVisible() || preButton->getButtonText() == "PRE", "PRE reads PRE once proven");
        state.preSelected = false;
        post.setLiveCompareFooter (state);
    }

    post.setSize (900, 600);
    state.matched = true;
    state.preGainTenthsDb = 32;
    post.setLiveCompareFooter (state);
    require (preButton->getButtonText() == "PRE +3.2 dB" && match->getToggleState(),
             "the PRE control names its MATCH gain and MATCH shows it is applied");
    state.preGainTenthsDb = 0;
    post.setLiveCompareFooter (state);
    require (preButton->getButtonText() == "PRE 0.0 dB", "a unity MATCH has no sign");
    state.preGainTenthsDb = -60;
    post.setLiveCompareFooter (state);
    require (preButton->getButtonText() == juce::String::fromUTF8 (u8"PRE −6.0 dB"), "a cut keeps its sign");
    state.preGainTenthsDb = -125;
    post.setLiveCompareFooter (state);
    require (preButton->getButtonText() == juce::String::fromUTF8 (u8"PRE −12.5 dB") && readable (post, *preButton),
             "a two-digit gain still reads whole");

    preButton->onClick();
    postButton->onClick();
    match->onClick();
    end->onClick();
    require (selectedPre == 1 && selectedPost == 1 && matched == 1 && ended == 1,
             "PRE, POST, MATCH and END reach the editor");

    // A MATCH that stopped at the true-peak ceiling says so in text, and its slot does not move.
    for (const auto preset : { observatory::sizePresets[3], observatory::sizePresets[4] })
    {
        post.setSize (preset.width, preset.height);
        state.preGainTenthsDb = 125;
        state.matchLimited = false;
        post.setLiveCompareFooter (state);
        const auto matchedBounds = boundsOf (rail);
        state.matchLimited = true;
        post.setLiveCompareFooter (state);
        require (match->getButtonText() == "TP LIMIT" && readable (post, *match) && readable (post, *preButton),
                 "TP LIMIT and the longest gain read whole");
        require (boundsOf (rail) == matchedBounds, "TP LIMIT never moves a control");
        require (preButton->isVisible() && menu->isVisible(), "the longest texts keep PRE, MATCH and MENU");
    }
    state.matchLimited = false;

    for (auto language : { i18n::Language::english, i18n::Language::japanese })
    {
        const i18n::ScopedLanguage scoped (language);
        for (const auto preset : observatory::sizePresets)
        {
            post.setSize (preset.width, preset.height);
            state.matchHeld = true;
            post.setLiveCompareFooter (state);
            require (! match->isVisible() || (readable (post, *match)
                && match->getButtonText() == "MATCH"), "retained MATCH keeps its usual label in both languages");
            live_compare::Status heldMatch;
            heldMatch.active = heldMatch.matchHeld = true;
            const auto* notice = live_compare_ui::namedRecovery (heldMatch);
            post.setFeedback (notice);
            recoveryPreview (post, "held-" + juce::String (static_cast<int> (language))
                + "-" + juce::String (preset.width));
            require (*notice == 0, "short MATCH renewal has no held/waiting notice");
        }
    }
    state.matchHeld = false;
    post.setFeedback ({});

    // INV-LC16: while PRE follows POST the MATCH slot reads AUTO, in the same place.
    for (const auto preset : { observatory::sizePresets[3], observatory::sizePresets[4] })
    {
        post.setSize (preset.width, preset.height);
        post.setLiveCompareFooter (state);
        const auto matchedBounds = boundsOf (rail);
        state.following = true;
        post.setLiveCompareFooter (state);
        require (match->getButtonText() == "AUTO" && match->getToggleState() && readable (post, *match),
                 "AUTO reads on the MATCH slot");
        require (boundsOf (rail) == matchedBounds, "AUTO never moves a control");
        state.following = false;
        post.setLiveCompareFooter (state);
        require (match->getButtonText() == "MATCH", "stopping AUTO reads MATCH again");
    }

    // Long notices stay in the established footer beside the widest safety rail; complete
    // instructions remain accessible through the existing tooltip and details action.
    post.setSize (900, 600);
    const auto plain = state;
    state.preGainTenthsDb = -125;
    state.postHeldTenthsDb = -100;
    state.following = true;
    post.setLiveCompareFooter (state);
    for (const auto language : { i18n::Language::english, i18n::Language::japanese })
    {
        const i18n::ScopedLanguage scoped (language);
        for (const char* notice : { "Closing returns to POST", "LISTEN not started. Press LISTEN again",
                                    "Choose the PRE first", "Mono / stereo only", "Use mono or stereo. Retry when ready.", "Check POST setup and retry", "PRE not running; choose again",
                                    "PRE is multi-mono: insert it as stereo",
                                    "Select PRE again", "LISTEN ended; POST plays", "MATCH: PRE -12.50 dB",
                                    "MATCH waits for PRE", "MATCH needs 3 s of play", "MATCH failed; try again",
                                    "MATCH needs more signal", "MATCH over 24 dB. Check levels", "MATCH: POST -24.00 dB",
                                    "POST back to normal", "Press RETURN first", "PRE over TP ceiling",
                                    "PRE 170.67 ms early", "PRE 170.67 ms late", "PRE 170.67 ms aligned", "PRE held: latency changed",
                                    "B plays from REF: press A there to listen",
                                    "C plays from REF: press A there to listen",
                                    "V plays from REF: press A there to listen", "AUTO on: within 0.5 dB", "AUTO off",
                                    "AUTO at TP ceiling: PRE 12.3 dB quieter", "AUTO 6 dB from MATCH: PRE 12.3 dB quieter",
                                    "Delay compensation is off in Pro Tools" })
        {
            post.setFeedback (notice);
            require (footer_notice::retainedInFooter (post, notice), "live notice preserves bounded paint and full details");
        }
    }
    state = plain;
    post.setLiveCompareFooter (state);

    // A settled MATCH exposes the primary BLIND. 1.1.52 shows no PIN 4 S (Exact 4 S) entry anywhere.
    state.blindAvailable = true;
    post.setLiveCompareFooter (state);
    for (const auto preset : observatory::sizePresets)
    {
        post.setSize (preset.width, preset.height);
        require (post.findChildWithID ("observatory-live-pin") == nullptr, "the footer has no PIN 4 S control");
        for (auto* child : post.getChildren())
            if (auto* button = dynamic_cast<juce::Button*> (child))
                require (! button->getButtonText().contains ("PIN 4") && ! button->getTitle().contains ("PIN 4"),
                         "no footer control offers PIN 4 S");
        require (menu->isVisible(), "small layouts never lose the menu");
        if (blind->isVisible())
            require (blind->isEnabled() && readable (post, *blind), "matched Blind is reachable and readable");
        if (preset.width >= 450) require (blind->isVisible(), "a settled MATCH shows BLIND beside the status");
    }
    state.blindAvailable = false;
    post.setLiveCompareFooter (state);
    require (! blind->isVisible(), "an unsettled or limited MATCH never exposes direct BLIND");
    // An approved POST attenuation is named on POST during a session; after window close it is held, and
    // RETURN names how much POST rises, at every size, while Blind waits for it (INV-LC14).
    auto* returnButton = control (post, "observatory-live-return");
    int returned = 0;
    post.onLiveCompareReturn = [&] { ++returned; };
    post.setSize (900, 600);
    state.matchLimited = false;
    state.postHeldTenthsDb = -70;
    post.setLiveCompareFooter (state);
    require (postButton->getButtonText() == juce::String::fromUTF8 (u8"POST −7.0 dB") && readable (post, *postButton) && ! returnButton->isVisible(),
             "a session names the approved POST attenuation");
    const auto held = state;
    for (const auto preset : observatory::sizePresets)
    {
        post.setSize (preset.width, preset.height);
        require (end->isVisible() && end->getButtonText() == "END +7.0 dB" && readable (post, *end),
                 "END announces the rise visibly at every size, never only in a tooltip");
        require (menu->isVisible() && ! menu->getBounds().intersects (end->getBounds()), "MENU remains reachable");
    }
    state = {};
    state.entryEnabled = true;
    state.postHeldTenthsDb = -70; state.blindAvailable = true;  // BLIND returns POST first (INV-LC14)
    post.setLiveCompareFooter (state);
    for (const auto preset : observatory::sizePresets)
    {
        post.setSize (preset.width, preset.height);
        require (returnButton->isVisible() && readable (post, *returnButton)
                     && returnButton->getButtonText() == "RETURN +7.0 dB"
                     && post.getLocalBounds().contains (returnButton->getBounds()),
                 "RETURN stays reachable and reads whole at every size");
        require (! postButton->isVisible() && (! blind->isVisible() || ! blind->getBounds().intersects (returnButton->getBounds())), "BLIND beside RETURN; no session controls");
        if (preset.width >= 600)
            require (returnButton->getButtonText() == "RETURN +7.0 dB" && entry->isVisible() && blind->isVisible()
                         && ! returnButton->getBounds().intersects (entry->getBounds()), "the large rail names the rise and keeps LISTEN");
    }
    post.setRecordActive (true); require (! blind->isEnabled(), "Record holds BLIND while POST is lowered"); post.setRecordActive (false);
    returnButton->onClick();
    require (returned == 1, "RETURN reaches the editor");
    for (auto language : { i18n::Language::english, i18n::Language::japanese })
    {
        const i18n::ScopedLanguage scoped (language);
        for (const auto preset : observatory::sizePresets)
            for (const int rise : { 0, 70, 240 })
            {
                state = {};
                state.finishing = true;
                state.postHeldTenthsDb = -rise;
                post.setSize (preset.width, preset.height);
                post.setLiveCompareFooter (state);
                live_compare::Status pending;
                pending.finishing = true;
                const auto* notice = live_compare_ui::namedRecovery (pending);
                post.setFeedback (notice);
                require (returnButton->isVisible() && ! returnButton->isEnabled() && readable (post, *returnButton),
                         "ended session has a readable non-action audio-return indicator");
                require (static_cast<observatory::Button*> (returnButton)->isStatusOnly(),
                         "pending rise is status text, not an unavailable action");
                const auto statusImage = returnButton->createComponentSnapshot (returnButton->getLocalBounds());
                int bright = 0;
                for (int y = 0; y < statusImage.getHeight(); ++y)
                    for (int x = 0; x < statusImage.getWidth(); ++x)
                        if (statusImage.getPixelAt (x, y).getPerceivedBrightness() > 0.6f) ++bright;
                require (bright > 10, "pending rise remains visibly legible without hover");
                require (! preButton->isVisible() && ! postButton->isVisible() && ! match->isVisible()
                    && ! end->isVisible() && ! blind->isVisible(), "no trial controls after END acceptance");
                require (menu->isVisible() && ! menu->getBounds().intersects (returnButton->getBounds()),
                         "MENU is reachable while stopped END waits for audio");
                require (footer_notice::retainedInFooter (post, notice),
                         "pending return notice preserves bounded paint and full accessible recovery");
                recoveryPreview (post, "ended-return-" + juce::String (static_cast<int> (language))
                    + "-" + juce::String (rise) + "-" + juce::String (preset.width));
            }
    }
    post.setFeedback ({});
    state = {};
    state.postHeldTenthsDb = 0;
    post.setLiveCompareFooter (state);
    require (! returnButton->isVisible(), "without a held attenuation there is no RETURN");
    for (auto language : { i18n::Language::english, i18n::Language::japanese })
    {
        i18n::ScopedLanguage scoped (language);
        for (const auto preset : observatory::sizePresets)
            for (const bool active : { false, true })
            {
                auto safety = held;
                safety.active = active;
                safety.postHeldTenthsDb = -240;
                post.setSize (preset.width, preset.height);
                post.setLiveCompareFooter (safety);
                auto* action = active ? end : returnButton;
                require (action->isVisible() && readable (post, *action)
                    && action->getTitle().contains ("+24.0 dB"), "maximum rise is visible and accessible in both languages");
                recoveryPreview (post, "live-return-" + juce::String (static_cast<int> (language))
                    + "-" + juce::String (active ? 1 : 0) + "-" + juce::String (preset.width));
            }
    }
    post.setSize (900, 600);
    state = held;
    state.postHeldTenthsDb = 0;
    post.setLiveCompareFooter (state);
    require (post.setManualHybridVuVisible (true), "Hybrid VU opens");
    require (! preButton->isVisible() && ! postButton->isVisible() && ! end->isVisible(),
             "the Hybrid VU page shows no footer controls");
    post.setManualHybridVuVisible (false);
    require (postButton->isVisible() && end->isVisible(), "leaving the Hybrid VU brings the session back");
    state = {};
    state.entryEnabled = true;
    post.setLiveCompareFooter (state);
    require (entry->isVisible() && ! postButton->isVisible() && ! end->isVisible(),
             "ending the session restores the entry");
    std::cout << "Live compare footer contract: PASS\n";
}
}
