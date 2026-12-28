#include "HyphaPairLabels.h"
#include "AutomaticPairNotice.h"
#include "PluginEditor.h"
#include <cstring>

namespace
{
constexpr double firstRetrySeconds = 1.05; // The worker admits at most one demand per second.
constexpr double maximumRetrySeconds = 8.0;
constexpr double resultWatchdogSeconds = 2.0;
constexpr double exactCandidateRefreshSeconds = 8.0;
// Empty-result backoff is always positive. Zero records an exact badge that
// was ineligible, awaiting a change in the processor's own predicate.
constexpr double awaitingEligibility = 0.0;
}

void KirinHyphaEditor::refreshPairPreview (bool demand)
{
    const auto now = nowSecs();
    if (! demand && isShowing() && now - pairPreviewRefreshAt < 0.1) return;
    pairPreviewRefreshAt = now;
    const auto pairingStatus = isPost && isShowing() && nameField.isVisible()
        ? processorRef.pairStatus() : KIRIN_PAIR_STATUS_PAIRED;
    const auto available = pairingStatus == KIRIN_PAIR_STATUS_UNPAIRED;
    if (! available)
    {
        pairPreview.reset(); pairPreviewShown = {}; pairPreviewPainted = {}; pairPreviewPressed = {}; pairPreviewWasFocused = false;
        pairPreviewNextDemandAt = 0;
        pairPreviewRetrySeconds = firstRetrySeconds;
        pairPreviewObservedGeneration = 0;
        nameField.setSelectionPreview ({}, 0);
        if (isPost) nameField.setEnabledTooltip (pairingStatus == KIRIN_PAIR_STATUS_WAITING
            ? hypha::pair_labels::waitingForExact : hypha::pair_labels::choose);
        return;
    }
    const bool focused = getPeer() != nullptr && getPeer()->isFocused();
    demand = demand || (focused && ! pairPreviewWasFocused);
    pairPreviewWasFocused = focused;
    if (! pairPreview || ! processorRef.pairPreviewMatches (pairPreview.get()))
    {
        pairPreview = processorRef.createPairPreview();
        pairPreviewShown = {};
        pairPreviewPainted = {};
        pairPreviewPressed = {};
        pairPreviewNextDemandAt = 0;
        pairPreviewRetrySeconds = firstRetrySeconds;
        pairPreviewObservedGeneration = 0;
        nameField.setSelectionPreview ({}, 0);
        demand = true;
    }

    // Discovery is advisory and stays off the audio thread. An empty first scan is common while
    // a newly-created PRE is still publishing its identity, so retry with bounded backoff rather
    // than making the user reopen the selector. A known exact candidate is checked occasionally;
    // the final pairing command always rechecks identity and ownership.
    const bool manualPress = pairPreviewPressed.has_single != 0;
    const bool recovered = pairPreview && ! manualPress && pairPreviewRetrySeconds <= awaitingEligibility
        && processorRef.automaticPairNeedsService();
    // Starting a request invalidates the previous generation. Consume any unread
    // result first, except on a manual press which requires a new observation.
    KirinPairPreviewValue value {};
    const bool unread = pairPreview && ! manualPress && kirin_hypha_pair_preview_poll (pairPreview.get(), &value)
        && value.generation != pairPreviewObservedGeneration;
    if (pairPreview && ! unread && (demand || recovered || (pairPreviewNextDemandAt > 0 && now >= pairPreviewNextDemandAt)))
    {
        if (pairPreviewRetrySeconds <= awaitingEligibility) pairPreviewRetrySeconds = firstRetrySeconds;
        pairPreviewNextDemandAt = now + (hypha::pair_preview::request (pairPreview)
            ? resultWatchdogSeconds : firstRetrySeconds);
    }

    if (pairPreviewPressed.has_single && now - pairPreviewPressedAt >= 5.0)
    {
        processorRef.noteFailedManualPair (juce::String::fromUTF8 (pairPreviewPressed.candidate.instance_id));
        pairPreviewPressed = {};
        showRefusal (hypha::pair_labels::choiceNotConfirmed (false));
        showCandidateMenu();
        return;
    }

    if (unread || (manualPress && pairPreview && kirin_hypha_pair_preview_poll (pairPreview.get(), &value)))
    {
        if (pairPreviewPressed.has_single && value.generation != pairPreviewPressed.generation)
        {
            const auto pressed = pairPreviewPressed;
            pairPreviewPressed = {};
            if (value.complete && value.has_single
                && std::strcmp (value.candidate.instance_id, pressed.candidate.instance_id) == 0)
            {
                juce::Array<KirinHyphaProcessorBase::PreCandidate> chosen;
                chosen.add ({ juce::String::fromUTF8 (value.candidate.instance_id),
                              juce::String::fromUTF8 (value.candidate.name), value.candidate.has_name != 0 });
                handleCandidateMenu (100, chosen);
            }
            else
            {
                // The pressed PRE vanished or changed: stay unpaired so another PRE is never paired
                // automatically after the user's explicit choice (coordinator audit 12-13 P1).
                processorRef.noteFailedManualPair (juce::String::fromUTF8 (pressed.candidate.instance_id));
                const bool different = value.complete && value.has_single
                    && std::strcmp (value.candidate.instance_id, pressed.candidate.instance_id) != 0;
                showRefusal (hypha::pair_labels::choiceNotConfirmed (different));
                showCandidateMenu();
            }
            return;
        }
        if (pairPreviewPressed.has_single) return;
        if (value.generation != pairPreviewObservedGeneration)
        {
            if (nameField.paintedSelectionGeneration() == pairPreviewShown.generation)
                pairPreviewPainted = pairPreviewShown;
            pairPreviewObservedGeneration = value.generation;
            if (pairPreviewRetrySeconds <= awaitingEligibility) pairPreviewRetrySeconds = firstRetrySeconds;
            if (value.complete && value.has_single)
            {
                const auto id = juce::String::fromUTF8 (value.candidate.instance_id);
                const auto name = juce::String::fromUTF8 (value.candidate.name);
                bool manualTrackChoice = false;
                const auto pairing = processorRef.tryAutomaticPair (pairPreview.get(), value, &manualTrackChoice);
                if (pairing == KIRIN_PAIR_CANDIDATE_SELECTED)
                {
                    pairPreview.reset();
                    pairPreviewShown = {};
                    comparisonActionAwaitingResult = true;
                    comparisonActionAfterGeneration = comparisonObservedGeneration;
                   #if ! KIRIN_HYPHA_PRE_DISPLAY
                    spectrumView.clearSnapshot();
                    perceptualView.clearSnapshot();
                    absoluteView.clearSnapshot();
                   #endif
                    nameField.setModelName (processorRef.pairDisplayName());
                    if (! refusalOnStatus()) // the name field already says it; the refusal stays its six seconds
                    {
                        showToast (name.isNotEmpty() ? "Paired with PRE  " + name : juce::String ("Paired with PRE"));
                        automaticPairNotice = true;
                        automaticPairNoticeId = id;
                    }
                    updateFeedback (nowSecs(), false, {});
                    return;
                }
                if (pairing == KIRIN_PAIR_CANDIDATE_CONTENDED)
                {
                    // Ownership evidence invalidates the automatic receipt, not the manual menu.
                    pairPreviewShown = {};
                    nameField.setSelectionPreview ({}, 0);
                    pairPreviewRetrySeconds = firstRetrySeconds;
                    pairPreviewNextDemandAt = now + firstRetrySeconds;
                    nameField.setEnabledTooltip (hypha::pair_labels::choose);
                    return;
                }
                // A PRE that REAPER shows on another track is never paired automatically, but it is still
                // offered as "+ name": one click is the user's own choice and the final pairing command
                // rechecks identity and ownership (12-13: 1.1.59 paired this layout; the badge must not
                // leave only NO PRE). The track scan is repeated slowly.
                // A temporary veto must not cost eight seconds once eligibility
                // returns. Keep the slow manual refresh while vetoed and require
                // a fresh scan, never retry selection with the displayed receipt.
                const bool waiting = ! manualTrackChoice && ! processorRef.automaticPairNeedsService();
                const auto refreshAfter = manualTrackChoice || waiting
                    ? exactCandidateRefreshSeconds : firstRetrySeconds;
                const auto text = hypha::pair_labels::candidateLabel (name, id);
                if (nameField.setSelectionPreview (text, value.generation))
                {
                    pairPreviewShown = value;
                    pairPreviewRetrySeconds = waiting ? awaitingEligibility : firstRetrySeconds;
                    pairPreviewNextDemandAt = now + refreshAfter;
                    nameField.setEnabledTooltip ((manualTrackChoice ? juce::String (hypha::pair_labels::checkTrack) + "\n"
                        : juce::String()) + hypha::pair_labels::candidateTooltip (name, id));
                    return;
                }
                // The name does not fit this size; still say that a PRE can be connected. The short
                // label names no PRE, so it is never a painted receipt and a click opens the menu.
                if (nameField.setSelectionPreview (hypha::pair_labels::candidateShort, 0))
                {
                    pairPreviewShown = {};
                    pairPreviewRetrySeconds = waiting ? awaitingEligibility : firstRetrySeconds;
                    pairPreviewNextDemandAt = now + refreshAfter;
                    // Hover names the exact PRE; the click opens PRE connection, never a blind pair.
                    nameField.setEnabledTooltip ((manualTrackChoice ? juce::String (hypha::pair_labels::checkTrack) + "\n"
                        : juce::String()) + hypha::pair_labels::shortTooltip (name, id));
                    return;
                }
            }

            pairPreviewShown = {};
            nameField.setSelectionPreview ({}, 0);
            pairPreviewNextDemandAt = now + pairPreviewRetrySeconds;
            pairPreviewRetrySeconds = juce::jmin (
                maximumRetrySeconds, pairPreviewRetrySeconds * 2.0);
        }
    }

    // Keep a displayed exact receipt while its non-blocking refresh is pending. A click still
    // goes through the authoritative pairing command, which fails closed if the PRE disappeared.
    // The short "+ PRE" keeps its name tooltip until the candidate display itself is cleared.
    if (! pairPreviewShown.has_single && ! nameField.showsSelectionPreview (hypha::pair_labels::candidateShort))
        nameField.setEnabledTooltip (hypha::pair_labels::choose);
}

void KirinHyphaEditor::selectPairPreview()
{
    const auto painted = nameField.paintedSelectionGeneration();
    const auto shown = painted == pairPreviewShown.generation ? pairPreviewShown : pairPreviewPainted;
    if (! shown.has_single || nameField.paintedSelectionGeneration() != shown.generation)
    {
        if (painted != 0) showRefusal (hypha::pair_labels::changed);
        showCandidateMenu();
        return;
    }
    processorRef.inhibitAutomaticPair(); // an explicit press never falls back to another PRE (12-13 audits)
    pairPreviewPressed = shown;
    pairPreviewPressedAt = nowSecs();
    pairPreviewNextDemandAt = 0;
    refreshPairPreview (true);
}

void KirinHyphaEditor::unpairAutomaticNotice()
{
    hypha::automatic_pair::unpairNotice (
        [this] { return ! (processorRef.isPlaying() && processorRef.heartbeatLive())
            && processorRef.pairedPreInstanceId() == automaticPairNoticeId; },
        [this] { handleCandidateMenu (11, {}); },
        [this] { return processorRef.pairStatus() == KIRIN_PAIR_STATUS_UNPAIRED; },
        [this] { showToast ("Unpaired"); });
}
