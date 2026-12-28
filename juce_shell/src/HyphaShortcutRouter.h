#pragma once

#include <algorithm>
#include <bitset>
#include <utility>
#include <vector>

#include <juce_gui_basics/juce_gui_basics.h>

#include "HyphaShortcutBindings.h"

// From a key press to the one thing it means now. No processor and no component here: the editor says
// what is running (Context) and does the command (PluginEditorShortcuts.cpp).
namespace hypha::shortcuts
{
struct Context
{
    bool post = false, keysListOpen = false, blind = false, listen = false;
    bool reference = false, time = false;
    // Set both from the editor when A/B lands; until then its keys belong to the host.
    bool candidateCompareAvailable = false, candidateCompareActive = false;

    bool operator== (const Context& other) const noexcept
    {
        return post == other.post && keysListOpen == other.keysListOpen && blind == other.blind
            && listen == other.listen && reference == other.reference && time == other.time
            && candidateCompareAvailable == other.candidateCompareAvailable
            && candidateCompareActive == other.candidateCompareActive;
    }
    bool operator!= (const Context& other) const noexcept { return ! (*this == other); }
};

struct Press
{
    int key = 0;  // 0: never a shortcut (Cmd, Ctrl or Alt held)
    bool shift = false;
};

// macOS names Shift + the top row by what the layout prints, not by the digit: `!` is Shift+1 on
// every layout, and Shift+2 is `@` in US and `"` in JIS. Windows already gives the digit.
inline int digitUnderShift (int code) noexcept
{
    switch (code)
    {
        case '!':                           return '1';
        case '@': case '"':                 return '2';
        case '#': case 0xa3: case 0xa7:     return '3';  // £ and § on UK and German layouts
        case '$':                           return '4';
        case '%':                           return '5';
        default:                            return code;
    }
}

inline Press normalise (const juce::KeyPress& key) noexcept
{
    const auto mods = key.getModifiers();
    if (mods.isCommandDown() || mods.isCtrlDown() || mods.isAltDown()) return {};
    if (key.isKeyCode (juce::KeyPress::escapeKey)) return { escapeCode, mods.isShiftDown() };
    auto code = key.getKeyCode();
    if (code >= 'a' && code <= 'z') code += 'A' - 'a';
    return { mods.isShiftDown() ? digitUnderShift (code) : code, mods.isShiftDown() };
}

constexpr bool scopeActive (Scope scope, const Context& context) noexcept
{
    if (context.keysListOpen) return scope == Scope::keysList || scope == Scope::always;
    if (context.blind) return scope == Scope::blind || scope == Scope::always;
    switch (scope)
    {
        case Scope::candidateCompare: return context.candidateCompareAvailable && context.candidateCompareActive;
        case Scope::candidateEntry:   return context.candidateCompareAvailable;
        case Scope::listen:           return context.listen;
        case Scope::reference:        return context.reference;
        case Scope::time:             return context.time;
        case Scope::everywhere:
        case Scope::always:           return true;
        case Scope::keysList:
        case Scope::blind:
        case Scope::focus:            break;
    }
    return false;
}

inline constexpr Scope scopeOrder[] { Scope::keysList, Scope::blind, Scope::candidateCompare, Scope::listen,
                                      Scope::reference, Scope::time, Scope::candidateEntry,
                                      Scope::everywhere, Scope::always };

struct Resolution
{
    bool assigned = false;              // false: the key goes back to the host
    const Binding* binding = nullptr;   // the command, when it can run now
    const char* refusal = "";           // why not, in a few words (English; empty says nothing)
};

// A/B's rows exist before A/B does: until then they are as if unwritten.
constexpr bool usable (const Binding& binding, const Context& context) noexcept
{
    return context.candidateCompareAvailable
        || (binding.scope != Scope::candidateCompare && binding.scope != Scope::candidateEntry);
}

constexpr const char* refusalFor (const Binding& binding, const Context& context) noexcept
{
    if (context.keysListOpen) return "";
    if (context.blind) return "End Blind Compare first";
    if (binding.postOnly && ! context.post) return "Available in POST"; // PRE cannot start what POST must
    if (binding.scope == Scope::blind) return "Start BLIND first";
    switch (binding.scope)
    {
        case Scope::listen:   return "Start LISTEN first";
        case Scope::reference: return "Available in REFERENCE";
        case Scope::time:     return "Available in TIME";
        default:              return "";
    }
}

inline Resolution resolve (Press press, const Context& context) noexcept
{
    const auto matches = [press] (const Binding& binding)
    { return binding.key == press.key && binding.shift == press.shift && binding.scope != Scope::focus; };
    for (auto scope : scopeOrder)
        if (scopeActive (scope, context))
            for (const auto& binding : table::bindings)
                if (binding.scope == scope && matches (binding) && usable (binding, context))
                {
                    if (binding.postOnly && ! context.post)
                        return { true, nullptr, "Available in POST" };
                    return { true, &binding };
                }
    // Assigned, but not now: it says why and goes no further. Esc belongs to the host unless the list
    // is open.
    for (const auto& binding : table::bindings)
        if (matches (binding) && usable (binding, context) && binding.scope != Scope::keysList)
            return { true, nullptr, refusalFor (binding, context) };
    return {};
}

// A held key repeats. One press is one action until that key is up, whatever the modifiers do on the
// way (Q held, then Shift, is still that Q). `raw` is the code the press arrived with: macOS tracks
// Shift+1 as `!`, and as `1` once Shift is up.
class HeldKeys
{
public:
    // True for a new press, false for a repeat of a held key.
    bool press (int key, int raw)
    {
        if (std::any_of (held.begin(), held.end(), [key] (const Held& entry) { return entry.key == key; }))
            return false;
        held.push_back ({ key, raw });
        return true;
    }
    void released()
    {
        held.erase (std::remove_if (held.begin(), held.end(), [] (const Held& entry)
        {
            return ! juce::KeyPress::isKeyCurrentlyDown (entry.key)
                && ! juce::KeyPress::isKeyCurrentlyDown (entry.raw);
        }), held.end());
    }
    // A Windows pre-character callback reports a snapshot, not a native event identity.
    // Only a press we claimed on its down edge can own repeats within the sampled keys.
    // Actual KeyPress repeats still deduplicate via press() above.
    template <typename Down>
    bool claimWindowsKeyDown (bool isKeyDown, bool listening, const Context& context,
                              juce::ModifierKeys modifiers, Down&& down, bool escapeLayer = false,
                              bool winKeyDown = false)
    {
        if (! listening) { clearWindowsKeys(); return false; }
        decltype(windowsDown) current, sampled;
        const auto sample = [&] (int slot, int nativeKey)
        {
            const auto index = static_cast<std::size_t> (slot);
            if (index >= sampled.size() || sampled.test (index)) return;
            sampled.set (index);
            current.set (index, down (nativeKey));
        };
        constexpr auto space = ' ';
        sample (space, juce::KeyPress::spaceKey);
        sample (escapeCode, juce::KeyPress::escapeKey);
        for (const auto& binding : table::bindings)
            sample (binding.key, binding.key);

        const auto downEdges = current & ~windowsDown;
        const auto upEdges = windowsDown & ~current;
        windowsDown = current;
        windowsClaimed &= ~upEdges;
        if (current.none()) { windowsNeedNeutral = false; return false; }
        // JUCE's Windows keyboard modifiers do not describe the logo key.
        // A sampled Windows shortcut must not claim its first ordinary key,
        // and a remaining held key is not a new press when the logo key lifts.
        if (winKeyDown) { retireWindowsRepeat(); return false; }
        if (windowsNeedNeutral) return false;
        const bool previouslyClaimed = (current & windowsClaimed).any();
        if (! isKeyDown)
        {
            if (previouslyClaimed) retireWindowsRepeat();
            return false;
        }
        if (current.count() != 1 || upEdges.any())
        {
            retireWindowsRepeat();
            return false;
        }
        if (current.test (space)) return false;
        const bool repeat = downEdges.none() && previouslyClaimed;
        if (! repeat && downEdges.count() != 1) return false;
        const auto modifierFlags = modifiers.getRawFlags() & juce::ModifierKeys::allKeyboardModifiers;
        const auto keySet = repeat ? current : downEdges;
        if (repeat && (modifierFlags != windowsClaimedModifiers
                       || otherWindowsKeysDown (sampled, down)))
        {
            retireWindowsRepeat();
            return false;
        }
        const auto assigned = [&] (int code)
        {
            return resolve (normalise (juce::KeyPress (code, modifiers, 0)), context).assigned;
        };
        bool used = false;
        if (keySet.test (escapeCode))
            used = escapeLayer || assigned (juce::KeyPress::escapeKey);
        else
            for (const auto& binding : table::bindings)
                if (keySet.test (static_cast<std::size_t> (binding.key)))
                {
                    used = assigned (binding.key);
                    break;
                }
        if (repeat && ! used) retireWindowsRepeat();
        if (! repeat && used)
        {
            // Preserve the initial route, but never authorise repeats from a mixed snapshot.
            if (otherWindowsKeysDown (sampled, down)) retireWindowsRepeat();
            else
            {
                windowsClaimed = keySet;
                windowsClaimedModifiers = modifierFlags;
            }
        }
        return used;
    }
    void clear() noexcept { held.clear(); clearWindowsKeys(); }
    bool empty() const noexcept { return held.empty(); }

private:
    template <typename Down>
    static bool otherWindowsKeysDown (const std::bitset<128>& sampled, Down& down)
    {
        const auto unsampledDown = [&] (int key)
        {
            const auto index = static_cast<std::size_t> (key);
            return (index >= sampled.size() || ! sampled.test (index)) && down (key);
        };
        for (int key = 'A'; key <= 'Z'; ++key) if (unsampledDown (key)) return true;
        for (int key = '0'; key <= '9'; ++key) if (unsampledDown (key)) return true;
        using juce::KeyPress;
        const int others[] {
            KeyPress::F1Key, KeyPress::F2Key, KeyPress::F3Key, KeyPress::F4Key, KeyPress::F5Key,
            KeyPress::F6Key, KeyPress::F7Key, KeyPress::F8Key, KeyPress::F9Key, KeyPress::F10Key,
            KeyPress::F11Key, KeyPress::F12Key, KeyPress::leftKey, KeyPress::rightKey,
            KeyPress::upKey, KeyPress::downKey, KeyPress::returnKey, KeyPress::tabKey,
            KeyPress::backspaceKey, KeyPress::deleteKey, KeyPress::homeKey, KeyPress::endKey,
            KeyPress::pageUpKey, KeyPress::pageDownKey, '-', '=', '[', ']', '\\', ';', '\'', ',', '.', '/', 0x60
        };
        for (const auto key : others) if (unsampledDown (key)) return true;
        return false;
    }
    void retireWindowsRepeat() noexcept { windowsClaimed.reset(); windowsNeedNeutral = true; }
    void clearWindowsKeys() noexcept { windowsDown.reset(); retireWindowsRepeat(); }
    std::bitset<128> windowsDown, windowsClaimed;
    int windowsClaimedModifiers = 0;
    bool windowsNeedNeutral = false;
    struct Held { int key, raw; };
    std::vector<Held> held;
};

// Esc that a host offers to the window before its own command for it, and before any native key
// event (VST3 IPlugView::onKeyDown). A host that is told "not used" may close the plug-in window,
// so an Esc the window used stays the window's for the whole press: its repeats, its release, and
// a native copy of the same press are not given back.
class OfferedEscape
{
public:
    // `deliver` sends the plain press down the window's usual key path and says whether it was used.
    template <typename Deliver>
    bool offered (const juce::KeyPress& key, bool isKeyDown, Deliver&& deliver)
    {
        if (! key.isKeyCode (juce::KeyPress::escapeKey)) return false;
        if (! isKeyDown) return std::exchange (held, false);
        if (held) return true;  // the same press, repeating
        if (key.getModifiers().isAnyModifierKeyDown()) return false;
        return held = deliver (key);
    }
    // A host that also sends the native event: the copy of a press already used here.
    bool nativeCopy (const juce::KeyPress& key) const
    {
        return held && key.isKeyCode (juce::KeyPress::escapeKey) && ! key.getModifiers().isAnyModifierKeyDown();
    }
    void clear() noexcept { held = false; }
    bool holding() const noexcept { return held; }

private:
    bool held = false;
};
}
