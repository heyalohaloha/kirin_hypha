import test from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
const src=p=>readFileSync(new URL('../juce_shell/src/'+p,import.meta.url),'utf8');
const paint = src('HyphaReferenceAppEntry.h');
const route = src('HyphaReferenceAppEntryMenu.h');
const choices = src('HyphaCompareMenuItems.h');

test('a visible name describes the enabled control before AND after a successful match',()=>{
    const morePaint = paint.slice(paint.indexOf('if (side == 2)'),paint.indexOf('if (locked)',paint.indexOf('if (side == 2)')));
    const text = src('HyphaReferenceAppButtonText.h');
    const menu = text.slice(text.indexOf('if (side == 2)'), text.indexOf('const bool locked'));
    assert.match(menu,/title = i18n::tr \("Compare menu"\);[\s\S]*RailCaption result \{ title,[\s\S]*return result;/);
    const fit = text.slice(text.indexOf('bool menuLineFits'), text.indexOf('void refreshRailTypography'));
    assert.match(fit,/if \(more\.getWidth\(\) < 46\) return false;/);
    assert.match(fit,/return railLineFits \(caption\.name,[^;]*&& railLineFits \(caption\.second,/);
    assert.match(text,/rawRailCaption \(2\) \};[\s\S]*railInput = railText = input;[\s\S]*const auto floor = app_rail::minimumForWidth \(getWidth\(\)\);[\s\S]*menuCaptionShown = menuLineFits \(railText\[2\], floor\);/);
    assert.match(morePaint,/caption = row\.railText\[2\];\s*if \(row\.menuCaptionShown\)[\s\S]*paintRailLine \(g, caption\.name,[\s\S]*paintRailLine \(g, caption\.second,/);
    assert.doesNotMatch(menu + fit + morePaint,/matchPercent|mayRematch/);
    assert.match(morePaint,/juce::Path marker;[\s\S]*g\.fillPath \(marker\);/);
    assert.match(paint,/more\.setEnabled \(active\(\)\);/);
    assert.match(paint,/more\.setButtonText \(menuTitle\);\s*more\.setTitle \(menuTitle\);/);
    assert.match(paint,/more\.onClick = \[this\] \{ menu\(\); \};/);
});

test('same-app rematch does not reopen a picker; TRACK can still end the current comparison',()=>{
    const acts = src('app_compare/PostAppInPlaceMatch.h');
    assert.match(choices,/items\.addItem \(4, hypha::i18n::tr \("Match levels"\), mayRematch\)/);
    assert.match(choices,/items\.addItem \(1, hypha::i18n::tr \("Choose another app"\), mayChoose\)/);
    assert.match(route,/generation = state\.generation, pid = state\.selectedPid/);
    assert.match(route,/compareMenuAction \(owner->state, item, generation, pid\)/);
    const rematch = route.slice(route.indexOf('case Menu::matchCurrent:'),route.indexOf('case Menu::chooseDifferent:'));
    assert.match(rematch,/requestInPlaceMatch \(generation, pid\)/);
    assert.doesNotMatch(rematch,/Action::change|Action::choose/);
    assert.match(route,/case Menu::chooseDifferent: owner->send \(Action::change\)/);
    assert.match(route,/case Menu::end: owner->send \(Action::stop\)/);
    assert.match(acts,/! shownGeneration \|\| current\.generation != shownGeneration[\s\S]*?if \(item == 2\) return CompareMenuAction::end;[\s\S]*?if \(! current\.twoMix/);
    assert.match(acts,/item == 4 && current\.selectedPid == shownPid && offersInPlaceMatch \(current\)/);
    assert.match(acts,/matchPercent == 100[\s\S]*?appFrameReceived && view\.appSignal && ! view\.rematchQueued && ! view\.rematchWaitsForDaw && ! view\.rematchMeasuring\s+&& ! showsAppReturnPending/);
    // The worker may free the queue at any time: a press reads a flag, never the queue.
    assert.doesNotMatch(src('app_compare/AppCompareRefExistingMatch.h'),/matchQueue/);
    assert.doesNotMatch(acts,/view\.dawSignal/,'one quiet DAW block does not withdraw matching again');
});

test('visible APP recovery separates local playback, Windows output and app closure', () => {
    const status = src('HyphaReferenceAppEntryPaint.h');
    const actions = status.slice(status.indexOf('if (state.phase == Phase::unavailable)'), status.indexOf('if (state.phase == Phase::recovering'));
    assert.match(actions, /case Reason::windowsOutputInvalidated: return "Windows audio route changed"/);
    assert.match(actions, /Reason::closed \? "Reopen the app, then choose again and match levels."/);
    assert.match(actions, /Reason::windowsOutputInvalidated \? "Check app output, then press APP."/);
    assert.match(actions, /if \(why == Reason::captureUnavailable\) return message \(app.getTooltip\(\)\);/);
    assert.match(paint, /case Reason::captureUnavailable:[\s\S]*Cannot receive app audio\. Its format may be unsupported\. Check playback or choose another app with APP\./);
    assert.doesNotMatch(actions, /Reason::captureUnavailable \? "Play the app here, then press APP."/);
    assert.ok(actions.indexOf('if (returningToDaw())') < actions.indexOf('Check app output, then press APP.'));
    assert.ok(actions.indexOf('if (! app_compare::appCaptureOsSupported())') < actions.indexOf('Check app output, then press APP.'));
    assert.match(actions, /Reason::protectedAudio: return "Protected audio"/);
    assert.match(actions, /Reason::permission: return "Capture permission denied"/);
    const ja = src('HyphaJapaneseReference.cpp');
    for (const key of ['Windows audio route changed', 'Check app output, then press APP.', 'Cannot receive app audio. Its format may be unsupported. Check playback or choose another app with APP.'])
        assert.ok(ja.includes('{ "' + key + '", u8"'));
});
