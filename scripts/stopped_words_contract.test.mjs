import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import test from 'node:test';

const root = new URL('../juce_shell/src/', import.meta.url);
const read = (path) => readFileSync(new URL(path, root), 'utf8');
const catalog = ['HyphaJapaneseObservatory.cpp', 'HyphaJapaneseMeasureStops.cpp'].map(read).join('\n');
const layout = read('measure/MeasureLayout.h') + read('measure/MeasureLayoutAutoInventoryTextPart.h');

test('the catch-all wait never asks to choose or check PRE: it shows while PRE is connected', () => {
  const texts = [...layout.matchAll(/if \(code == "BLOCKED CONTROL"\) return ("(?:\\.|[^"])*")/g)].map((m) => JSON.parse(m[1]));
  assert.equal(texts.length, 3);
  for (const text of texts) {
    assert.doesNotMatch(text, /PRE/);
    assert.ok(catalog.includes(JSON.stringify(text)), `no Japanese: ${text}`);
  }
});

test('every PRE to POST time reason has its own Japanese', () => {
  const keys = [...read('measure/SignalPartialStatus.h').matchAll(/"(PRE to POST time[^"]*)"/g)].map((m) => m[1]);
  assert.equal(keys.length, 3);
  for (const key of keys) assert.ok(catalog.includes(`{ "${key}", u8"`), key);
});

test('a SIGNAL take that stopped on its own keeps its reason until the next press', () => {
  const end = read('signal/ProductAutoEnd.h');
  assert.match(end, /cause == Cause::none \|\| cause == Cause::userStop\) return;/);
  assert.match(end, /if \(measureModePreference\(\) == 2u\) return trackSignalEnd \(state, present\);/);
  assert.match(read('signal/ProductSignalTypes.h'), /takeInterrupted = false;\s*endCause = endChannels = 0; takeAction = 0;/);
  assert.match(read('measure/SignalPlanPainter.cpp'), /signalStopGuidance \(snapshot\.endCause/);
});
