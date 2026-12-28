import assert from 'node:assert/strict';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import test from 'node:test';
import { capture, captureSetupBaseline, diagnosticKind, verify } from './native_storage_guard.mjs';

function fixture(t) {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'kirin-native-guard-setup-'));
  t.after(() => fs.rmSync(dir, {recursive: true, force: true}));
  const first = path.join(dir, 'explicit-fixture-first');
  const second = path.join(dir, 'explicit-fixture-second');
  fs.mkdirSync(first);
  fs.mkdirSync(second);
  const file = path.join(first, 'a.dat');
  fs.writeFileSync(file, 'initial');
  return {roots: [first, second], file};
}

test('a single torn walk restarts both roots; initial baseline is not the successful read', t => {
  const {roots, file} = fixture(t);
  let reads = 0;
  const stable = captureSetupBaseline(roots, actuallyRead => {
    assert.deepEqual(actuallyRead, roots);
    if (++reads === 1) {
      fs.appendFileSync(file, ' later');
      throw new Error('protected entry disappeared while reading');
    }
    return capture(actuallyRead);
  });
  assert.equal(reads, 3);
  verify(stable, roots);
  assert.equal(fs.readFileSync(file, 'utf8'), 'initial later');
});

test('a change between whole walks also retries both roots', t => {
  const {roots, file} = fixture(t);
  let reads = 0;
  const stable = captureSetupBaseline(roots, observed => {
    const all = capture(observed);
    if (++reads === 1) fs.appendFileSync(file, ' after first observation');
    return all;
  });
  assert.equal(reads, 4);
  verify(stable, roots);
});

test('ongoing setup churn fails closed: no older baseline wins', t => {
  const {roots, file} = fixture(t);
  let reads = 0;
  assert.throws(() => captureSetupBaseline(roots, seen => {
    reads++;
    fs.appendFileSync(file, 'X');
    return capture(seen);
  }), err => diagnosticKind(err) === 'SNAPSHOT_CHANGED_DURING_READ');
  assert.equal(reads, 6);
});

test('access errors are not retried, cleanup never rebaselines protected changes', t => {
  const {roots, file} = fixture(t);
  let attempts = 0;
  assert.throws(() => captureSetupBaseline(roots, () => {
    attempts += 1;
    throw Object.assign(new Error('test fixture inaccessible'), {code: 'EACCES'});
  }), { code: 'EACCES' });
  assert.equal(attempts, 1);
  const original = captureSetupBaseline(roots);
  fs.appendFileSync(file, ' default capture cannot bless a change during a test');
  assert.throws(() => verify(original, roots), err => diagnosticKind(err) === 'STORAGE_CHANGED_DURING_TEST');
  assert.ok(fs.readFileSync(file, 'utf8').startsWith('initial default'));
});


test('another job writing only outside the observed fixture does not affect its result', t => {
  const {roots, file} = fixture(t);
  const scratch = path.join(path.dirname(roots[0]), 'another-job-fixture.dat');
  const before = captureSetupBaseline(roots);
  fs.writeFileSync(scratch, 'external test output in another root');
  assert.doesNotThrow(() => verify(before, roots));
  assert.equal(fs.readFileSync(file, 'utf8'), 'initial');
});

test('a guarded change stays a failure even if the parallel job also produces normal output', t => {
  const {roots, file} = fixture(t);
  const scratch = path.join(path.dirname(roots[0]), 'another-job-fixture.dat');
  const before = captureSetupBaseline(roots);
  fs.writeFileSync(scratch, 'normal output in another root');
  fs.appendFileSync(file, ' guarded fixture changed');
  assert.throws(() => verify(before, roots),
    error => diagnosticKind(error) === 'STORAGE_CHANGED_DURING_TEST');
  assert.throws(() => verify(before, roots),
    error => diagnosticKind(error) === 'STORAGE_CHANGED_DURING_TEST');
});
