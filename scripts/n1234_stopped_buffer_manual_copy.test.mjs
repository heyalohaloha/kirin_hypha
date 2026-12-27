import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {test} from 'node:test';
const read=p=>readFileSync(new URL('../'+p,import.meta.url),'utf8');
test('both guides name every current menu/message literally',()=>{
 const tool=read('juce_shell/src/PluginEditorOperations.cpp')+read('juce_shell/src/PluginEditorDeviceBufferSizes.h');
 const i18n=read('juce_shell/src/HyphaJapaneseObservatory.cpp');
 const en=read('docs/manual/measure_stopped.md'), ja=read('docs/manual/measure_stopped.ja.md');
 const english= ['Device buffer for AUTO and SIGNAL','Choose the buffer size set in the DAW audio settings.','Confirm the last choice',
 'Could not confirm the device buffer. Keep the DAW stopped and active, then choose again.'];
 const rows=[...i18n.matchAll(/\{\s*"([^"]+)",\s*u8"([^"]+)"\s*\}/g)];
 for(const copy of english) {
   assert.ok(tool.includes(copy)); assert.ok(en.includes(copy));
   const pair=rows.find(x=>x[1]===copy);
   assert.ok(pair&&ja.includes(pair[2]));
 }
});
test('both release languages are conditional and distinguish confirmation from starting',()=>{
 const release=read('docs/release/1.1.60-notes-draft.md');
 assert.match(release,/出た場合は[^。\n]+。バッファを確定しても測定は始まりません。/);
 assert.match(release,/If \*\*Device buffer for AUTO and SIGNAL\*\* is available[^.\n]+\. Confirming the device buffer does not start measurement\./);
});
