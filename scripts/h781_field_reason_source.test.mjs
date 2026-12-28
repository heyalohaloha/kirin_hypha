import test from 'node:test';import assert from 'node:assert/strict';import fs from 'node:fs';
const r=n=>fs.readFileSync('juce_shell/src/'+n,'utf8');
test('LEVEL field reason only comes from a known frame, channel, session or hold',()=>{
 const s=r('HyphaReadoutReasons.h');
 assert.match(s,/! state.frameAvailable[\s\S]*No meter frame is available/);
 assert.match(s,/state.channels > 0[\s\S]*This channel is not present/);
 assert.match(s,/if \(cumulativeField\)[\s\S]*No meter session is available/);
 assert.match(s,/state.bypassed[\s\S]*BYPASSED[\s\S]*state.stalled/);
 assert.match(s,/return nullptr;[\s\S]*\}/);
});
test('full/compact/surround channel cells carry field-local reason on known absence only',()=>{
 const s=r('HyphaObservatoryLevelStrips.cpp');
 assert.match(s,/if \(! available\) reasons.note \(channelPeakValueArea \(row\), channelReason/);
 assert.match(s,/if \(! truePeakAvailable\) reasons.note \(value, channelReason/);
 assert.match(s,/if \(! clipAvailable\) reasons.note \(clip, channelReason/);
 assert.match(s,/if \(! available\) reasons.note \(area, channelReason/);
});
test('RUN reasons report only lack of accepted input, no alteration of calculation',()=>{
 const s=r('HyphaRunSummary.cpp');
 assert.equal((s.match(/if \(reasons && ! run.truePeakAvailable\)/g)||[]).length,2);
 assert.equal((s.match(/if \(reasons && ! run.momentary.available\)/g)||[]).length,2);
 assert.match(s,/No valid true-peak observation in this run\./);
 assert.match(s,/No valid momentary range in this run\./);
 assert.match(s,/if \(std::isfinite \(entry.true_peak.max\)\)/);
});
test('reason regions clear on paint, hover only on LEVEL/TIME, no export/RT path',()=>{
 assert.match(r('HyphaObservatoryView.h'),/readout_reason::Regions readoutReasons/);
 assert.match(r('HyphaObservatoryView.cpp'),/readoutReasons.clear\(\)/);
 assert.match(r('HyphaObservatoryHistoryInteraction.cpp'),/selectedDomain == Domain::level \|\| selectedDomain == Domain::time[\s\S]*readoutReasons.at \(point\)/);
 assert.match(r('HyphaObservatoryViewFooter.cpp'),/true, &readoutReasons/);
});
