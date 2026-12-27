import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import test from 'node:test';
const src = file => readFileSync(new URL('../juce_shell/src/' + file, import.meta.url), 'utf8');
test('an accepted local BODY returning to the first confirmation gets an independent not-saved notice', () => {
  const editor = src('measure/MeasureActions.h') + src('measure/MeasurePressActions.h');
  const paint = src('measure/AutoInventoryPainter.cpp');
  const measure = src('measure/MeasureLayout.h');
  const ja = src('HyphaJapaneseMeasureStops.cpp');
  assert.ok(editor.includes('if (automatic) autoBodyReturn.acceptedLocalBody (offered.revision, prior);'));
  assert.ok(editor.includes('const bool bodyIncomplete = observeAutoBodyReturn (next);'));
  assert.ok(editor.includes('if (bodyIncomplete && onActionNotice)'));
  assert.ok(paint.includes('heading == AutoHeading::noResult ? i18n::tr (MeasureLayout::autoBodyNoSavedResult())'));
  assert.ok(measure.includes('return "Measurement did not complete.";'));
  assert.ok(ja.includes('u8"測定は完了していません。"'));
  assert.ok(ja.includes('u8"この試行の結果は保存されていません。"'));
});
