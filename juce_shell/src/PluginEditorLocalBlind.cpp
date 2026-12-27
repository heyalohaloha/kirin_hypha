#include "PluginEditor.h"
#include "HyphaLocalBlindAdmissionText.h"

#if ! KIRIN_HYPHA_PRE_DISPLAY

namespace
{
using Phase = hypha::local_blind::ProductSessionPhase;

bool finished (Phase phase) noexcept
{
    return phase == Phase::idle || phase == Phase::returned || phase == Phase::failed;
}

// Layout runs again on a size or language change. The covering screen stays on top, and takes the keys
// from what it covers; keys already inside it, or held by another window, stay where the user put them.
void raiseCoveringScreen (const juce::Component& editor, juce::Component& screen)
{
    screen.toFront (false);
    const auto* focused = juce::Component::getCurrentlyFocusedComponent();
    const bool held = focused == &screen || screen.isParentOf (focused);
    const bool covered = focused != nullptr && (focused == &editor || editor.isParentOf (focused)) && ! held;
    if (covered && screen.isShowing()) screen.grabKeyboardFocus();
}
}

void KirinHyphaEditor::configureLocalBlindProduct()
{
    const auto productSupported = processorRef.localBlindProductSupported();
    observatoryView.setLocalBlindEntryEnabled (
        productSupported
        && hypha::local_blind_ui::productEntryEnabled (processorRef.wrapperType));
    observatoryView.onLocalBlind = [this] { openLocalBlindProduct(); };
    localBlindView.setMeterContext (processorRef.meterContextPreference());

    localBlindView.onCapture = [this] { beginLocalBlindProductCapture(); };
    localBlindView.onRepair = [this]
    {
        const auto reason = processorRef.localBlindCaptureAvailability();
        if (reason == hypha::local_blind::CaptureAdmission::pairRequired) showCandidateMenu();
        else if (reason == hypha::local_blind::CaptureAdmission::recordBusy) closeLocalBlindProduct();
    };
    localBlindView.onStart = [this] (bool approveLowerPost)
    {
        if (! processorRef.startLocalBlindProductTrial (approveLowerPost))
            localBlindView.setActionNotice ("BLIND COMPARE COULD NOT START");
        refreshLocalBlindProduct();
    };
    // INV-LC17: the same frozen range heard by name first, then Blind as a new trial.
    localBlindView.onStartNamed = [this] (bool approveLowerPost)
    {
        if (! processorRef.startLocalBlindProductNamed (approveLowerPost))
            localBlindView.setActionNotice ("NAMED A/B COULD NOT START");
        refreshLocalBlindProduct();
    };
    localBlindView.onStartBlind = [this]
    {
        if (! processorRef.startLocalBlindProductBlindFromNamed())
            localBlindView.setActionNotice ("BLIND COMPARE COULD NOT START");
        refreshLocalBlindProduct();
    };
    localBlindView.onSelectStimulus = [this] (int stimulus)
    {
        if (! processorRef.selectLocalBlindProductStimulus (stimulus))
            localBlindView.setActionNotice ("SWITCH FAILED. CHOOSE AGAIN");
        refreshLocalBlindProduct();
    };
    localBlindView.onAnswer = [this] (hypha::local_blind::TrialAnswer answer)
    {
        if (! processorRef.answerLocalBlindProductTrial (answer))
            localBlindView.setActionNotice ("LISTEN TO BOTH COMPLETE PASSES FIRST");
        else if (! processorRef.revealLocalBlindProductTrial())
            localBlindView.setActionNotice ("RESULT COULD NOT BE REVEALED");
        refreshLocalBlindProduct();
    };
    localBlindView.onReveal = [this]
    {
        if (! processorRef.revealLocalBlindProductTrial())
            localBlindView.setActionNotice ("CHOOSE AN ANSWER AFTER BOTH PASSES");
        refreshLocalBlindProduct();
    };
    localBlindView.onStop = [this]
    {
        processorRef.cancelLocalBlindProductSession();
        refreshLocalBlindProduct();
    };
    localBlindView.onReturn = [this]
    {
        localBlindReturnIntent.arm (processorRef.requestLocalBlindNormalReturn());
        refreshLocalBlindProduct();
    };
    localBlindView.onClose = [this] { closeLocalBlindProduct(); };
    scaleRoot.addChildComponent (localBlindView);

    const auto current = processorRef.localBlindProductView();
    localBlindOpen = productSupported
        && hypha::local_blind_ui::needsRecoveryScreen (current);
    localBlindView.setState (current);
}

void KirinHyphaEditor::openLocalBlindProduct()
{
    if (! isPost
        || ! processorRef.localBlindProductSupported()
        || ! hypha::local_blind_ui::productEntryEnabled (processorRef.wrapperType))
        return;
    const auto existing = processorRef.localBlindProductView();
    if (hypha::local_blind_ui::needsRecoveryScreen (existing))
    {
        localBlindPreflight = false;
        localBlindOpen = true;
        publishWatchWindow (isVisible() && (getPeer() == nullptr || isShowing()));
        refreshLocalBlindProduct();
        return;
    }
    // 動いている比較・Blind（開くと LISTEN を止める）は、開く前に言う。Record・組・再生・Reference の下げと試聴は、
    // 開いた画面が直し方と一緒に言う（localBlindCaptureAvailability）。
    using hypha::output_owner::State;
    const auto owner = processorRef.outputDecision (hypha::output_owner::Activity::localBlind);
    if (owner.refused() && (owner.cause == State::versionBlind || owner.cause == State::liveRestoring
                            || owner.cause == State::liveFinishing || owner.cause == State::liveSessionLowered
                            || owner.cause == State::liveHeld || owner.cause == State::liveBlind))
    {
        showRefusal (hypha::output_owner::refusalText (owner.reason));
        return;
    }
    processorRef.stopLiveCompare(); // one comparison at a time; Blind starts from POST
    localBlindReturnIntent.clear();
    localBlindPreflight = true;
    localBlindView.setMeterContext (processorRef.meterContextPreference());
    localBlindOpen = true;
    publishWatchWindow (isVisible() && (getPeer() == nullptr || isShowing()));
    localBlindView.clearActionNotice();
    refreshLocalBlindProduct();
    if (localBlindView.isShowing()) localBlindView.grabKeyboardFocus();
}

void KirinHyphaEditor::beginLocalBlindProductCapture()
{
    if (! localBlindOpen) return;
    const auto current = processorRef.localBlindProductView();
    if (! localBlindPreflight && ! current.canRecapture) return;
    const auto previousPhase = processorRef.localBlindProductView().phase;
    const auto result = processorRef.requestLocalBlindProductCapture (localBlindView.meterContext());
    if (result == hypha::local_blind::CaptureAdmission::ready)
        localBlindPreflight = false;
    else
    {
        localBlindPreflight = localBlindPreflight
            && processorRef.localBlindProductView().phase == previousPhase;
        localBlindView.setActionNotice (hypha::local_blind_ui::admissionText (result));
    }
    refreshLocalBlindProduct();
}

void KirinHyphaEditor::closeLocalBlindProduct()
{
    if (! finished (processorRef.localBlindProductView().phase))
        return;
    localBlindReturnIntent.clear();
    localBlindPreflight = false;
    localBlindOpen = false;
    localBlindView.setVisible (false);
    setLocalBlindIsolation (liveBlindOpen);
    setResizable (true, false);
    returnFromLocalBlindSize();
    resized();
    refreshObservatory();
}

// Blind held the editor at 900 x 600 without saving it. A state the host restored meanwhile (the
// stored size is no longer the one this editor wrote, even a restored 300%) wins over the size
// Blind kept to return to, and is applied here, before the relayout that follows saves a size.
void KirinHyphaEditor::returnFromLocalBlindSize() { returnToHeldSize (localBlindReturnSize); }

// The same return for the size the REF page held (C, V, VERSION BLIND).
void KirinHyphaEditor::returnToHeldSize (juce::Point<int>& held)
{
    if (held.isOrigin())
        return;
    hypha::observatory::EditorSize size { held.x, held.y };
    held = {};
    const auto sizeStamp = processorRef.observatoryEditorSizePreference();
    const auto stored = hypha::observatory::unpackEditorSize (sizeStamp);
    if (sizeStamp != editorSizeStoredStamp
        && hypha::observatory::validEditorSize (stored.width, stored.height))
    {
        applyObservedEditorSize (sizeStamp, sizeConstrainer.allowedSize (stored));
        return;
    }
    setSize (size.width, size.height);
}

void KirinHyphaEditor::refreshLocalBlindProduct()
{
    if (! processorRef.localBlindProductSupported())
    {
        processorRef.cancelLocalBlindProductSession();
        localBlindReturnIntent.clear();
        localBlindPreflight = false;
        localBlindOpen = false;
        localBlindView.setVisible (false);
        setLocalBlindIsolation (liveBlindOpen);
        setResizable (true, false);
        returnFromLocalBlindSize();
        resized();
        return;
    }
    const auto current = processorRef.localBlindProductView();
    if (localBlindOpen && localBlindReturnIntent.shouldClose (current))
    {
        closeLocalBlindProduct();
        return;
    }
    if (processorRef.localBlindProductSupported()
        && ! localBlindOpen && hypha::local_blind_ui::needsRecoveryScreen (current))
        localBlindOpen = true;
    if (localBlindOpen && (localBlindPreflight || current.phase == Phase::failed))
    {
        localBlindView.setAdmission (processorRef.localBlindCaptureAvailability());
        const auto id = processorRef.pairedPreInstanceId();
        const auto name = processorRef.pairDisplayName();
        localBlindView.setPairName (id.isEmpty() ? juce::String()
            : "PAIR / " + (name.length() > 28 ? name.substring (0, 28) + "..." : name)
                + " / " + id.substring (0, 8));
    }
    localBlindView.setState (localBlindPreflight
        ? hypha::local_blind::ProductSessionView {} : current);
    layoutLocalBlindProduct();
}

void KirinHyphaEditor::layoutLocalBlindProduct()
{
    using SI = hypha::reference_audition::ReferenceStartIntent;
    const auto shortOfRoom = [this] { return getWidth() < 900 || getHeight() < 600; };
    if (restoringBlindRoom && shortOfRoom()) return;
    auto request = processorRef.referenceStartView();
    const auto waiting = [&] {
        return request.kind == SI::Kind::versionBlind && request.phase == SI::Phase::waiting
            && request.id == displayedBlindId;
    };
    if (waiting() && shortOfRoom())
    {
        const auto id = request.id;
        if (blindRoomRequestedId != id)
        {
            blindRoomRequestedId = id; // setSize may synchronously re-enter layout.
            const juce::ScopedValueSetter<bool> restoring (restoringBlindRoom, true);
            setSize (900, 600);
        }
        request = processorRef.referenceStartView();
        if ((getWidth() < 300 || getHeight() < 200) && request.id == id && waiting())
        {
            processorRef.endReferenceBlind (id);
            request = processorRef.referenceStartView();
            if (request.id == 0)
                showRefusal ("This display cannot fit the Reference controls. Move the window to a larger display.");
        }
    }
    const bool referenceBlind = request.kind == SI::Kind::versionBlind
        || processorRef.referenceAuditionSnapshot().blindPhase != hypha::reference_audition::BlindPhase::inactive;
    if (localBlindOpen && (getWidth() < 900 || getHeight() < 600))
    {
        if (localBlindReturnSize.isOrigin()) localBlindReturnSize = { getWidth(), getHeight() };
        setSize (900, 600);
    }
    releaseReferenceRoom (referenceBlind);
    setResizable (! localBlindOpen && ! referenceBlind, false);
    resizeGrip.setVisible (isResizable());
    localBlindView.setBounds (scaleRoot.getLocalBounds());
    localBlindView.setVisible (localBlindOpen);
    liveBlindView.setBounds (scaleRoot.getLocalBounds());
    liveBlindView.setVisible (liveBlindOpen);
    // VERSION BLIND（REF）も PRE/POST Blind と同じ画面で窓全体を覆う（2026-10-04）。
    const bool versionBlindShown = referenceBlind && ! localBlindOpen && ! liveBlindOpen;
    const bool versionBlindWasShown = versionBlindView.isVisible();
    versionBlindView.setBounds (scaleRoot.getLocalBounds());
    versionBlindView.setVisible (versionBlindShown);
    setLocalBlindIsolation (localBlindOpen || liveBlindOpen || versionBlindShown);
    refreshKeysList(); // close a list from the previous context before raising any covering screen
    const bool keysOnTop = keysPanel.isVisible();
    if (liveBlindOpen && !keysOnTop) raiseCoveringScreen (*this, liveBlindView);
    if (versionBlindShown && !keysOnTop)
    {
        versionBlindView.toFront (false);  // REF の更新が前に出しても、Blind の画面がいつも上
        if (! versionBlindWasShown && versionBlindView.isShowing()) versionBlindView.grabKeyboardFocus();
    }
    syncAnalysisDemand();
    if (localBlindOpen)
    {
        if (!keysOnTop) raiseCoveringScreen (*this, localBlindView);
        localBlindView.setAccessible (true);
    }
    if (keysOnTop)
    {
        keysPanel.setBounds (scaleRoot.getLocalBounds());
        keysPanel.toFront (false); // resize must neither cover KEYS nor leave its focused child
        if (auto* screen = activeBlindScreen(); screen != nullptr
            && (keysFocusReturn == nullptr || (keysFocusReturn.getComponent() != screen
                && !screen->isParentOf (keysFocusReturn.getComponent()))))
            keysFocusReturn = screen;
    }
}

void KirinHyphaEditor::setLocalBlindIsolation (bool active)
{
    if (active && localBlindUnderlyingStates.empty())
    {
        tooltip.hideTip();
        for (int index = 0; index < scaleRoot.getNumChildComponents(); ++index)
        {
            auto* component = scaleRoot.getChildComponent (index);
            if (component == &localBlindView || component == &liveBlindView || component == &versionBlindView
                || component == &keysPanel) continue; // only the Blind-scoped shortcut list may cover it
            // Descendants inherit isolation; keep their own accessibility flags untouched.
            localBlindUnderlyingStates.push_back (
                { component, component->isAccessible(), component->isEnabled(), true });
            component->setAccessible (false);
            component->setEnabled (false);
        }
        return;
    }
    if (! active && ! localBlindUnderlyingStates.empty())
    {
        for (const auto& state : localBlindUnderlyingStates)
        {
            if (state.component == nullptr) continue;
            if (state.restoreEnabled) state.component->setEnabled (state.enabled);
            state.component->setAccessible (state.accessible);
        }
        localBlindUnderlyingStates.clear();
        if (auto* handler = getAccessibilityHandler())
            handler->notifyAccessibilityEvent (juce::AccessibilityEvent::structureChanged);
    }
}


// REF の C・V が広げた大きさは REF の頁を離れるまで、VERSION BLIND が広げた大きさは Blind の終わりまで持つ。
// その間に利用者や host が変えた大きさはその人の物で、戻さない。
void KirinHyphaEditor::releaseReferenceRoom (bool referenceBlind)
{
    if (referenceReturnSize.isOrigin()) return;
    if (! referenceHoldsEditorSize())
    {
        referenceReturnSize = {};
        referenceReturnOnBlindEnd = referenceBlindSeen = false;
        return;
    }
    if (referenceBlind) { referenceBlindSeen = true; return; }
    if ((referenceReturnOnBlindEnd && referenceBlindSeen) || observatoryDomain != hypha::observatory::Domain::reference)
    {
        referenceReturnOnBlindEnd = referenceBlindSeen = false;
        returnToHeldSize (referenceReturnSize);
    }
}
#endif
