import assert from 'node:assert/strict'
import fs from 'node:fs'
import {test} from 'node:test'
const read = p => fs.readFileSync(new URL('../' + p, import.meta.url), 'utf8')
test('visible shared TIME and Reference labels keep the contract case of ms and Hz',()=>{
 assert.match(read('juce_shell/src/HyphaCaptureHistoryPainter.cpp'),/"400 ms \/ CONTENT END "/)
 assert.match(read('juce_shell/src/HyphaReferenceVersionPage.cpp'),/" \/ 20-250 Hz"/)
})
test('manual examples match the existing shared EN/JA dB units',()=>{
 assert.match(read('juce_shell/src/HyphaJapaneseReferenceAbcv.cpp'),/300-400 Hz・3-4 kHzに対する1 kHz/)
 const doc=read('docs/manual/reference.md')
 assert.match(doc,/2\.0 dB UNDER A/)
 assert.match(doc,/2\.4 dB UNDER A/)
 assert.match(doc,/LOWER A 8\.0 dB/)
 const labels=read('juce_shell/src/HyphaJapaneseReferenceAbcv.cpp')
 assert.match(labels,/%1 dB UNDER A \(LEVEL MATCH LIMIT\).*%1 dB小さい/)
 assert.match(read('juce_shell/src/HyphaReferenceStatusModel.cpp'),/" dB UNDER A \(PEAK LIMIT\)"/)
 assert.match(read('juce_shell/src/HyphaReferenceNotices.h'),/"LOWER A "[\s\S]*?\+ " dB"/)
})
