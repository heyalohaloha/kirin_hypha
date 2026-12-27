import test from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
const read=p=>readFileSync(new URL('../'+p,import.meta.url),'utf8');
const src=p=>read('juce_shell/src/'+p);
test('retired NOTE has no footer slot, menu entry, callback, title or keyboard action',()=>{
 const footer=src('HyphaObservatoryViewFooter.cpp'),view=src('HyphaObservatoryView.cpp'),ops=src('PluginEditorOperations.cpp');
 // Never shown and without an action, so there is no disabled state (and no reason) to explain.
 assert.match(footer,/void View::setNoteAvailability[\s\S]*?noteButton.setVisible \(false\);[\s\S]*?noteButton.setTitle \(\{\}\)/);
 for (const text of [footer,view]) assert.doesNotMatch(text,/noteButton.set(?:Visible|Enabled) \((?!false\))/);
 assert.doesNotMatch(footer,/visible\s*=\s*\{[^}]*noteButton/);
 assert.doesNotMatch(ops,/menu.addItem \(22,|OsTrialMenuPlace::note|observatoryView.onNote/);
 assert.match(ops,/else if \(result == 22\) return;/);
 assert.doesNotMatch(view,/noteButton.onClick/);
 assert.doesNotMatch(src('PluginEditorObservatory.cpp'),/onNote|HyphaObservatoryNoteDialog/);
 assert.doesNotMatch(src('HyphaObservatoryView.h'),/std::function<void\(\)> onNote/);
 for (const p of ['HyphaJapaneseObservatory.cpp','HyphaJapaneseMenus.cpp'])assert.doesNotMatch(src(p),/NOTE requires an active Record|Add NOTE at current position|NOTE requires Kirin OS/);
});
test('older identity and files remain separate from a new recording, and internal stop is retained',()=>{
 const legacy=read('crates/kirin_hypha_ffi/src/legacy_nih_state.rs'),state=src('PluginProcessorState.cpp');
 assert.match(legacy,/obsolete_record_fields_cannot_supply_or_replace_a_saved_pair/);
 assert.match(legacy,/keep_phase.*all_keep.*recording/);
 assert.match(legacy,/assert_eq!\(field\(&state, "pair_pre_name"\), "2Mix"\)/);
 assert.doesNotMatch(state,/(?:setAttribute|setProperty)\s*\(\s*"(?:keep|keep_phase|all_keep|record_keep)"/i);
 assert.match(src('HyphaObservatoryViewFooter.cpp'),/stopButton.setVisible \(role == Role::post && recordActive/);
 assert.match(read('docs/manual/record.md'),/does not delete previously saved Record files/);
 assert.match(read('docs/manual/record.md'),/former in-plug-in NOTE entry is not offered/);
});
test('unsupported retired Watch requests have source-only pure fixture candidates',()=>{
 const policy=read('crates/kirin_measure/src/watch_link/request_decision.rs');
 assert.match(policy,/registry.iter\(\).find\(\|\(kind, _\)\| \*kind == request.kind\) else \{\s*return reject\(Code::Unsupported\);/);
 const fixture=read('crates/kirin_measure/src/watch_link/request_contract_fixture/request_candidate_tests.rs');
 assert.match(fixture,/for retired in \["keep\/1", "all_keep\/1", "record\/1", "note\/1"\]/);
 assert.match(fixture,/data\["kind"\] = json!\(retired\);\s*decline\(Code::Unsupported/);
 assert.match(read('docs/hypha_watch_link_v1.md'),/does not accept audio, pairing, Record, save, or other-window actions/);
});
