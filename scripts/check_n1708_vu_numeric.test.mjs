import assert from 'node:assert/strict';
import { test } from 'node:test';
import { readFileSync } from 'node:fs';
const read = p => readFileSync(new URL('../'+p, import.meta.url),'utf8');
test('numeric hold is isolated from the live needle; peak emphasis follows the shown number',()=>{
 const vu=read('juce_shell/src/HyphaObservatoryVu.cpp');
 const paint=read('juce_shell/src/HyphaHybridVuPainter.cpp');
 const cache=read('juce_shell/src/HyphaVuLayerCache.h');
 const poll=read('juce_shell/src/HyphaSessionCoverage.cpp');
 assert.match(vu,/vuNumericReadout.setInterval \(500.0\)/);
 assert.match(vu,/needleNormalized \(hybrid_vu::needleDbfs \(vuAnimator->position/);
 assert.match(paint,/truePeak > truePeakEmphasisThresholdDbtp/); // the colour follows the shown number
 assert.match(paint,/numbers.true_peak/);
 assert.match(cache,/numericChanged \|\| captionChanged/);
 assert.match(poll,/vuNumericReadout.takeDue/);
});
