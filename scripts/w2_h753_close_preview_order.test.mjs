import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import test from 'node:test';
const file=readFileSync(new URL('../juce_shell/src/app_compare/PostAppWinProductOwner.h',import.meta.url),'utf8');
const destructor=file.match(/~PostAppWinProductOwner\(\) override\s*\{([^}]+)\}/)?.[1];
test('Windows APP selects ordinary A and cancels capture before every possible join',()=>{
 assert.ok(destructor);
 const cancel=destructor.indexOf('cancel.store (true)');
 const ordinary=destructor.indexOf('route.select (false)');
 assert.ok(cancel>=0 && ordinary>cancel);
 for(const worker of ['previewWorker','worker','recovery']) {
   const wait=destructor.indexOf(`${worker}.join()`);
   assert.ok(wait>ordinary, `${worker} join precedes ordinary A selection`);
 }
 assert.match(destructor,/route.stop\(\);\s+route.releaseMatchInputQuiescent\(\);/);
});
