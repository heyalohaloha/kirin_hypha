import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { test } from 'node:test';

const read = file => readFileSync(new URL('../' + file, import.meta.url), 'utf8');

test('only the ordinary menu offers the quick/full plan shortcut; planned time is not live ETA', () => {
  const manual = read('docs/manual/screen_and_keys.md');
  const page = manual.split('### AUTO and SIGNAL')[1]?.split('Recorded checks')[0];
  assert.ok(page);
  assert.match(page, /MENU → AUTO duration/);
  assert.match(page, /AUTOの長さ/);
  assert.match(page, /estimate for that plan, not the time remaining in the current run/);
  assert.doesNotMatch(page, /QUICK\*\* \(about 5 min\)/);
  const entry = read('juce_shell/src/PluginEditorOperations.cpp');
  assert.match(entry, /if \(const auto choice = observatoryView.autoPlanMenuChoice\(\); choice >= 0\)/);
  assert.match(entry, /duration\.addItem \(measureAutoQuickAction/);
  assert.match(entry, /duration\.addItem \(measureAutoFullAction/);
  assert.match(entry, /menu\.addSubMenu \(hypha::i18n::tr \("AUTO duration"\), duration\)/);
  assert.match(read('juce_shell/src/HyphaJapaneseObservatory.cpp'), /"AUTO duration", u8"AUTOの長さ"/);
});

test('the fixed candidate and explicit JOBS14 merge are different release inventories', () => {
  const source = read('scripts/test_release_source.sh');
  const pins = [...source.matchAll(/^\s*JUCE_TEST_COUNT=(\d+)$/gm)].map(m => Number(m[1]));
  const integrated = source.includes('|kirin_measure_recovery_worker_contract|')
    && source.includes('|kirin_auto_readonly_top_five|');
  assert.deepEqual(pins, integrated ? [703,752] : [563,609]);
});
