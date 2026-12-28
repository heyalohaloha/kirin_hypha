import assert from 'node:assert/strict';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';
import test from 'node:test';

function scriptPath(name, base = import.meta.url, options) {
  return fileURLToPath(new URL('./' + name, base), options);
}

test('converts a file URL with spaces, a literal percent and Unicode before spawning node', t => {
  const { file } = fixture(t);
  const dir = path.join(path.dirname(file), 'space 100% 試験');
  fs.mkdirSync(dir);
  const script = path.join(dir, 'cli.mjs');
  const base = pathToFileURL(path.join(dir, 'spec.mjs'));
  fs.writeFileSync(script, "console.log('isolated CLI');");
  assert.equal(scriptPath('cli.mjs', base), script);
  assert.notEqual(new URL('./cli.mjs', base).pathname, script);
  const winURL = new URL('file:///D:/space%20100%25%20%E8%A9%A6%E9%A8%93/spec.mjs');
  const winPath = ['D:', 'space 100% 試験', 'cli.mjs'].join(String.fromCharCode(92));
  assert.equal(scriptPath('cli.mjs', winURL, { windows: true }), winPath);
  return import('node:child_process').then(({ spawnSync }) => {
    const result = spawnSync(process.execPath, [scriptPath('cli.mjs', base)], { encoding: 'utf8' });
    assert.equal(result.status, 0, result.stderr);
    assert.equal(result.stdout.trim(), 'isolated CLI');
  });
});

function fixture(t) {
  const root = fs.mkdtempSync(path.join(fs.realpathSync(os.tmpdir()), 'hypha-operation-'));
  t.after(() => fs.rmSync(root, { recursive: true, force: true }));
  return { file: path.join(root, 'operations.json'), candidate: { id: 'candidate', commit: 'a'.repeat(40) }, binding: 'b'.repeat(64) };
}
const steps = ['start', 'insert', 'record-start', 'record-stop', 'save', 'close', 'reopen', 'export', 'finish'];

test('operation log preserves ordered events and refuses incomplete runs', async t => {
  const f = fixture(t), { initOperationLog, appendOperation, readCompletedOperations } = await import('./reaper_operation_log.mjs');
  initOperationLog(f.file, f.candidate, f.binding);
  assert.throws(() => initOperationLog(f.file, f.candidate, f.binding));
  assert.throws(() => appendOperation(f.file, f.candidate, f.binding, 'finish'), /order/i);
  for (let i = 0; i < steps.length - 1; i++) appendOperation(f.file, f.candidate, f.binding, steps[i], () => i + 1);
  assert.throws(() => readCompletedOperations(f.file, f.candidate, f.binding), /incomplete/i);
  appendOperation(f.file, f.candidate, f.binding, 'finish', () => 10);
  assert.deepEqual(readCompletedOperations(f.file, f.candidate, f.binding).map(event => event.name), steps);
  assert.throws(() => appendOperation(f.file, f.candidate, f.binding, 'finish'), /order/i);
});

test('operation logs reject a different candidate, binding and regressing timestamps', async t => {
  const f = fixture(t), { initOperationLog, appendOperation, readCompletedOperations } = await import('./reaper_operation_log.mjs');
  initOperationLog(f.file, f.candidate, f.binding);
  appendOperation(f.file, f.candidate, f.binding, 'start', () => 10);
  assert.throws(() => appendOperation(f.file, f.candidate, f.binding, 'insert', () => 9), /time/i);
  assert.throws(() => appendOperation(f.file, f.candidate, 'c'.repeat(64), 'insert'), /binding/i);
  assert.throws(() => readCompletedOperations(f.file, { ...f.candidate, commit: 'd'.repeat(40) }, f.binding), /binding/i);
});

test('operator CLI initializes a private log and records only the next event', async t => {
  const { spawnSync } = await import('node:child_process');
  const f = fixture(t), config = path.join(path.dirname(f.file), 'private-config.json');
  fs.writeFileSync(config, JSON.stringify({ candidate: f.candidate, bindingSha256: f.binding, operationsLog: f.file }), { mode: 0o600 });
  const script = scriptPath('reaper_run.mjs');
  const run = args => spawnSync(process.execPath, [script, ...args], { encoding: 'utf8', env: { ...process.env, PYTHONDONTWRITEBYTECODE: '1' } });
  assert.equal(run(['--init-operations', config]).status, 0);
  assert.equal(run(['--event', config, 'start']).status, 0);
  assert.notEqual(run(['--event', config, 'finish']).status, 0);
  const log = JSON.parse(fs.readFileSync(f.file, 'utf8'));
  assert.deepEqual(log.events.map(event => event.name), ['start']);
});

test('guided operation recording stays incomplete on early EOF and completes only after all steps', async t => {
  const { spawnSync } = await import('node:child_process');
  const f = fixture(t), root = path.dirname(f.file), config = path.join(root, 'private-config.json');
  fs.writeFileSync(config, JSON.stringify({ candidate: f.candidate, bindingSha256: f.binding, operationsLog: f.file }), { mode: 0o600 });
  const script = scriptPath('reaper_run.mjs');
  const run = input => spawnSync(process.execPath, [script, '--record-operations', config], { encoding: 'utf8', input, env: { ...process.env, PYTHONDONTWRITEBYTECODE: '1' } });
  assert.notEqual(run('\n\n').status, 0);
  const partial = JSON.parse(fs.readFileSync(f.file, 'utf8')); assert.equal(partial.events.length, 2);
  const next = path.join(root, 'complete.json');
  fs.writeFileSync(config, JSON.stringify({ candidate: f.candidate, bindingSha256: f.binding, operationsLog: next }), { mode: 0o600 });
  assert.equal(run('\n'.repeat(9)).status, 0);
  const complete = JSON.parse(fs.readFileSync(next, 'utf8')); assert.deepEqual(complete.events.map(event => event.name), steps);
});

test('operation logs reject a symlinked path and non-private file modes', async t => {
  const f = fixture(t), { initOperationLog, appendOperation } = await import('./reaper_operation_log.mjs');
  initOperationLog(f.file, f.candidate, f.binding);
  const link = path.join(path.dirname(f.file), 'link.json'); fs.symlinkSync(f.file, link);
  assert.throws(() => appendOperation(link, f.candidate, f.binding, 'start'), /private/i);
  if (typeof process.getuid === 'function') {
    const original = fs.lstatSync;
    fs.lstatSync = (file, ...args) => {
      const stat = original(file, ...args);
      return file === f.file ? new Proxy(stat, { get(target, key) { return key === 'uid' ? process.getuid() + 1 : Reflect.get(target, key); } }) : stat;
    };
    try { assert.throws(() => appendOperation(f.file, f.candidate, f.binding, 'start'), /private/i); }
    finally { fs.lstatSync = original; }
  }
  fs.chmodSync(f.file, 0o644);
  assert.throws(() => appendOperation(f.file, f.candidate, f.binding, 'start'), /private/i);
});

test('1.1.60 host guidance stops before requesting a new Record', async t => {
  const { spawnSync } = await import('node:child_process');
  const f = fixture(t), config = path.join(path.dirname(f.file), 'host.json');
  for (const [action, identity] of [['--record-operations', { version: '1.1.60' }],
    ['--init-operations', { id: 'B-1-1.1.60-aaaaaaaaaaaa' }]]) {
    fs.writeFileSync(config, JSON.stringify({ scope: 'host', candidate: { ...f.candidate, ...identity },
      bindingSha256: f.binding, operationsLog: f.file }), { mode: 0o600 });
    const run = spawnSync(process.execPath, [scriptPath('reaper_run.mjs'), action, config], { encoding: 'utf8', input: '' });
    assert.notEqual(run.status, 0);
    assert.match(run.stderr, /presign_smoke.md/);
    assert.equal(fs.existsSync(f.file), false);
  }
});
