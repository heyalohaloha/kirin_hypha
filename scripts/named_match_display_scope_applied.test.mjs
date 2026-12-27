import assert from 'node:assert/strict';
import fs from 'node:fs';
import {test} from 'node:test';
const source = name => fs.readFileSync(new URL('../juce_shell/src/' + name, import.meta.url), 'utf8');

test('named Last4 detail requires valid current playback on both sides of the ordinary result transfer', () => {
    const x = source('PluginProcessorLiveMatchRequest.cpp');
    assert.match(x, /namedProof = measured\.failure == MatchFailure::notEnoughSignal && measured\.generationBound\s*&& ! candidateCompareActive\(\) && activelyProcessingPlayback\(\)/);
    assert.match(x, /!plan\.signalHintGeneration \|\| plan\.signalHintGeneration != state\.sessionGeneration\s*\|\| candidateCompareActive\(\) \|\| ! activelyProcessingPlayback\(\)\)\s*plan\.signalHint = hypha::live_compare::SignalHint::unknown/);
    assert.match(source('live_compare/LiveCompareMatch.cpp'), /historyStillValid \(view, postStart\)[\s\S]*?finiteSignalHint \(pre\.data\(\), post\.data\(\), pre\.size\(\)\)[\s\S]*?historyStillValid \(view, postStart\)/);
});
test('match failure begins as generic scoped feedback; the independent host footer owns the recovery wording', () => {
    const x = source('PluginEditorLiveCompare.cpp');
    assert.match(x, /takeLiveCompareMatch \(pendingPlan, applied\)[\s\S]*?NamedMatchToastScope signalScope \{\s*pendingPlan\.signalHintGeneration, openingRun, pendingPlan\.signalHint \}[\s\S]*?showRefusal \("MATCH failed\. Retry MATCH", signalScope\)/);
    assert.match(x, /comparisonTransportCopy \(\s*presentation\.action == hypha::live_compare_ui::RecoveryAction::play, transport\)/);
    assert.match(x, /footer\.recoveryHelp = transportCopy\.title \? transportCopy\.title : presentation\.instruction/);
    assert.doesNotMatch(source('HyphaUnconfirmedTransportNotice.h'), /signalHint|finiteSignalHint|MatchFailure/);
});
test('only contemporaneous named detail is shown; uncertainty cannot re-promote a prior toast', () => {
    const model = source('HyphaNamedMatchToastScope.h');
    assert.match(model, /! sameNamedSession \|\| proof\.generation != generation \|\| before != after \|\| proof\.run != after\s*\|\| transport == DisplayTransport::offline \|\| timingPreparing\) return NamedMatchToastView::retire/);
    assert.match(model, /! proof\.detailStillCurrent \|\| transport != DisplayTransport::playing\) return NamedMatchToastView::generic/);
    const x = source('PluginEditorFeedback.cpp');
    assert.match(x, /namedMatchToastView \(namedMatchToastScope, visible, latest\.sessionGeneration, before, after, transport, timingPreparing\)/);
    assert.match(x, /if \(view == NamedMatchToastView::detailed\)\s*return hypha::live_compare::namedSignalNotice \(namedMatchToastScope\.hint\)/);
    assert.match(x, /if \(view == NamedMatchToastView::retire\)\s*\{ namedMatchToastScope = \{\}; toastUntil = 0\.; toastText\.clear\(\); \}\s*else namedMatchToastScope\.detailStillCurrent = false/);
});
