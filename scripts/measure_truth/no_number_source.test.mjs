import test from 'node:test';import assert from 'node:assert/strict';import fs from 'node:fs';
const read=p=>fs.readFileSync(p,'utf8');
test('AUTO proof at native UI export and Rust ingress',()=>{
 assert.match(read('juce_shell/src/signal/ProductAutoExport.h'),/export_proof::mask/);
 const s=read('crates/kirin_hypha_ffi/src/measure_display_auto_bin.rs');assert.match(s,/reason.is_empty\(\)/);assert.match(s,/post=None; delta=None/);assert.match(s,/pre=pre.filter/);
});
test('AUTO saved curve and derived curve validate per state',()=>{
 const s=read('crates/kirin_measure/src/measure_auto_file.rs');assert.match(read('crates/kirin_measure/src/measure_auto_bin_proof.rs'),/fn proof_consistent/);assert.match(s,/!b.proof_consistent\(\)/);
 assert.match(read('crates/kirin_measure/src/measure_auto_derived_curves.rs'),/b.proof_consistent\(\)/);
});
test('No empty reason in ordinary plot or Rust status',()=>{
 assert.match(read('juce_shell/src/measure/SignalResultPainter.cpp'),/p.missingReason.isNotEmpty\(\)\?p.missingReason/);
 assert.match(read('crates/kirin_measure/src/measure_presentation.rs'),/NotMeasured => \(Mark::Empty, Some\("NOT MEASURED"\)\)/);
});
