import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
const read = path => readFileSync(new URL('../' + path, import.meta.url), 'utf8');
test('VU help reflects the actual L/R needles, separate TP rails and selected LUFS window', () => {
  const key = 'Show or hide VU. Needles: left and right, or one in mono. Bars: True Peak. Numbers update about twice per second.';
  const view = read('juce_shell/src/HyphaObservatoryView.cpp');
  assert.ok(view.includes(`hybridVuButton.setDescription (i18n::tr ("${key}"))`));
  // The footer has one line: the tooltip is the short form, the description keeps every word.
  const short = 'Show or hide VU. Needles: L/R. Bars: True Peak.';
  assert.ok(view.includes(`hybridVuButton.setTooltip (i18n::tr ("${short}"))`));
  assert.ok(read('juce_shell/src/HyphaObservatoryViewState.cpp').includes(`hybridVuButton.setTooltip (i18n::tr ("${short}"))`));
  assert.ok(read('juce_shell/src/HyphaJapaneseMenus.cpp').includes(`{ "${key}",`));
  const paint = read('juce_shell/src/HyphaHybridVuPainter.cpp');
  assert.ok(paint.includes('channel == 0 ? (state.meter.channels == 1 ? "MONO" : "L") : (state.meter.channels > 1 ? "R" : hypha::emDash())'));
  assert.ok(paint.includes('compact ? "TP" : "TRUE PEAK (dBTP)"'));
  assert.ok(paint.includes('state.heldWatchNumbers ? *state.heldWatchNumbers : state.watch'));
  assert.ok(paint.includes('state.shortTermLoudness ? reading.current.lufs_s : reading.current.lufs_m'));
  assert.ok(paint.includes('state.currentAvailable && state.watchAvailable'));
  assert.ok(read('docs/manual/watch.md').includes('not PRE and POST'));
  assert.ok(read('docs/manual/watch.ja.md').includes('PREとPOSTの針ではありません'));
});
