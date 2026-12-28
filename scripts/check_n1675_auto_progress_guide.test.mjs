import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import test from 'node:test';
const fromFile = (name) => readFileSync(new URL(`../docs/manual/${name}`, import.meta.url), 'utf8');
const source = fromFile('auto_progress.md');
const [, en, ja] = source.split(/<a id="auto-progress-(?:en|ja)"><\/a>/);
test('the two languages link to the separate progress and history guide', () => {
  assert.match(fromFile('measure_stopped.md'), /auto_progress\.md#auto-progress-en/);
  assert.match(fromFile('measure_stopped.ja.md'), /auto_progress\.md#auto-progress-ja/);
  assert.ok(en && ja);
});
test('a previous result and a missing estimate are not current progress or a restart', () => {
  assert.match(en, /not its original plan or an earlier trial/);
  assert.match(en, /no usable current estimate/);
  assert.match(en, /viewing a saved result in Kirin OS does not resume/);
  assert.match(en, /do not tell you which action resumed measurement/);
  assert.match(ja, /当初の予定や以前の試行の値とは異なります/);
  assert.match(ja, /現在の見積りが出ていません/);
  assert.match(ja, /保存済みの結果を見たりしても、測定は再開しません/);
  assert.match(ja, /どうやって測定が再開されたか、今も測定中かどうかは示しません/);
});
