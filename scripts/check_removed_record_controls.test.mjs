import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
const seen = (s, r) => r.test(s);
const control = /(?:addItem|setButtonText|setTitle|setText)\s*\([^\n]*(?:"KEEP"|"ALL KEEP"|"START RECORD")/i;
const persisted = /(?:setAttribute|setProperty)\s*\(\s*"(?:keep|keep_phase|all_keep|record_keep)"/i;
const at = (f) => readFileSync(new URL('../'+f,import.meta.url),'utf8');

test('retired controls are not exposed by these ordinary current controls',()=>{
  for (const source of ['juce_shell/src/HyphaObservatoryLiveCompare.cpp','juce_shell/src/HyphaObservatoryViewLayout.cpp'])
    assert.equal(seen(at(source),control),false,source);
  assert.equal(seen('menu.addItem(7, "All Keep")',control),true);
  assert.equal(seen('i18n::tr("Keep playback stopped")',control),false);
});
test('retired state is not written; older records are distinct',()=>{
  assert.equal(seen(at('juce_shell/src/PluginProcessorState.cpp'),persisted),false);
  assert.equal(seen('root.setAttribute("keep_phase", 3)',persisted),true);
  assert.match(at('crates/kirin_hypha_ffi/src/legacy_nih_state.rs'),/obsolete_record_fields_cannot_supply_or_replace_a_saved_pair/);
  assert.match(at('docs/hypha_watch_link_v1.md'),/not a new recording control in Hypha/);
});
