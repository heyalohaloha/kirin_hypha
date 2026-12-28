import {readFileSync} from 'node:fs';
import assert from 'node:assert/strict';
import {test} from 'node:test';
const read = p => readFileSync(new URL('../docs/' + p, import.meta.url), 'utf8');
test('manual and draft distinguish signal check, proper result and spreadsheet', () => {
  assert.match(read('manual/measure_stopped.md'), /prompt to check the signal is not a finished result/);
  assert.match(read('manual/measure_stopped.md'), /comma-separated columns and a decimal point/);
  assert.match(read('manual/measure_stopped.ja.md'), /信号の確認中は測定完了ではありません/);
  assert.match(read('manual/measure_stopped.ja.md'), /カンマ区切り・小数点はピリオド/);
  assert.match(read('release/1.1.60-notes-draft.md'), /カンマ区切り、小数点はピリオド/);
  assert.match(read('release/1.1.60-notes-draft.md'), /comma-separated columns and a decimal point/);
  assert.match(read('release/1.1.60-notes-draft.md'), /Stopped runs can start in these setups\. On Mac: Logic Pro \(AU, macOS 14\.2 or later\).*Pro Tools \(AAX, macOS 14\.2 or later\)\. On Windows: Cubase, Studio Pro, REAPER and Sonar \(VST3\) and Pro Tools \(AAX\)\./);
  assert.doesNotMatch(read('release/1.1.60-notes-draft.md'), /is still being checked|は確認中です/);
});
test('the optional Windows AAX sentence remains conditional, not a release or load claim', () => {
  const installation = read('manual/installation.md');
  assert.match(installation, /only to a package explicitly labeled \*\*VST3 \+ AAX\*\*/);
  assert.match(installation, /同じ版の組になっている場合に限ります/);
  assert.match(installation, /DAQ|DAW が新しい PRE／POST を読み込んだことは別/);
});
