import test from 'node:test';
import assert from 'node:assert/strict';
import {readSplitSource as readFileSync} from './h830/read_split_source.mjs';
const source = p => readFileSync(new URL(p, import.meta.url), 'utf8');
const timers = source('../juce_shell/src/PluginProcessorService.cpp');
const cadence = source('../juce_shell/src/signal/StoppedAuMeasurePolling.h');
const rust = source('../xtask/src/rt_safety_live_compare_timing_tests.rs');
const estimate = source('../crates/kirin_measure/src/measure_auto_estimate.rs');
const resumeTest = source('../crates/kirin_hypha_ffi/src/measure_auto_resume_tests.rs');
const compact = s => s.replace(/\s/g, '');
const timer = s => s.slice(s.indexOf('void KirinHyphaProcessorBase::timerCallback()'));
const normalCall = 'stoppedAuMeasurePollingMs(signalMeasureCallback.hasPrepared(),idleTiming,'
  + 'reaperStopWatch||nativeHostContext.reaper.monitoring(),wrapperType==wrapperType_AudioUnit,'
  + 'visibleStoppedAuPreparations!=0)';
const normalGuard = 'if(getTimerInterval()!=interval)startTimer(interval);';
const nativeOrdinaryTimer = s => {
  const body = compact(timer(s));
  const read = body.indexOf('constboolreaperStopWatch=nativeHostContext.reaper.serviceTransport();');
  const call = body.indexOf(normalCall);
  const guard = body.indexOf(normalGuard);
  return read >= 0 && read < call && call < guard &&
    [...body.matchAll(/stoppedAuMeasurePollingMs\(/g)].length === 1;
};

test('ordinary one-timer fixture matches live call, preserves the deadline and checks native status', () => {
  assert.ok(nativeOrdinaryTimer(timers));
  const whatRustChecks = compact(rust).replaceAll('","', '');
  for (const key of [normalCall, normalGuard, 'reaperStopWatch=nativeHostContext.reaper.serviceTransport();'])
    assert.ok(whatRustChecks.includes(key), key);
  assert.ok(cadence.includes('idle && ! reaperMonitor ? 250 : 50'));
});

test('quiet branch guard rejects stale inputs, independent timers and needless restarts', () => {
  assert.ok(!nativeOrdinaryTimer(timers.replace('reaperStopWatch || nativeHostContext.reaper.monitoring()',
    'nativeHostContext.reaper.monitoring()')));
  assert.ok(!nativeOrdinaryTimer(timers.replace('visibleStoppedAuPreparations != 0);',
    'visibleStoppedAuPreparations != 0); stoppedAuMeasurePollingMs (false, false, false, false, false);')));
  assert.ok(!nativeOrdinaryTimer(timers.replace('if (getTimerInterval() != interval) startTimer (interval);',
    'startTimer (interval);')));
});

test('resume tests keep same-item/same-run check using numeric ordinals', () => {
  assert.match(resumeTest, /let ordinal: u32 = key\.parse\(\)\.unwrap\(\);/);
  assert.match(resumeTest, /if edge\["point"\]\["ordinal"\]\.as_u64\(\) == Some\(u64::from\(ordinal\)\)/);
  assert.match(resumeTest, /assert_eq!\(\*by_item\.entry\(ordinal\)\.or_insert\(run\), run\)/);
  assert.match(resumeTest, /assert!\(known\(run\)/);
});

test('estimate test module is last; ETA/continuation functions are present and unchanged by intent', () => {
  const tests = estimate.indexOf('#[cfg(test)]\nmod tests {');
  assert.ok(tests > estimate.indexOf('impl super::AutoSession'));
  assert.equal(estimate.slice(tests).includes('pub fn'), false);
  for (const fn of [
    'the_time_left_shrinks_to_nothing_and_never_differs_from_the_whole_plan',
    'observed_long_tail_changes_forecast_only_for_ordinary_repeats',
    'both_lists_stay_inside_their_time_and_extras_stop_at_thirty_minutes',
  ]) assert.match(estimate.slice(tests), new RegExp('fn ' + fn + '\\('));
});
