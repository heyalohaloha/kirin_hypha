#include "PluginEditor.h"

#if JUCE_WINDOWS
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#endif

// The keys of this window: where a press goes, and what the window does with focus. The window has the
// keys once it has been clicked, and gives them up as any window does. Keys it does not use go back to
// the host, which also means a key the host takes first never arrives here.
void KirinHyphaEditor::configureShortcuts()
{
    hypha::owned_popup::registry().addEditor (*this);
    keysPanel.onClose = [this] { closeKeysList(); };
    scaleRoot.addChildComponent (keysPanel);
}

bool KirinHyphaEditor::shortcutsListening() const
{
    if (! isShowing() || juce::Component::getNumCurrentlyModalComponents() > 0) return false;
    // A text field keeps everything it is given, IME composition included.
    return dynamic_cast<juce::TextInputTarget*> (juce::Component::getCurrentlyFocusedComponent()) == nullptr;
}

hypha::shortcuts::Context KirinHyphaEditor::shortcutContext() const
{
    hypha::shortcuts::Context context;
    context.keysListOpen = keysPanel.isVisible();
    context.time = observatoryDomain == hypha::observatory::Domain::time;
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    context.post = isPost;
    if (isPost)
    {
        const auto live = processorRef.liveCompareStatus();
        context.blind = blindRunning();
        context.listen = live.active && ! live.finishing;
        context.candidateCompareAvailable = true;
        context.candidateCompareActive = context.listen && processorRef.candidateCompareActive();
        context.reference = observatoryDomain == hypha::observatory::Domain::reference && referenceView.referenceInputPresented();
    }
   #endif
    return context;
}

bool KirinHyphaEditor::keyPressed (const juce::KeyPress& key)
{
    const auto* const focused = juce::Component::getCurrentlyFocusedComponent();
    if (watchWindowId != 0 && isShowing() && (focused == this || (focused != nullptr && isParentOf (focused))))
        { noteWatchLocalAction(); processorRef.touchWatchWindow (watchWindowId); }
    if (offeredEscape.nativeCopy (key)) return true;
    if (measureSaveSheet.isVisible()) return measureSaveSheet.keyPressed (key);
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    if (matchChoicePopup.isVisible() && key.isKeyCode (juce::KeyPress::escapeKey))
    { matchChoicePopup.close(); return true; }
    // The SAVE IMAGE sheet is editor-owned rather than a JUCE PopupMenu. Esc inside this
    // sheet is ours even when focus is on its preview rather than one of its text fields.
    if (liveBlindView.imageSheetOpen() && key.isKeyCode (juce::KeyPress::escapeKey)
        && juce::Component::getNumCurrentlyModalComponents() == 0)
    { liveBlindView.closeImageSheet(); return true; }
   #endif
    if (! shortcutsListening()) return false;
    const auto press = hypha::shortcuts::normalise (key);
    const auto result = hypha::shortcuts::resolve (press, shortcutContext());
    if (! result.assigned) return false;
    if (! heldShortcutKeys.press (press.key, key.getKeyCode())) return true;  // the same press, repeating
    if (result.binding != nullptr) performShortcut (result.binding->command);
    else showActionRefusal (result.refusal);
    return true;
}

// A host may ask about Esc before it closes its own window with it, and then no native key event
// follows (JUCE patch 0015). The press goes where a native one would: to whatever holds the focus
// in this window and up its parents, so a sheet, a list or a text field that Esc closes answers the
// same way in every host. With the focus outside the window, the window itself is asked. Esc with
// nothing of ours to close, and Esc with a modifier, stay the host's.
bool KirinHyphaEditor::kirinHostKeyOffered (const juce::KeyPress& key, bool isKeyDown)
{
    const bool used = offeredEscape.offered (key, isKeyDown, [this] (const juce::KeyPress& press)
    {
        auto* peer = getPeer();
        if (! isShowing() || peer == nullptr) return false;
        // Only this editor's own layer may accept a host-offered Escape. An unrelated
        // or unowned modal is not a reason to send the key to another peer.
        if (auto* modal = juce::Component::getCurrentlyModalComponent())
        {
            auto& popups = hypha::owned_popup::registry();
            if (popups.childOf (*this, *modal))
            {
                auto* modalPeer = modal->getPeer();
                return modalPeer != nullptr && modalPeer->handleKeyPress (press);
            }
            // A desktop popup or its submenu can share a host peer; ask the exact identified
            // menu, not whichever component that peer has focused.
            return popups.owns (*this, *modal, hypha::owned_popup::active) && modal->keyPressed (press);
        }
        auto* focused = juce::Component::getCurrentlyFocusedComponent();
        return focused == this || isParentOf (focused) ? peer->handleKeyPress (press) : keyPressed (press);
    });
    heldShortcutKeys.released();  // no native key-up follows an offered press
    return used;
}

bool KirinHyphaEditor::keyStateChanged (bool isKeyDown)
{
    if (! isKeyDown)
    {
        heldShortcutKeys.released();
        // Some hosts offer VST3 key-down but deliver the release through the native peer.
        if (offeredEscape.holding() && ! juce::KeyPress::isKeyCurrentlyDown (juce::KeyPress::escapeKey))
            offeredEscape.clear();
    }
   #if JUCE_WINDOWS
    const auto listening = shortcutsListening();
    const auto winKeyDown = listening && ((GetAsyncKeyState (VK_LWIN) & 0x8000) != 0
                                       || (GetAsyncKeyState (VK_RWIN) & 0x8000) != 0);
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    const bool escapeLayer = measureSaveSheet.isVisible() || matchChoicePopup.isVisible() || (liveBlindView.imageSheetOpen()
        && juce::Component::getNumCurrentlyModalComponents() == 0);
   #else
    constexpr bool escapeLayer = false;
   #endif
    // Let the host see uncertain pre-character events. The actual KeyPress handler
    // still routes a known Hypha key or closes an editor-owned Escape layer.
    return heldShortcutKeys.claimWindowsKeyDown (
        isKeyDown, listening, isKeyDown && listening ? shortcutContext() : hypha::shortcuts::Context {},
        juce::ModifierKeys::currentModifiers.withoutMouseButtons(),
        [] (int key) { return juce::KeyPress::isKeyCurrentlyDown (key); }, escapeLayer, winKeyDown);
   #endif
    return false;
}

// A click in the window gives it the keys, on a meter as on a button. A control does not keep them:
// Return and the keypad's Enter stay the host's until someone chooses a control with Tab. A text field
// and a graph that moves with the arrow keys do keep them.
void KirinHyphaEditor::mouseDown (const juce::MouseEvent& event)
{
    if (watchWindowId != 0 && isShowing() && (event.originalComponent == this || (event.originalComponent != nullptr && isParentOf (event.originalComponent))))
        { noteWatchLocalAction(); processorRef.touchWatchWindow (watchWindowId); }
    if (! shortcutsListening() || measureSaveSheet.isVisible()) return;
    auto* focused = juce::Component::getCurrentlyFocusedComponent();
    const bool control = dynamic_cast<juce::Button*> (focused) != nullptr
        || dynamic_cast<juce::ComboBox*> (focused) != nullptr
        || dynamic_cast<hypha::EditableName*> (focused) != nullptr;
    if (control || (focused != this && ! isParentOf (focused))) grabKeyboardFocus();
}

void KirinHyphaEditor::focusLost (FocusChangeType)
{
    if (! hasKeyboardFocus (true)) { heldShortcutKeys.clear(); offeredEscape.clear(); }
}

void KirinHyphaEditor::focusOfChildComponentChanged (FocusChangeType)
{
    if (! hasKeyboardFocus (true)) { heldShortcutKeys.clear(); offeredEscape.clear(); }
}

// Said where it can be seen: a Blind covers the footer, and its screen says it (without a name).
void KirinHyphaEditor::showActionNotice (const juce::String& english)
{
    if (english.isEmpty()) return;
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    if (localBlindOpen) { localBlindView.setActionNotice (english); return; }
    if (auto* screen = activeBlindScreen()) { screen->setActionNotice (english); return; }
   #endif
    showToast (english);
}

// 押した操作が始まらない理由：BLIND の面が開いていればその面が言う。ほかは足元の知らせを 6 秒。
void KirinHyphaEditor::showActionRefusal (const juce::String& english)
{
    if (english.isEmpty()) return;
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    if (localBlindOpen || activeBlindScreen() != nullptr) { showActionNotice (english); holdRefusal(); return; }
   #endif
    showRefusal (english);
}

bool KirinHyphaEditor::refusedByBlind()
{
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    if (blindRunning())
    {
        showActionRefusal ("End Blind Compare first");
        return true;
    }
   #endif
    return false;
}

// 手前に重ねる物の順（下から：本体と入口の面 < MATCH の選択 < KEYS の一覧）。BLIND の面がある間は、
// その上に出してよいのは一覧だけ。本体の置き直しの最後に呼ぶ。
void KirinHyphaEditor::orderFrontOverlays()
{
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    if (matchChoicePopup.isVisible() && activeBlindScreen() == nullptr) matchChoicePopup.toFront (false);
   #endif
    if (keysPanel.isVisible()) keysPanel.toFront (false);
}

void KirinHyphaEditor::toggleKeysList()
{
    if (keysPanel.isVisible()) closeKeysList();
    else openKeysList();
}

void KirinHyphaEditor::openKeysList()
{
    auto* focused = juce::Component::getCurrentlyFocusedComponent();
    keysFocusReturn = isParentOf (focused) ? focused : nullptr;
    keysOpenedInBlind = shortcutContext().blind;
    tooltip.hideTip();
    keysPanel.setBounds (scaleRoot.getLocalBounds());
    keysPanel.setVisible (true);
    keysPanel.toFront (false);
    refreshKeysList();
    keysPanel.focusList();
}

void KirinHyphaEditor::closeKeysList()
{
    keysPanel.setVisible (false);
    if (keysFocusReturn != nullptr && keysFocusReturn->isShowing()) keysFocusReturn->grabKeyboardFocus();
    else if (isShowing()) grabKeyboardFocus();
    keysFocusReturn = nullptr;
}

// The list follows the window while it is open. A Blind that starts or ends under it closes it: the
// list says nothing of the page behind a Blind.
void KirinHyphaEditor::refreshKeysList()
{
    if (! keysPanel.isVisible()) return;
    const auto context = shortcutContext();
    if (context.blind != keysOpenedInBlind) closeKeysList();
    else keysPanel.setRows (hypha::shortcuts::listRows (context));
}
