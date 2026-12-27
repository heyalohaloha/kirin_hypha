import assert from 'node:assert/strict';
import { test } from 'node:test';
import { reviewMacCandidate, sourceCommit } from './mac_candidate_receipt.mjs';

const h = (value) => value.repeat(64);
function fixture(host = 'REAPER', format = 'VST3', arch = 'arm64') {
  const plan = { host, format, arch, commit: sourceCommit, buildRoot: '/private/qa/build' };
  const build = {
    ...plan, source: 'clean source', jucePatchReceiptSha256: h('1'),
    u07q: true, appRefTrial: false, aaxDistribution: false,
    tests: { clock: 0, taps: 0, bridge: 0 }, preTree: h('2'), postTree: h('3'),
    bridgePath: plan.buildRoot + '/u07q-host/libKirinU07QBridge.dylib', bridgeSha256: h('4'),
  };
  if (format === 'AAX') Object.assign(build, { aaxSdkApprovalReceiptSha256: h('5'), aaxLocalSigningReceiptSha256: h('6') });
  const a = { wrapper: { AU: 1, VST3: 2, AAX: 3 }[format], architecture: arch,
    executable: 'QA host executable', host_version: 'fixture', os_build: 'fixture',
    rate_hz: 48000, buffer_frames: 512, frames: 480, channels: 2, precision: 32 };
  const e = { commit: sourceCommit, source: 'clean source', trial: 'a'.repeat(32), run: 3, plan: 2,
    process: 123, clock: { AU:'AU render', VST3:'VST3 continuous', AAX:'AAX DAE' }[format],
    status: 'take captured', interrupted: false, pre: {...a}, post: {...a}, tap_a: {...a}, tap_b: {...a} };
  const originalHashes = { 'evidence.json': h('0') };
  for (const [i, k] of ['A.f32','B.f32','M.f32','callbacks.csv'].entries()) originalHashes[k] = e[k + '_sha256'] = h(String(i + 1));
  return { plan, build, stage: { ...build, trial: e.trial }, collect: { evidence: e, originalHashes, copiedHashes: { ...originalHashes }} };
}
const reason = f => reviewMacCandidate(f).reason;

test('all six rows remember awaiting review, never qualification', () => {
  for (const [host, format, arch] of [
    ['REAPER', 'AU', 'arm64'], ['REAPER', 'VST3', 'x86_64'], ['Cubase', 'VST3', 'arm64'],
    ['Studio Pro', 'AU', 'x86_64'], ['Studio Pro', 'VST3', 'arm64'], ['Pro Tools', 'AAX', 'x86_64']]) {
    assert.deepEqual(reviewMacCandidate(fixture(host, format, arch)), {
      step: 'collect', reason: 'receipts-consistent-awaiting-human-evidence-review', qualification: 'not-reviewed',
    });
  }
});
test('wrong full pin bad format or universal join is not a plan', () => {
  for (const part of [{commit: sourceCommit.slice(0,9)}, {format:'AAX'}, {arch:'arm64;x86_64'}, {buildRoot:'/private/../build'}]) {
    const f = fixture(); Object.assign(f.plan, part); assert.equal(reason(f), 'wrong-candidate-or-route');
  }
});
test('plan, build, stage, collect count separately', () => {
  const f = fixture();
  assert.equal(reason({plan:f.plan}), 'specified-not-built');
  assert.equal(reason({plan:f.plan,build:f.build}), 'receipt-matched-not-staged');
  assert.equal(reason({plan:f.plan,build:f.build,stage:f.stage}), 'receipt-matched-not-collected');
});
test('build refuses old stamp dirty source mixed flags and incomplete checks', () => {
  for (const part of [{commit:'55ff80bdfc86bbd88358edecace90e8eb802ff18'}, {source:'modified source'},
    {appRefTrial:true}, {aaxDistribution:true}, {tests:{clock:0,taps:0}}, {bridgePath:'/private/other/libKirinU07QBridge.dylib'}]) {
    const f=fixture(); Object.assign(f.build, part); assert.equal(reason(f), 'receipt-incomplete-or-mismatched');
  }
});
test('AAX needs both separate already issued receipts', () => {
  for (const k of ['aaxSdkApprovalReceiptSha256', 'aaxLocalSigningReceiptSha256']) {
    const f = fixture('Pro Tools','AAX'); delete f.build[k]; assert.equal(reason(f),'operator-aax-receipt-missing');
  }
});
test('old trial or interrupted/partial output remains evidence only', () => {
  const f=fixture(); const e=f.collect.evidence;
  f.stage.trial='b'.repeat(32); assert.match(reason(f), /^mixed-candidate-or-trial/);
  f.stage.trial=e.trial;
  for (const status of ['prepared','interrupted, no release proof','incomplete or interrupted']) {
    e.status=status; assert.match(reason(f), /^interrupted-or-incomplete/);
  }
});
test('stage identities and collected manifests are independent', () => {
  for (const field of ['preTree','postTree','bridgePath','bridgeSha256']) {
    const f=fixture(); f.stage[field]=h('f'); assert.equal(reason(f),'wrong-or-altered-private-artifact');
  }
  for (const file of ['evidence.json','A.f32','B.f32','M.f32','callbacks.csv']) {
    const f=fixture(); f.collect.copiedHashes[file]=h('f'); assert.match(reason(f), /^missing-or-mismatched-sha/);
  }
});
test('wrapper PID evidence is not inferred from disk; transcript host metadata must agree', () => {
  for (const part of [{architecture:'x86_64'}, {executable:'Other host'}, {wrapper:1},
    {host_version:'other-version'}, {os_build:'unknown'}, {buffer_frames:0}, {frames: 481}, {precision:64}]) {
    const f=fixture(); Object.assign(f.collect.evidence.tap_b, part); assert.match(reason(f), /^unbound-host/);
  }
});
