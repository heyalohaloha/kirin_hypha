// The open SOUND list and its Save result stay one reading (sky45 5): the editor
// does not replace the reading while the list holds one the processor can still save.
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import test from 'node:test';

const read = path => readFileSync(new URL(`../juce_shell/src/${path}`, import.meta.url), 'utf8');

test('SOUND is not re-read while its list holds a reading that can still be saved', () => {
  const refresh = read('PluginEditorLifecycle.cpp').split('void KirinHyphaEditor::refreshMeasureSound')[1];
  assert.match(refresh, /heldSoundResult\(\);\s*held != 0 && processorRef\.measureFilePresentation\(\) == held\) return;[\s\S]*pollMeasureSoundTyped/);
});
