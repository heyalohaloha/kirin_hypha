#pragma once
#include "../src/HyphaShortcutRouter.h"

#include <algorithm>
#include <initializer_list>
#include <string>

namespace hypha::tests::shortcut_windows_space_test
{
template <typename Require>
void verify (Require&& require)
{
    using juce::KeyPress;
    shortcuts::HeldKeys held;
    shortcuts::Context context {};
    const auto claim = [&] (bool isKeyDown, bool listening, bool v, bool space,
                            bool escape = false, bool escapeLayer = false, bool q = false)
    {
        return held.claimWindowsKeyDown (isKeyDown, listening, context, juce::ModifierKeys(),
            [=] (int key) { return (key == 'V' && v) || (key == 'Q' && q)
                || (key == KeyPress::spaceKey && space) || (key == KeyPress::escapeKey && escape); },
            escapeLayer);
    };
    const auto observe = [&] (bool isKeyDown, bool listening, std::initializer_list<int> keys,
                              bool escapeLayer = false, juce::ModifierKeys modifiers = {}, bool winKeyDown = false)
    {
        return held.claimWindowsKeyDown (isKeyDown, listening, context, modifiers,
            [keys] (int key) { return std::find (keys.begin(), keys.end(), key) != keys.end(); }, escapeLayer, winKeyDown);
    };
    std::string failures;
    const auto check = [&] (bool okay, const char* label)
    {
        if (! okay) failures += std::string ("\n") + label;
    };
    check (claim (true, true, true, false), "single new V is routed");
    int repeatClaims = 0;
    int vActions = held.press ('V', 'V') ? 1 : 0;
    for (int repeat = 0; repeat < 5; ++repeat)
    {
        if (claim (true, true, true, false)) ++repeatClaims;
        if (held.press ('V', 'V')) ++vActions;
    }
    check (repeatClaims == 5, "all five observations of a previously claimed lone V stay with the editor");
    check (vActions == 1, "real V repeats still deduplicate at keyPressed");
    check (! observe (true, true, { 'V' }, false, juce::ModifierKeys (juce::ModifierKeys::ctrlModifier)),
           "held V falls back to the host when the current modifiers make it unassigned");
    check (! claim (true, true, true, true), "V then Space edge stays with host");
    check (! claim (true, true, true, true), "a Space repeat can share the V+Space observation");
    check (! claim (false, true, true, false), "Space release is not claimed");
    check (! claim (true, true, true, false), "after Space release the remaining V is not proof of a new event");
    check (! claim (false, true, false, false), "neutral observation is not claimed");
    check (observe (true, true, { 'V' }), "fresh V down after release is claimed");
    check (! observe (true, true, { 'V', 'Y' }), "an unassigned Y edge alongside held V belongs to the host");
    check (! observe (true, true, { 'V', 'Y' }), "held unassigned Y plus V must not be interpreted as lone V");
    check (! observe (false, true, { 'V' }), "unassigned Y release belongs to the host");
    check (! observe (true, true, { 'V' }), "remaining V after a mixed observation needs a new unambiguous down");
    check (! observe (false, true, {}), "V release resets the claimed key");
    check (! observe (true, true, { 'Y' }) && ! observe (true, true, { 'Y' }),
           "unassigned Y enters and repeats in the host");
    check (! observe (false, true, {}), "unassigned Y release remains with the host");
    check (observe (true, true, { 'V', 'Y' }), "the legacy first assignment is unchanged for an unsampled initial chord");
    check (! observe (true, true, { 'V', 'Y' }), "an initially mixed snapshot cannot authorise a repeat");
    check (! observe (false, true, {}), "neutral resets the mixed snapshot");
    const juce::ModifierKeys shift (juce::ModifierKeys::shiftModifier);
    check (observe (true, true, { 'V' }), "V claims before Shift changes");
    check (! observe (true, true, { 'V' }, false, shift), "Shift pressed during V belongs to the host");
    check (! observe (true, true, { 'V' }, false, shift), "repeats with changed Shift go to the host");
    check (! observe (true, true, { 'V' }), "restoring Shift cannot reclaim V before neutral");
    check (! observe (false, true, {}), "V-up clears the Shift cancellation");
    check (observe (true, true, { 'V' }, false, shift), "a new shifted V remains assigned");
    check (observe (true, true, { 'V' }, false, shift), "unchanged Shift allows a claimed V repeat");
    check (! observe (false, true, {}), "shifted V-up is not claimed");
    check (observe (true, true, { 'V' }), "V claims before the separate Windows flag changes");
    check (! observe (true, true, { 'V' }, false, {}, true), "Windows logo key pressed during V belongs to the host");
    check (! observe (true, true, { 'V' }), "restoring the Windows flag cannot reclaim V before neutral");
    check (! observe (false, true, {}), "V-up clears the Windows key cancellation");
    check (! observe (true, true, { 'V' }, false, {}, true), "fresh Windows+V belongs to the OS");
    check (! observe (true, true, { 'V' }, false, {}, true), "held Windows+V remains the OS's");
    check (! observe (true, true, { 'V' }), "lifting logo while V is still held cannot create a fresh press");
    check (! observe (false, true, {}), "V-up clears the initial logo chord");
    check (! observe (true, true, { KeyPress::escapeKey }, true, {}, true),
           "the editor Escape layer cannot claim a logo chord");
    check (! observe (false, true, {}), "neutral clears the Escape chord");
    check (observe (true, true, { KeyPress::escapeKey }, true), "plain Escape still closes the editor layer");
    check (! observe (false, true, {}), "plain Escape neutral");
    for (const auto extra : { KeyPress::F5Key, KeyPress::rightKey })
    {
        check (observe (true, true, { 'V' }), "V claims before an extended key is held");
        check (! observe (true, true, { 'V', extra }), "held V with sampled F5 or arrow belongs to the host");
        check (! observe (false, true, { 'V' }), "extended key-up is not claimed");
        check (! observe (true, true, { 'V' }), "extended key-up cannot restore repeat ownership");
        check (! observe (false, true, {}), "neutral after the extended key is not claimed");
    }
    context.post = true;
    check (! observe (true, true, { 'W' }), "unavailable unshifted W starts in the host");
    context.candidateCompareAvailable = true;
    check (! observe (true, true, { 'W' }), "a new context does not claim a press that began in the host");
    check (! observe (false, true, {}), "release clears a host-owned press");
    check (observe (true, true, { 'W' }), "a fresh W is assigned in the eligible context");
    check (observe (true, true, { 'W' }), "an assigned W repeat stays assigned in the same context");
    context.candidateCompareAvailable = false;
    check (! observe (true, true, { 'W' }), "a held editor-owned W is not claimed in an ineligible context");
    context.candidateCompareAvailable = true;
    check (! observe (true, true, { 'W' }), "restoring a context cannot reclaim W before neutral");
    context.candidateCompareAvailable = false;
    check (! observe (false, true, {}), "W key-up is not claimed");
    context.post = false;
    check (! claim (true, true, false, true), "single Space belongs to host");
    check (! claim (true, true, true, true), "Space then V cannot exclude reordered Space");
    check (! claim (true, true, true, true), "held Space plus V repeat remains ambiguous pre-character");
    check (! claim (false, true, false, false), "neutral resets ambiguous keys");
    check (! claim (true, true, true, true, false, false, true), "simultaneous new Space and assignments prefer host");
    check (! claim (false, true, false, false), "keyup returns to host after simultaneous input");
    check (! claim (true, true, true, false, false, false, true), "multiple new assignments cannot identify the event");
    check (! claim (false, true, false, false), "clear ambiguous assignments on neutral observation");
    check (claim (true, true, false, false, true, true), "new unambiguous Escape belongs to the editor layer");
    check (claim (true, true, false, false, true, true), "held Escape still belongs to its editor layer");
    check (! claim (true, true, false, true, true, true), "held Escape cannot consume Space with an editor layer");
    check (! claim (true, true, false, true, true, true), "SAVE IMAGE or Match layer cannot consume Space repeat");
    check (! claim (false, true, false, false), "clear editor-layer chord");
    check (! claim (true, true, false, false, true), "Escape with no editor layer remains host's");
    check (! claim (true, false, true, false, true, true), "IME/inactive pre-character input never claims");
    check (! claim (true, true, true, false), "leaving IME cannot invent an edge from an already held key");
    check (! claim (false, true, false, false), "neutral ends IME reset conservatively");
    check (claim (true, true, true, false), "new V after neutral is routed again");
    held.clear();
    check (! claim (true, true, true, false), "focus reset does not promote a key held before focus");
    check (! claim (false, true, false, false), "neutral after focus restoration is observed");
    check (claim (true, true, true, false), "fresh V after focus restoration and neutral is routed");
    // This is the specified sampled-key model, not native event identity or unsampled media keys.
    require (failures.empty(), "Windows sampled pre-character key routing:" + failures);
}
}
