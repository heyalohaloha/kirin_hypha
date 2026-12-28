import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import test from 'node:test';
import { pendingRows, promisedRows } from './check_stopped_rows_pending.mjs';

const read = (name) => readFileSync(new URL(`../${name}`, import.meta.url), 'utf8');

test('a row without a judgement stays pending', () => {
  assert.equal(pendingRows('行\t判定\t根拠\nHost / AU / macOS\t未\t記録が無い\n').length, 1);
  assert.equal(pendingRows('行\t判定\t根拠\nHost / AU / macOS\t済\t記録の名\n').length, 0);
  assert.equal(pendingRows('行\t判定\t根拠\n').length, 0);
  assert.throws(() => pendingRows(''));
  assert.throws(() => pendingRows('行\t判定\t根拠\nHost / AU / macOS\t済\n'));
});

test('a public table may not promise a pending row, or leave it out', () => {
  const rows = [{ row: 'Host / AAX / macOS', state: '未', reason: 'x' }];
  const table = (cell) => `| Host | Windows, AAX | Yes / 始められる |\n| Host | Mac (macOS 14.2+), AAX | ${cell} |\n`;
  assert.equal(promisedRows(rows, table('Checking / 確認中')).length, 0);
  assert.equal(promisedRows(rows, table('Yes / 始められる')).length, 1);
  assert.equal(promisedRows(rows, '| Host | Windows, AAX | Checking / 確認中 |\n').length, 1);
  assert.equal(promisedRows(rows, '').length, 1);
});

test('this version publishes every pending row as Checking, and no other row', () => {
  const left = pendingRows(read('docs/release/1.1.60-stopped-rows-pending.tsv'));
  assert.deepEqual(left, []);
  for (const name of ['README.md', 'docs/release/1.1.60-daw-feature-evidence.md']) {
    assert.deepEqual(promisedRows(left, read(name)), []);
    assert.equal(read(name).split('\n').filter((line) => line.endsWith('| Checking / 確認中 |')).length, left.length);
    assert.match(read(name), /^\| Pro Tools \| Mac \(macOS 14\.2\+\), AAX \|(?:.*\|)? Yes \/ 始められる \|$/m);
  }
});

test('the release source gate runs the check', () => {
  assert.match(read('scripts/test_release_source.sh'), /^run node scripts\/check_stopped_rows_pending\.mjs$/m);
});
