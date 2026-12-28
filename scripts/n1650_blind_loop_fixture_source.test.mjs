import {readFileSync} from 'node:fs';
import test from 'node:test';
import assert from 'node:assert/strict';
const read=p=>readFileSync(new URL('../juce_shell/'+p,import.meta.url),'utf8');
test('ordinary BLIND fixture measures raw state and verifies the independently visible bypass',()=>{
  const host=read('tests/CandidateProductHost.h');
  assert.match(host,/observed = LiveTimingFixtureAccess::canonicalMeasurementState \(post\(\)\)/);
  assert.match(host,/isolatedMeasurementStayedInactive \(observed, shown, explicitBypassBadge\)/);
  assert.match(read('src/PluginProcessor.cpp'),/if \(vst3ParameterBypassed\(\)\) return KIRIN_SIGNAL_STATE_BYPASSED/);
  assert.match(read('tests/LiveTimingFixtureAccess.h'),/return p\.hyphaHandle \? kirin_hypha_get_signal_state \(p\.hyphaHandle\) : -1/);
});
test('loop no-progress is based on completed blocks rather than treating wall expiry as product failure',()=>{
  const h=read('tests/LiveBlindLoopStallStep.h');
  assert.match(h,/checkLoopStallCompletedBlocks/);
  assert.match(h,/loopStallBlockBudget \(blockFrames\)/);
  assert.match(read('tests/live_blind_product_test.cpp'),/loopStall \? "Loop-stall test runner wall deadline/);
  assert.match(read('cmake/LocalBlind.cmake'),/kirin_live_blind_loop_stall_product PROPERTIES TIMEOUT 170/);
});
test('existing independent exact-audio, timing and END assertions remain',()=>{
  const h=read('tests/LiveBlindLoopStallStep.h');
  assert.match(h,/status\.observation != Reason::loopClockUnavailable/);
  assert.match(h,/stallPreErrors\.load\(\) == 0 && stallPostErrors\.load\(\) == 0/);
  assert.match(h,/stallPreFrames\.load\(\) \+ stallPostFrames\.load\(\) >= 9 \* LiveBlindLoopFixture::length/);
  assert.match(h,/ended\.postActual == 1\.0f/);
});
