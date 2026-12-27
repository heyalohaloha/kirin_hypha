import {test} from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
const p=n=>readFileSync(new URL('../juce_shell/src/'+n,import.meta.url),'utf8');
// PRE learns that the POST beside it speaks another bridge version; the POST never hears of that PRE.
// Source check only: two real bundles of different versions are not loaded here.
test('PRE keeps the bridge mismatch and shows the reopen words; the bridge is still refused',()=>{
 assert.match(p('signal/ProductEndpoint.cpp'),/bridgeMismatch\.store \(module->api != nullptr && ! valid \(module->api\)\);\s*if \(! valid \(module->api\)\) \{ admission_diag::reject \("ABI"\); return \{\}; \}/);
 assert.match(p('PluginEditorMeter.cpp'),/peerBridgeMismatch\(\)\s*\? juce::String \("Reopen DAW: PRE\/POST version mismatch"\)/);
 assert.match(p('HyphaJapaneseMeasureStops.cpp'),/"Reopen DAW: PRE\/POST version mismatch"/);
});
