import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {test} from 'node:test';
const read = p => readFileSync(new URL('../juce_shell/src/'+p,import.meta.url),'utf8');
test('the actual MENU passes the displayed scope and listed value, not the currently remembered number', ()=>{
 const e=read('PluginEditorOperations.cpp');
 assert.match(e,/operationsMenu \(bufferOffer\);[^]+menu\.showMenuAsync[^]+MenuRoute::deviceBuffer[^]+bufferOffer\.remembered[^]+restoreOrPairTicket\(\)[^]+confirmDeviceBuffer \(frames, bufferOffer\)/);
});
test('revalidation uses a fresh observed preparation and existing eligibility; confirmation is not Start', ()=>{
 const p=read('signal/ProductConfirmedBufferController.h');
 assert.match(p,/kirin_hypha_product_family_open_v1[^]+h\.clockEpoch && confirmedBufferRequest/);
 assert.match(p,/passiveBlocks\.read \(h, now\)[^]+stillOffered \(offer\.scope, h\.prepare, h\.rate, h\.wrapper[^]+opConfirm/);
 assert.doesNotMatch(p,/requestProductStart|handleSignalUserAction/);
 // A busy lock is not a withdrawn confirmation: the grace of ProductEvidenceGrace.h must see it.
 assert.match(p,/if \(! guard\.isLocked\(\)\) \{ signalReadBusy = true; return false; \}/);
 // The periodic read runs just before a choice; its 20 ms pause must not refuse opConfirm.
 assert.match(read('signal/ProductEndpoint.cpp'),/if \(! module && op == confirmed_buffer::opRead\)\s*\{\s*if \(confirmedModuleAttempt/);
});
