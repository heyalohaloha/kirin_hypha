import test from 'node:test';import assert from 'node:assert/strict';import {readFileSync} from 'node:fs';
const read=p=>readFileSync(new URL('../'+p,import.meta.url),'utf8');
test('C preparation claims are scoped to explicit C intent and reset on accepted APP actions or editor/restore change',()=>{
 const editor=read('juce_shell/src/PluginEditorReference.cpp'),intent=read('juce_shell/src/HyphaReferenceGuideIntent.h');
 assert.match(intent,/editor != editor_ \|\| restore != restore_ \|\| editor == 0/);
 assert.match(intent,/requested_ = editor != 0 && slot == 2/);
 assert.match(editor,/referenceGuideIntent.choose \(2, intent.referenceEditorEpoch, intent.referenceRestoreEpoch\)/);
 assert.match(editor,/referenceAppPickerGuide.accepted \(action\); referenceGuideIntent.clear\(\)/);
 assert.match(editor,/noteAcceptedRematchForDisplay \(generation, pid\); referenceGuideIntent.clear\(\)/);
 assert.match(editor,/state.checkGuideRequested = referenceGuideIntent.checkRequested/);
});
test('C overlay, passive rows and status cannot override APP or default A',()=>{
 const guide=read('juce_shell/src/HyphaReferenceGuide.cpp'),stall=read('juce_shell/src/HyphaReferenceStallNotice.h'),status=read('juce_shell/src/HyphaReferenceStatusModel.cpp'),roles=read('juce_shell/src/PluginEditorReferenceRoles.cpp');
 assert.match(stall,/slot == 2 && ! state.checkGuideRequested && state.audibleComparisonSlot != 2\) return \{\};/);
 assert.match(guide,/result.suppressPreparationRows = true;[\s\S]*state.appComparisonOwnsGuide/);
 assert.match(guide,/if \(shown.suppressPreparationRows\) return fit/);
 assert.match(status,/! state.checkGuideRequested[\s\S]*Follow the comparison status first/);
 assert.match(roles,/watchedSlot == 2 && ! state.checkGuideRequested[\s\S]*referencePreparationWatch = \{\}/);
});
test('rematch refusal does not call the current measurement first',()=>{
 assert.doesNotMatch(read('juce_shell/src/HyphaReferenceAppChoose.h'),/The first level match is still running/);
 assert.match(read('juce_shell/src/HyphaReferenceAppChoose.h'),/return app_compare::matchRunningKey \(state\);/);
 assert.match(read('juce_shell/src/app_compare/AppMatchStatusCopy.h'),/The level match is still running/);
});
