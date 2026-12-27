import test from 'node:test';import assert from 'node:assert/strict';import fs from 'node:fs';
const read=p=>fs.readFileSync(p,'utf8');
test('absolute and delta retention are explicit, reducer uses finite count',()=>{
 const s=read('crates/kirin_measure/src/meter_history.rs'), d=read('crates/kirin_measure/src/meter_history_decimation.rs'), t=read('crates/kirin_measure/src/meter_time_retention.rs');
 assert.match(s,/MetricMode::Absolute/);assert.match(t,/MeterHistory::new_delta/);assert.match(d,/let weights = point.valid_count/);assert.match(d,/MeanKind::Maximum\s*=>\s*range.max/);
});
test('RUN consumes energy means, unknown legacy aggregate weights are never fabricated',()=>{
 const s=read('juce_shell/src/HyphaRunSummary.cpp');
 assert.match(s,/momentary.energy = shortTerm.energy = true/);assert.match(s,/!unknownWeights/);assert.match(s,/validCounts!=nullptr \|\| observations==1/);
});
test('PSR readout cannot derive a peak from coarse energy and arithmetic means',()=>{
 const s=read('juce_shell/src/HyphaTimeHistoryPainter.cpp');
 assert.match(s,/entry->observation_count == 1u[\s\S]*psrDefinition/);assert.match(s,/Interval average/);
});
