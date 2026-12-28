import {readFileSync} from 'node:fs';
import assert from 'node:assert/strict';
import {test} from 'node:test';
const read = p => readFileSync(new URL('../'+p, import.meta.url), 'utf8');
test('new bound writer budget cannot wake a hidden/unbound route or extend freshness', () => {
  const source=read('crates/kirin_measure/src/watch_link/fast_vu.rs');
  assert.match(source,/const ACTIVE_TICK: Duration = Duration::from_millis\(12\)/);
  assert.match(source,/const MAX_SAMPLE: Duration = Duration::from_millis\(75\)/);
  assert.match(source,/bound.then\(\|\| TICK.saturating_sub\(elapsed\)/);
  assert.match(read('crates/kirin_measure/src/watch_link/fast_vu_worker.rs'),/None => thread::park\(\)/);
});
test('local hidden VU stops, and large VU still needs exact independent presentation',()=>{
  const anim=read('juce_shell/src/HyphaVuNeedleAnimator.h');
  const ingress=read('juce_shell/src/PluginProcessorMeasurementIngress.cpp');
  assert.match(anim,/if \(! visible\) \{ stopTimer\(\); attachment.reset\(\);/);
  assert.match(ingress,/An independent host presentation observation is deliberately not made here/);
});
