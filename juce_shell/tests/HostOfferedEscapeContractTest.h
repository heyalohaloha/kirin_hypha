#pragma once

#include "ShortcutKeyRig.h"
#include "../src/HyphaOwnedPopup.h"
#include "../src/HyphaKirinPopupMenu.h"
#if ! KIRIN_HYPHA_PRE_DISPLAY
 #include "../src/HyphaBlindImageSheet.h"
#endif

// Esc while something of the window's own is open. A host either sends the native press (through
// the peer, as the rig does) or asks the view first and sends nothing after a "used" answer
// (VST3 IPlugView::onKeyDown, JUCE patch 0015). Both must close only what is open and keep the key
// from the host; with nothing open, and with a modifier, an offered Esc stays the host's.
namespace hypha::tests::offered_escape_test
{
inline bool offer (ShortcutKeyRig& rig, bool down, int modifiers = 0, int code = juce::KeyPress::escapeKey)
{
    return rig.editor->kirinHostKeyOffered (juce::KeyPress (code, juce::ModifierKeys (modifiers), 0), down);
}

template <typename Require>
void verifyModalOwnership (Require require)
{
    juce::Component editorA, editorB, childA, anchorB, menuA, menuB, submenuB, foreign, replacementB;
    editorA.addChildComponent (childA);
    editorB.addChildComponent (anchorB);
    owned_popup::Registry menus;
    menus.addEditor (editorA);
    menus.addEditor (editorB);
    std::vector<const juce::Component*> showing { &menuA, &menuB, &submenuB, &foreign, &replacementB };
    const auto active = [&] (const juce::Component& c)
    { return std::find (showing.begin(), showing.end(), &c) != showing.end(); };
    const auto owns = [&] (const juce::Component& editor, const juce::Component& modal)
    { return menus.childOf (editor, modal) || menus.owns (editor, modal, active); };
    const auto firstA = menus.opened (menuA, childA, true, active);
    const auto firstB = menus.opened (menuB, anchorB, true, active);
    require (firstA != 0 && firstB != 0 && owns (editorB, menuB) && ! owns (editorA, menuB),
             "A cannot take B's front popup even when A has its own open popup");
    const auto nestedB = menus.opened (submenuB, anchorB, false, active);
    require (owns (editorA, childA) && ! owns (editorB, childA) && nestedB != 0
        && owns (editorB, submenuB) && ! owns (editorA, submenuB),
             "only the editor of the child dialog or marked submenu owns it");
    require (! owns (editorA, foreign) && ! owns (editorB, foreign),
             "an unobserved external modal never inherits any editor's open mark");

    menus.closed (firstB);
    require (! owns (editorB, menuB) && ! owns (editorB, submenuB) && owns (editorA, menuA),
             "one completion closes its root and submenu only");
    const auto newer = menus.opened (replacementB, anchorB, true, active);
    menus.closed (firstB);
    require (newer != 0 && owns (editorB, replacementB), "an earlier callback cannot clear a newer root");

    // The native close/hide path need not deliver a completion first.
    showing.erase (std::remove (showing.begin(), showing.end(), &replacementB), showing.end());
    require (! owns (editorB, replacementB), "a vanished modal cannot use a mark even without a callback");
    menus.clearWindows (editorB);
    showing.push_back (&replacementB);
    require (! owns (editorB, replacementB), "an editor reopening does not revive its previous modal mark");

    auto disappearing = std::make_unique<juce::Component>();
    editorB.addChildComponent (disappearing.get());
    require (menus.opened (menuB, *disappearing, true, active) != 0, "fixture opens from a live anchor");
    disappearing.reset();
    require (! owns (editorB, menuB), "a destroyed anchor revokes a marked popup without a callback");
    menus.removeEditor (editorB);
    require (menus.opened (menuB, anchorB, true, active) == 0 && ! owns (editorB, menuB),
             "a departing editor cannot claim an old or late popup");
    const auto ambiguous = menus.opened (foreign, childA, true, active);
    require (ambiguous != 0 && menus.opened (submenuB, childA, false, active) == 0,
             "a submenu with two possible roots is not given to either root");
}

// Plain JUCE popup creation under two synthetic editor peers exercises the options/prepare
// bridge and exact host-offer path, rather than re-testing a fabricated modal id alone.
template <typename Require>
void verifyOwnedPopupPeers (ShortcutKeyRig& first, Require require)
{
    ShortcutKeyRig second;
    const auto reply = std::make_shared<int> (-1);
    const auto open = [&] (bool nested)
    {
        juce::PopupMenu menu;
        menu.setLookAndFeel (&kirin_popup::appearance());
        if (nested)
        {
            juce::PopupMenu child;
            child.addItem (1, "Fixture selection");
            menu.addSubMenu ("Fixture submenu", child);
        }
        else
            menu.addItem (1, "Fixture selection");
        auto& control = second.view().lu().referenceControl();
        menu.showMenuAsync (kirin_popup::options (control, *second.editor, second.editor->getWidth()),
                            [reply] (int selected) { *reply = selected; });
        return juce::Component::SafePointer<juce::Component> (juce::Component::getCurrentlyModalComponent());
    };
    auto leaf = open (false);
    require (leaf != nullptr && ! offer (first, true) && ! offer (first, false)
        && juce::Component::getCurrentlyModalComponent() == leaf.getComponent() && *reply == -1,
             "A's host Esc leaves B's real popup untouched");
    require (offer (second, true) && offer (second, false)
        && afterQueuedMessages ([] {}) && *reply == 0 && juce::Component::getCurrentlyModalComponent() == nullptr,
             "B consumes one offered Esc and only its actual popup closes");

    *reply = -1;
    auto parent = open (true);
    require (parent != nullptr && parent->keyPressed (juce::KeyPress (juce::KeyPress::downKey))
        && parent->keyPressed (juce::KeyPress (juce::KeyPress::rightKey)),
             "the real fixture enters the standard submenu");
    auto* submenu = juce::Component::getCurrentlyModalComponent();
    require (submenu != nullptr && submenu != parent.getComponent()
        && ! offer (first, true) && ! offer (first, false)
        && juce::Component::getCurrentlyModalComponent() == submenu,
             "A cannot consume B's real submenu either");
    require (offer (second, true) && offer (second, false)
        && afterQueuedMessages ([] {}) && *reply == 0 && juce::Component::getCurrentlyModalComponent() == nullptr
        && ! offer (second, true) && ! offer (second, false),
             "B closes its submenu and root; the next offered Esc has no lingering ownership");

    auto& anchor = second.view().vuCalibrationAnchor();
    require (second.editor->isParentOf (&anchor) && second.processor.hybridVuCalibrationScope().isNotEmpty()
             && static_cast<bool> (second.view().onVuCalibrationMenu), "real VU calibration child is available");
    second.view().onVuCalibrationMenu(); // the product popup, not a test-built substitute
    const owned_popup::Registry::Pointer old (juce::Component::getCurrentlyModalComponent());
    require (old && owned_popup::registry().owns (*second.editor, *old.getComponent(), owned_popup::active),
             "the product VU menu is owned through its child anchor");
    juce::Component retained;
    const auto keptActive = [&] (const juce::Component& c) { return &c == &retained; };
    const auto retainedTicket = owned_popup::registry().opened (retained, anchor, true, keptActive);
    require (retainedTicket != 0, "the retained-menu control has no scheduled close callback");
    second.window->setVisible (false);
    second.window->setVisible (true); // before the editor tick or a deferred modal callback
    require (second.editor->isShowing()
        && ! owned_popup::registry().owns (*second.editor, retained, keptActive),
        "parent hide invalidates a still-live child popup without a callback");
    if (old && juce::Component::getCurrentlyModalComponent() == old.getComponent())
    {
        require (! offer (first, true) && ! offer (first, false)
                 && ! offer (second, true) && ! offer (second, false),
                 "neither editor consumes an offered Escape for the stale popup");
        old->exitModalState (0); // only the fixture-owned production popup, to end this control
    }
    require (afterQueuedMessages ([] {}), "previous modal completion has a chance to arrive");
    second.view().onVuCalibrationMenu();
    auto* fresh = juce::Component::getCurrentlyModalComponent();
    require (fresh != nullptr && fresh != old.getComponent()
        && ! offer (first, true) && ! offer (first, false)
        && offer (second, true) && offer (second, false) && afterQueuedMessages ([] {})
        && juce::Component::getCurrentlyModalComponent() == nullptr,
        "after reopening, only B consumes Escape from the new real child popup");
}

template <typename Require>
void verifyKeysList (ShortcutKeyRig& rig, Require require)
{
    rig.editor->grabKeyboardFocus();
    require (! offer (rig, true) && ! offer (rig, false), "an offered Esc with nothing to close stays the host's");
    auto* before = rig.view().findChildWithID ("observatory-time");
    before->grabKeyboardFocus();
    rig.press ('F');
    require (rig.keys().isVisible(), "F shows the list before an offered Esc");
    require (! offer (rig, true, 0, 'F') && rig.keys().isVisible(), "only Esc is taken from a host's offer");
    require (! offer (rig, true, juce::ModifierKeys::commandModifier) && rig.keys().isVisible(),
             "an offered Esc with a modifier stays the host's and closes nothing");
    require (offer (rig, true) && ! rig.keys().isVisible() && before->hasKeyboardFocus (false),
             "an offered Esc closes the list, returns the focus and is not the host's");
    require (offer (rig, true) && offer (rig, false), "the repeat and the release of a used Esc are not the host's");
    require (! offer (rig, true) && ! offer (rig, false), "the next Esc is the host's again");
    // No native key-up follows an offered press: the next offered Esc is a new press.
    rig.hold ('F');
    require (rig.keys().isVisible() && offer (rig, true) && ! rig.keys().isVisible() && offer (rig, false),
             "a second offered Esc closes the list again");
    rig.up();
    rig.press ('F');
    require (rig.keys().isVisible() && offer (rig, true) && ! rig.keys().isVisible(),
             "an offered key-down closes the list before the host switches to native release");
    require (! juce::KeyPress::isKeyCurrentlyDown (juce::KeyPress::escapeKey),
             "fixture has no physical Esc held");
    rig.editor->keyStateChanged (false);  // native key-up with no VST3 onKeyUp
    require (! offer (rig, true) && ! offer (rig, false),
             "after native-only release the next offered Esc stays the host's");
    rig.editor->grabKeyboardFocus();
}

#if ! KIRIN_HYPHA_PRE_DISPLAY
// The SAVE IMAGE sheet over the BLIND RESULT, on the editor's own Blind screen.
template <typename Require>
void verifyImageSheet (ShortcutKeyRig& rig, live_blind_ui::Component& blind, Require require)
{
    const auto remembered = blind.preferenceFile();
    const juce::TemporaryFile preferences ("ui-preferences.txt");
    blind.setPreferenceFile (preferences.getFile());
    blind_ui::Screen screen;
    screen.saveImageShown = true;
    const auto open = [&]
    {
        blind.setScreen (screen);
        blind.setVisible (true);
        blind.openImageSheet();
        require (blind.imageSheetOpen() && blind.imageSheet().nameField (false).hasKeyboardFocus (true),
                 "SAVE IMAGE opens its sheet with the first name holding the keys");
    };
    const auto closedWithFocus = [&]
    { return ! blind.imageSheetOpen() && blind.hasKeyboardFocus (true) && rig.editor->hasKeyboardFocus (true); };

    open();
    for (auto modifier : { juce::ModifierKeys::commandModifier, juce::ModifierKeys::ctrlModifier,
                           juce::ModifierKeys::altModifier, juce::ModifierKeys::shiftModifier })
        require (! offer (rig, true, modifier) && ! offer (rig, false, modifier) && blind.imageSheetOpen(),
                 "an offered Esc with a modifier stays the host's and leaves the sheet open");

    blind.imageSheet().grabKeyboardFocus();  // a click on the preview
    require (rig.press (juce::KeyPress::escapeKey) && closedWithFocus(),
             "a native Esc on the preview closes only the sheet and gives the keys back to the window");

    open();
    blind.imageSheet().grabKeyboardFocus();
    require (offer (rig, true) && closedWithFocus(), "an offered Esc on the preview closes only the sheet");
    require (offer (rig, true) && offer (rig, false), "its repeat and release are not the host's");
    require (! offer (rig, true) && ! offer (rig, false), "with the sheet gone Esc is the host's again");

    open();
    juce::Component::unfocusAllComponents();
    require (juce::Component::getCurrentlyFocusedComponent() == nullptr, "the keys can be outside the window");
    require (offer (rig, true), "an offered Esc press from outside the window is claimed");
    require (! blind.imageSheetOpen(), "that offered press closes the image sheet");
    require (closedWithFocus(), "the offered press restores focus inside the Blind editor");
    require (offer (rig, false), "the corresponding offered release is claimed");

    // A name field answers the press at once and closes the sheet with its next message.
    open();
    require (offer (rig, true) && blind.imageSheetOpen(), "an offered Esc in a name is used by the name");
    require (afterQueuedMessages ([] {}) && ! blind.imageSheetOpen(),
             "and the sheet closes without the host being given the key");
    offer (rig, false);
    blind.setPreferenceFile (remembered);
}

// The same sheet on a Blind screen of its own (no editor tick): a native Esc in a name.
template <typename Require>
void verifyImageSheetName (ShortcutKeyRig& rig, Require require)
{
    const juce::TemporaryFile preferences ("ui-preferences.txt");
    live_blind_ui::Component blind;
    blind.setPreferenceFile (preferences.getFile());
    blind_ui::Screen screen;
    screen.saveImageShown = true;
    blind.setSize (900, 600);
    blind.setScreen (screen);
    juce::DocumentWindow window ("Image", juce::Colours::black, 0);
    window.setContentNonOwned (&blind, true);
    window.setVisible (true);
    window.toFront (true);
    auto* peer = blind.getPeer();
    require (peer != nullptr, "the Blind screen is on a native peer");
    blind.openImageSheet();
    auto& name = blind.imageSheet().nameField (false);
    require (blind.imageSheetOpen() && name.hasKeyboardFocus (true), "the first name holds the keys");
    require (peer->handleKeyPress (juce::KeyPress ('k', juce::ModifierKeys(), 'k')) && name.getText().endsWithChar ('k'),
             "the name takes text");
    const auto used = peer->handleKeyPress (juce::KeyPress (juce::KeyPress::escapeKey));
    peer->handleKeyUpOrDown (false);
    require (used && afterQueuedMessages ([] {}) && ! blind.imageSheetOpen() && blind.hasKeyboardFocus (true),
             "a native Esc in a name is used, closes only the sheet and returns the keys to the screen");
    window.clearContentComponent();
    window.setVisible (false);
    rig.window->toFront (true);
}
#endif
}
