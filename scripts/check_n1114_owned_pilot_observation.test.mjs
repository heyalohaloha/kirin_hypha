import test from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
const read = (p)=>readFileSync(new URL('../'+p,import.meta.url),'utf8');
const cpp=read('juce_shell/src/signal/ProductPair.h');
const stage=read('juce_shell/src/signal/ProductPairNextStage.h');
const src=read('crates/kirin_hypha_ffi/src/measure_signal_product.rs');
test('nextStage observes only an owned returned pilot with an independent, still quiet master',()=>{
  assert.match(stage,/bank\.observation \(witnesses,[\s\S]*?observation == WitnessObservation::quiet && witnesses\.master && ! witnesses\.relative[\s\S]*?kirin_hypha_product_first_pilot_return_seen \(lifetime->owner\.get\(\),\s*prepared\.pair\.run,prepared\.pair\.take,pressSequence\)/);
  assert.match(src,/mod native_return;/);
  const rust=read('crates/kirin_hypha_ffi/src/measure_product_native_return.rs');
  assert.match(rust,/c\.binding\(\) == p\.binding && c\.capture_id\(\)\.get\(\) == capture_id/);
  assert.match(rust,/p\.phase\.span\.is_some\(\)[\s\S]*?p\.observed_delay\.is_some\(\)[\s\S]*?c\.host_span\(\)\.is_some\(\)[\s\S]*?c\.samples\(\)\.is_some\(\)/);
});
test('retains non-RT, current explicit control and ordinary body handoff without granting anything',()=>{
  const section=stage;
  assert.doesNotMatch(cpp.slice(cpp.indexOf('std::uint32_t render (')),/product_first_pilot_return_seen/);
  assert.match(section,/! pressSequence \|\| sides\[1\]\.ownsPostOutput\(\)/);
  assert.match(section,/kirin_hypha_product_next_cancelable \(lifetime->owner\.get\(\), &next, sizeof \(next\), static_cast<std::uint8_t> \(observation\), stageCancel\.get\(\)\)/);
  assert.match(src,/let admission = match approved_probe_pair_for_mode\(automatic, route, pre_host, a, post_host, z\)\s*\{\s*Some\(value\) => value,\s*None => \{[^]*?return None;/);
  const mode = read('crates/kirin_measure/src/measure_probe_qualification_mode.rs');
  assert.match(mode,/if automatic > 1 \{\s*return None;\s*\}\s*approved_probe_pair\(route, pre_host, pre, post_host, post\)/);
});

test('native stopped runs press only on pilots one and three and stall inside the SIGNAL body', () => {
  const fixture = name => read('juce_shell/tests/' + name + '.h');
  const host = fixture('StoppedStallCases');
  const boundary = fixture('StoppedBoundaryCases');
  const reobserve = fixture('StoppedReobserveCases');
  assert.doesNotMatch(host + boundary + reobserve, /bodyOffered|\.stage\s*[!=]=\s*0/);
  assert.match(host, /sequence == 1 && offer\.stage == 1/);
  assert.match(host, /sequence == 2 && offer\.stage == 3/);
  assert.match(reobserve, /StalledEndpoints::pressOffer/);
  for (const name of ['StoppedStallCases', 'StoppedBoundaryCases', 'StoppedReobserveCases',
                      'StoppedCrowdCases', 'OwnPluginClocksCases', 'N1735EndingNativeCases'])
    assert.match(fixture(name), /require\s*\(sequence == 2,/, name);
  assert.match(boundary, /pair\.preOut > 0\.f[\s\S]*acquireTrial[\s\S]*lease\.run != lastRun[\s\S]*\+\+soundingRuns/);
  assert.match(boundary, /signal \? soundingRuns > 4 : ordinal >= 2/);
  assert.match(boundary, /require \(stalled && finished/);
});
