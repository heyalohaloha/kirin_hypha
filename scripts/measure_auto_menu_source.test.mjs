import test from 'node:test';
import { readFileSync } from 'node:fs';
import assert from 'node:assert/strict';
const source = p => readFileSync(new URL('../juce_shell/src/' + p, import.meta.url), 'utf8');
const menu = source('PluginEditorOperations.cpp');
const actions = source('measure/MeasureStartRequest.h');
const ja = source('HyphaJapaneseObservatory.cpp');
const asyncRoute = menu.slice(menu.indexOf('if (route == MenuRoute::measureAuto)'), menu.indexOf('if (route == MenuRoute::save)'));
assert.match(menu, /#if ! defined \(KIRIN_HYPHA_U07Q\)\s+\{ measureAutoMenuAction, measureAutoMenuAction, MenuRoute::measureAuto \}/);
assert.match(menu, /canRequestProductStart \(\s*true, processorRef.signalUserGeneration\(\), observatoryView.measureFileModeGeneration\(\)\)/);
for (const term of ['safe->isPost', 'safe->isVisible()', 'safe->isShowing()', '! safe->informationBlockedByBlind()', 'safe->observatoryView.autoPresented()', 'requestProductStart (true, signalGeneration, saveModeGeneration)'])
    assert.ok(asyncRoute.includes(term), term);
assert.doesNotMatch(asyncRoute, /handleSignalUserAction|requestSignal|chooseMeasureResultFile/);
assert.match(actions, /generation == signalGeneration\s*&& revision == measureFileModeRevision/);
assert.match(actions, /offerMature \(automatic\)/);
assert.match(actions, /if \(! canRequestProductStart \(automatic, generation, revision\)\)\s*\{[\s\S]{0,180}return false;/);
for (const term of ['Start AUTO measurement', 'AUTO state changed. Wait for Start and try again.'])
    assert.ok(ja.includes(`{ "${term}", u8"`), term);

test('AUTO menu reads the current passive or bound diagnostic rather than looping back to the panel', () => {
  assert.match(menu, /signalProductTransientBlock\(\)[\s\S]{0,185}stoppedMeasurePreparationFeedback\(\)/);
  assert.match(menu, /addItem \(measureAutoMenuAction, ready \?[\s\S]{0,240}why\.upToFirstOccurrenceOf/);
  assert.doesNotMatch(menu, /See the AUTO panel/);
});

test('version-compatible bypass name/default does not become a restored MEASURE action',()=>{
 const project=readFileSync(new URL('../juce_shell/src/PluginProcessor.cpp',import.meta.url),'utf8');
 const state=readFileSync(new URL('../juce_shell/src/PluginProcessorState.cpp',import.meta.url),'utf8');
 assert.match(project,/addParameter \(bypassParam = new CanonicalBypassParameter \(\{ "bypass", 1 \}, "Bypass", false\)\)/);
 assert.match(state,/getStringAttribute \("vst3_bypass"\)/);
 assert.match(state,/getBoolAttribute \("live_listen_pre", false\)/);
 assert.match(state,/savedInt \("display_state_version", 0\)/);
 assert.match(state,/state_restore::savedInteger \(xml->getStringAttribute \(key\).toStdString\(\)\).value_or \(fallback\)/);
});
