import test from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {findInternalLabels} from './check_public_copy_terms.mjs';

const read = f => readFileSync(new URL('../'+f,import.meta.url), 'utf8');
const notes = read('docs/release/1.1.60-notes-draft.md');
const site = read('docs/release/1.1.60-site-copy.md');
const log = read('CHANGELOG.md');

test('published-copy candidates contain no internal labels even in hidden markdown', () => {
  for (const body of [log, notes, site]) assert.deepEqual(findInternalLabels(body), []);
  assert.deepEqual(findInternalLabels('<!-- N1659 [B-12230] U07Q -->').map(x=>x.kind), ['work ticket','qualification or review label']);
  assert.equal(findInternalLabels('v392-73\ncommit 123abcde\nInternal review only').length, 3);
  assert.deepEqual(findInternalLabels('1.1.60 / AU / VST3 / 30 Hz / 100 ms / 44.1 kHz'), []);
});

test('version plan and same-run stop/save/view boundaries remain bilingual', () => {
  assert.match(notes, /QUICKは34項目、FULLは184項目[^。\n]*。予定は約7分／約30分[^。\n]*THD\+NはFULLだけ/);
  assert.match(notes, /QUICK plan has 34 items.*FULL plan 184.*7 and 30 minutes.*THD\+N is in FULL only/);
  assert.match(notes, /保存した途中結果をLensで開いても再開しません/);
  assert.match(notes, /Opening a saved partial result in Lens does not resume it/);
  assert.match(log, /an interrupted run is distinct from a finished result with gaps/i);
  assert.match(log, /途中停止と欠測を含む完走結果は別/);
});

test('site short and full text in both languages do not promise host and version support', () => {
  assert.match(site, /### 短い紹介文[\s\S]+### 詳しい紹介文/);
  assert.match(site, /### Short introduction[\s\S]+### Full introduction/);
  assert.match(site, /not verify a stopped run in this version/);
  assert.match(site, /この版で停止中の測定ができた証拠ではありません/);
  assert.doesNotMatch(site+notes+log, /5\.1-channel measurement is planned for the next release|5\.1ch測定は次の版で対応予定/);
  assert.doesNotMatch(site, /\b(?:VISTA|Metric AB|Plugin Doctor|REFERENCE 3)\b/);
});

test('prior file audits remain separate with the original bounded counts', () => {
  assert.match(notes, /68本.*22項目.*最大M\/S/);
  assert.match(notes, /68 mono and stereo files.*22 reported I\/LRA\/TP.*maximum M\/S/);
  assert.match(notes, /19本すべて.*±0.1 LKFS/);
  assert.match(notes, /all 19 official mono and stereo files.*±0.1 LKFS/);
  assert.match(notes, /今回のDAW実機検証や公式認証ではありません/);
  assert.match(notes, /not a current DAW result or official certification/);
});
