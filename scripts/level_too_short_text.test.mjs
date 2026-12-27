// The sentence shown when a take is too short to read, against the sources.
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { test } from 'node:test';

const read = (path) => readFileSync(new URL(`../${path}`, import.meta.url), 'utf8');
const signal = (name) => read(`juce_shell/src/signal/${name}`);
const measure = (name) => read(`crates/kirin_measure/src/measure_offline/${name}`);
const english = 'The sound is too short to measure. Use 1 second or longer.';
const japanese = '音が短すぎて測定できません。1 秒以上にします。';

test('the screen text is in both languages', () => {
  assert.ok(signal('ProductTemporalReasons.h').includes(`tooShortLevelText = "${english}";`));
  assert.ok(read('juce_shell/src/HyphaJapaneseAnalysis.cpp')
    .includes(`{ "${english}", u8"${japanese}" },`));
});

test('every place that words a level reason takes state 7', () => {
  assert.match(signal('ProductController.cpp'), /levelReason \(reason\)/);
  assert.match(signal('ProductStaticSeries.h'), /levelReason \(point\.reason\)/);
  assert.match(signal('ProductMeasurementSeries.h'), /levelReason \(q->reason\)/);
  assert.match(signal('ProductAutoRows.h'), /gainState == 7\./);
});

test('the reader and the reason ask the same function', () => {
  assert.match(measure('gain_windows.rs'), /!windows_fit\(pre\.len\(\), rate, hz\)\?/);
  assert.match(measure('gain_judgement.rs'), /windows_fit\(take\.len\(\), rate, point\.hz\) == Some\(false\)/);
});
