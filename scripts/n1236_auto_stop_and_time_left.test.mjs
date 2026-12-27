import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import test from 'node:test';
const src = file => readFileSync(new URL('../' + file, import.meta.url), 'utf8');
test('Stop addresses the run on screen even when a take changed under the press', () => {
  const view = src('juce_shell/src/measure/MeasureActions.h');
  const held = src('juce_shell/src/measure/MeasurePlanControlsLayout.h');
  // Stop has its own handler: it never passes the stale-offer refusal of Start.
  assert.ok(view.includes('stopAuto.onClick = [this] { clearAutoBodyReturn(); sendStop (autoStopHeld); };'));
  // It carries the action id (the series of takes), and a held press is not dropped.
  assert.match(held, /onSignalRequest \(false, action, measureFileModeRevision\)/);
  assert.match(held, /if \(button\.isVisible\(\) && button\.isEnabled\(\)\) return;\s*held\.sent = true;/);
  const editor = src('juce_shell/src/PluginEditorOperations.cpp');
  assert.match(editor, /if \(generation == 0 \|\| generation != processorRef\.signalUserActionId\(\)\)\s*\{\s*showActionRefusal \("That measurement has already ended\."\);\s*return;\s*\}\s*generation = processorRef\.signalUserGeneration\(\);/);
});
test('the time left comes from the native list, not from counting publications', () => {
  assert.ok(src('crates/kirin_hypha_ffi/src/measure_product_auto_begin.rs').includes('out.remaining_ms ='));
  const rust = src('crates/kirin_hypha_ffi/src/measure_product_program.rs');
  const cpp = src('juce_shell/src/signal/ProductSignalApi.h');
  assert.match(rust, /pub unfound: u32,[^}]*?pub remaining_ms: u32,\s*pub folds/);
  assert.match(cpp, /std::uint32_t unfound \{\};[^}]*?std::uint32_t remainingMs \{\};[\s\S]*?folds \{\}/);
  assert.ok(src('juce_shell/src/signal/ProductAutoRows.h').includes('out.plannedLeftMs = static_cast<double> (p.remainingMs);'));
  assert.ok(!/calibrate|invalid_/.test(src('juce_shell/src/measure/AutoMeasuredEta.h')));
});
