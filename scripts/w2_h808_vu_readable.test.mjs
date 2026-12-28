import test from 'node:test';import assert from 'node:assert/strict';import {readFileSync} from 'node:fs';
const read=p=>readFileSync(new URL('../'+p,import.meta.url),'utf8');
test('stable VU number update at 500 ms, independent actual needle animator position',()=>{
 const vu=read('juce_shell/src/HyphaObservatoryVu.cpp'),paint=read('juce_shell/src/HyphaHybridVuPainter.cpp');
 assert.match(vu,/vuNumericReadout.setInterval \(500.0\)/);
 assert.match(vu,/vuAnimator->position \(0\)/);assert.match(vu,/vuAnimator->position \(1\)/);
 assert.match(paint,/display_number::fixedAscii \(value, 1\)/);
 assert.match(paint,/drawTabularText[\s\S]*centredRight/);
});
test('paint shows a single mono needle and uses distinct right finish without changing geometry',()=>{
 const paint=read('juce_shell/src/HyphaHybridVuPainter.cpp'),needle=read('juce_shell/src/HyphaVuNeedlePainter.h'),ivory=read('juce_shell/src/HyphaIvoryVu.h');
 assert.match(paint,/state.drawNeedles && channel < state.meter.channels/);
 assert.match(paint,/paintPair \(g, bounds, left, right, state.drawNeedles && state.meter.channels > 0,\s*state.drawNeedles && state.meter.channels > 1/);
 assert.match(needle,/channel == 0 \? COL_FLORA_BR : COL_NORMAL/);
 assert.match(needle,/if \(showRight\) paint/);
 assert.match(ivory,/rightVu \? juce::Colour \(0xff50575c\)/);
 assert.match(ivory,/"MONO"/);
});
test('accessibility aid is static, language changes only, and documentation distinguishes measurement from presentation',()=>{
 const v=read('juce_shell/src/HyphaObservatoryViewState.cpp'),j=read('docs/manual/watch.ja.md'),e=read('docs/manual/watch.md');
 assert.match(v,/hybridVuButton.getDescription\(\) != vuHelp/);
 assert.doesNotMatch(read('juce_shell/src/HyphaObservatoryVu.cpp'),/notifyAccessibilityEvent|setDescription\(/);
 assert.match(j,/モノラルでは1本/);assert.match(j,/0.5秒ごと/);
 assert.match(e,/Mono uses one needle/);assert.match(e,/not slowed by the number display/);
});
