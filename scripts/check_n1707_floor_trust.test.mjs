import test from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
const read=p=>readFileSync(new URL('../'+p,import.meta.url),'utf8');
test('FREQ labels weak or missing bands only from the same trust facts used by hover',()=>{
 const chrome=read('juce_shell/src/HyphaSpectrumChromePainter.cpp');
 assert.ok(chrome.includes('Weak or missing bands') && chrome.includes('state.readoutDeltaValid[i] != 0u'));
 assert.ok(chrome.includes('shownWidth (g.getCurrentFont(), note) <= room.getWidth()'));
 const diff=read('crates/kirin_measure/src/spectrum_difference.rs');
 assert.ok(diff.includes('display_db[index] = raw_db[index] * confidence'));
 assert.ok(diff.includes('shape_valid[index] = true'));
 const base=read('crates/kirin_measure/src/spectrum.rs');
 assert.ok(base.includes('SPECTRUM_DISPLAY_FLOOR_START_DBFS: f32 = -120.0') && base.includes('SPECTRUM_DISPLAY_FLOOR_END_DBFS: f32 = -96.0'));
});
