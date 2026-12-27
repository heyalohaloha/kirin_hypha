import {readSplitSource} from './h830/read_split_source.mjs';
import test from 'node:test';import assert from 'node:assert/strict';import fs from 'node:fs';import path from 'node:path';
const r=process.env.W2_ROOT||process.cwd(), read=f=>readSplitSource(path.join(r,'juce_shell/src',f),'utf8');
test('repair requires unique new candidate, current exact paired old absent, no restore or output owner',()=>{
 const s=read('PluginProcessorPairRepair.h');
 assert.match(s,/missingPairRepairOffer\(\) const[\s\S]*?authority.restoring\(\)[\s\S]*?isHostRecording\(\) \|\| isRecording\(\) \|\| outputStates\(\) != 0/);
 assert.match(s,/old.isEmpty\(\) \|\| pairStatus\(\) != KIRIN_PAIR_STATUS_PAIRED/);
 assert.match(read("HyphaMissingPairRepairChoice.h"),/candidates.size\(\) >= 32 \|\| claims >= 32/);
 assert.match(read("HyphaMissingPairRepairChoice.h"),/c.instanceId == old \|\| c.instanceId == Id\{\}\) return \{\}/);
 assert.match(read("HyphaMissingPairRepairChoice.h"),/if \(result\) return \{\}/);
 assert.match(s,/repairMissingPair[\s\S]*?missingPairRepairOffer\(\)[\s\S]*?\*current == expected[\s\S]*?applyPairCandidate \(current->newId, current->name, false\)/);
});
test('two stable offers, one explicit action and no hidden/Blind UI',()=>{
 const s=read('PluginEditorMissingPairRepair.h'),e=read('PluginEditor.cpp');
 assert.match(s,/nextMissingPairRepairPoll = now \+ 1.0[\s\S]*?\*next == \*missingPairRepairPending/);
 assert.match(e,/feedbackStrip.onAction = \[this\] \{ handleFooterAction\(\); \}/);
 assert.match(s,/handleFooterAction\(\)[\s\S]*?repairActionVisible\(\)[\s\S]*?! informationBlockedByBlind\(\) && processorRef.repairMissingPair \(\*expected\)/);
 assert.match(e,/feedbackStrip.setRepairActionVisible\(\)/);
 assert.match(read('HyphaJapaneseObservatory.cpp'),/新しいPREに接続/);
});
