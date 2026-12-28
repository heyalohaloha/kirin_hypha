import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
test('record a lost saved PRE before erasing identifiers, without adopting a name',()=>{
 const all=readFileSync(new URL('../juce_shell/src/PluginProcessorPairing.cpp',import.meta.url),'utf8');
 const fn=all.slice(all.indexOf('void KirinHyphaProcessorBase::restorePersistedPairUnderHandleLock()')).split('\n}')[0];
 const retained=fn.indexOf('legacyPairReplaced.store (true');assert.ok(retained>fn.indexOf('return;'));
 assert.ok(retained<fn.indexOf('persistPairName.clear()'));
 assert.match(fn,/role == Role::Post && ! automaticPair.disconnected/);
 assert.match(fn,/kirin_hypha_set_pair_target \(hyphaHandle, ""\)/);
});

test('restored LISTEN is remembered as a choice; MEASURE view and size do not become live actions',()=>{
 const source=readFileSync(new URL('../juce_shell/src/PluginProcessorState.cpp',import.meta.url),'utf8');
 assert.match(source,/getBoolAttribute \("live_listen_pre", false\)/);
 assert.match(source,/listenPre.store \(restoredListenPre, std::memory_order_release\); \/\/ remembered only/);
 assert.match(source,/savedInt \("display_state_version", 0\)/);
 assert.match(source,/state_restore::savedInteger \(xml->getStringAttribute \(key\).toStdString\(\)\).value_or \(fallback\)/);
 assert.match(source,/savedInt \("observatory_width", preset.width\)/);
 assert.doesNotMatch(source,/restoredListenPre[^\n]*(?:startLive|startCandidate|requestSignal)/);
});

test('retired user-facing Keep exports are not called by normal PRE/POST glue',()=>{
 for(const f of ['PluginProcessor.cpp','PluginProcessorPairing.cpp','PluginProcessorService.cpp','PluginEditorOperations.cpp','ProcessorAudioCallback.h']) {
  const s=readFileSync(new URL('../juce_shell/src/'+f,import.meta.url),'utf8');
  assert.doesNotMatch(s,/\bkirin_hypha_(?:keep|keep_all|keep_phase|keep_all_stage|keep_all_resume)\s*\(/,f);
 }
});
