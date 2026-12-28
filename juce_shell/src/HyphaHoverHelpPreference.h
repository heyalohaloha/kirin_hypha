#pragma once

#include <optional>

#include <juce_gui_basics/juce_gui_basics.h>

#include "HyphaLanguage.h"
#include "HyphaUiWriteQueue.h"
#include "HyphaReferenceHelp.h"
#include "HyphaShortcutText.h"

namespace hypha
{
// User-level presentation preference shared by PRE and POST. The file is read only from JUCE's
// message thread and written only after an explicit menu action; audio and measurement threads do
// not know that this setting exists. Each plug-in binary keeps one small cache and refreshes it at
// most once per second, so changing POST also reaches every open PRE without per-editor I/O.
class HoverHelpPreference final
{
public:
    explicit HoverHelpPreference (juce::File storageFile);

    static HoverHelpPreference& shared();
    static juce::File defaultStorageFile();

    bool isEnabled();
    bool setEnabled (bool enabled);
    ui_write::Receipt setEnabledDeferred (bool enabled);
    void refreshNowForTest();
    // Tests show `enabled` in this process without writing the person's file; nullopt reads the file again.
    void overrideForTest (std::optional<bool> enabled);

private:
    void refreshUnlocked();
    bool writeUnlocked (bool enabled);

    juce::File file;
    juce::CriticalSection stateLock;
    bool cachedEnabled = true;
    bool haveRead = false;
    bool sessionOverride = false;
    ui_write::Receipt pendingWrite;
    juce::uint32 lastRefreshMs = 0u;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (HoverHelpPreference)
};

// One gate suppresses every SettableTooltipClient in the editor, including dynamic Analysis
// explanations, without disabling mouseMove, FREQ inspection, Focus Trail, MARK, or accessibility.
// Components keep their English help; it is shown in the current language here (INV-S40).
class HoverHelpTooltipWindow final : public juce::TooltipWindow
{
public:
    explicit HoverHelpTooltipWindow (juce::Component* parent, int delayMs)
        : juce::TooltipWindow (parent, delayMs), owner (parent)
    {
    }

    // 押した操作の理由を見せている間は、ほかの部品の吹き出しを出さない（PluginEditorHelpLine.cpp）。
    std::function<bool (juce::Component&)> heldBack;

    // A native popup or foreground application can swallow mouseExit. Check
    // actual desktop pointer ownership on the editor's existing presentation tick.
    // Process foreground state is not used: hosts that run plug-ins in their own
    // process (Bitwig, Logic's AU service) are never "foreground" and would lose all help.
    bool pointerBelongsToEditor() const
    {
        if (owner == nullptr) return false;
        if (owner->getPeer() == nullptr) return true; // detached render/test, no native popup
        if (!owner->isShowing()
            || !owner->getScreenBounds().contains (juce::Desktop::getMousePosition())
            || owner->isCurrentlyBlockedByAnotherModalComponent()) return false;
        const auto* under = juce::Desktop::getInstance().getMainMouseSource().getComponentUnderMouse();
        return under != nullptr && (under == owner.getComponent() || owner->isParentOf (under));
    }
    void retireOutsideEditor()
    {
        if (!pointerBelongsToEditor()) hideTip();
    }

    // REF の 300% の B・C・V の中は、吹き出しでなく下の状態の行が説明を出す（HyphaReferenceHelp.h）。
    // キーのある操作は、そのキーの札を先頭の行に出す（長い説明で窓の高さが足りなくても札は切れない）。
    juce::String getTipFor (juce::Component& component) override
    {
        if (!pointerBelongsToEditor()) return {};
        return composeTip (component, juce::TooltipWindow::getTipFor (component));
    }
    // getTipFor answers only with the pointer over the editor, and JUCE's own lookup only in the
    // foreground process. Tests hand the control's help straight to this to check the rules below.
    juce::String composeTip (juce::Component& component, const juce::String& help) const
    {
        if (! HoverHelpPreference::shared().isEnabled() || reference_ui::help::shownInLine (component))
            return {};
        if (component.isCurrentlyBlockedByAnotherModalComponent()
            || juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown())
            return {};
        if (heldBack && heldBack (component)) return {};
        const auto tip = i18n::tr (help);
        const auto id = component.getComponentID();
        if (id.startsWith ("live-blind-source-") || id.startsWith ("version-blind-source-")
            || id.startsWith ("local-blind-source-"))
        {
            // A source already names itself on the blind button. Repeating the same static
            // title below its shortcut creates a second row with no additional information.
            if (const auto* button = dynamic_cast<const juce::Button*> (&component);
                button != nullptr && tip.trim() == i18n::tr (button->getButtonText()).trim())
                return shortcuts::controlMark (component);
        }
        return shortcuts::withMark (tip, shortcuts::controlMark (component));
    }

private:
    juce::Component::SafePointer<juce::Component> owner;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (HoverHelpTooltipWindow)
};
}
