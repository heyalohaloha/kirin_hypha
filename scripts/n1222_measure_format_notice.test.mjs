import {readFileSync} from 'node:fs';
import assert from 'node:assert/strict';
import {test} from 'node:test';
const read=p=>readFileSync(new URL('../juce_shell/src/'+p,import.meta.url),'utf8');
test('the current format transition wins only as a Start block, never an automatic rerun',()=>{
 const layout=read('measure/MeasurePlanControlsLayout.h');
 const core=read('measure/MeasureStartRequest.h');
 assert.match(layout,/preferCurrentFormatNotice \(controlBlock.toRawUTF8\(\)\)[\s\S]+if \(status.startsWith/);
 assert.match(core,/generation == signalGeneration[\s\S]+observedNextStartBlock \(automatic\).isEmpty\(\)/);
 assert.match(core,/return onMeasureRequest \(request\)/);
});
test('SOUND abandons incompatible or missing audio; receipt remains necessary for hold or save',()=>{
 const layout=read('HyphaMeasureLive.h'), editor=read('PluginEditorLifecycle.cpp');
 assert.match(layout,/LAYOUT_MISMATCH[\s\S]+Use stereo PRE and POST to compare/);
 assert.match(layout,/soundState == KIRIN_MEASURE_SOUND_READY && sound.count > 0/);
 assert.match(editor,/accepted \? token : 0/);
});
