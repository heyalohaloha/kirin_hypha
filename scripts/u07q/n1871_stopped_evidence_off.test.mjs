import test from 'node:test';import assert from 'node:assert/strict';import fs from 'node:fs';import {createHash} from 'node:crypto';
const root=new URL('../../',import.meta.url);
const read=name=>fs.readFileSync(new URL(name,root),'utf8');
// ProductPair ordinary digest is the exact clean 3-way merge of the approved
// ordinary paths at 8d60d2e26 and faac31d1b, base 1998e7ca7; it equals
// 5100baf4b and b879d7d381 after diagnostic blocks are erased.
// Updated after B-13007 (the end cause names the missing return side) and B-13059
// (witness trip row). Both are ordinary product changes outside the diagnostic blocks.
// Updated for 1.1.60: every change since those digests is an ordinary product commit,
// ProductRenderClock.h: B-13061, B-13068, B-13081 (order of callback exits, not thread identity);
// ProductPair.h: B-13068, B-13099, B-13317, B-13358, B-13427, B-13428, B-13604 (a test-only reader name);
// ProductAdmissionDiag.cpp: B-13061, B-13068, B-13317, B-13333, B-13357, B-13427..B-13429.
// The blocks in ProductPair.h and ProductAdmissionDiag.cpp are unchanged. In the clock's
// terminalRelativeSnapshot (diagnostic only), B-13068 made sameProcessing follow `continuous`,
// because a changed worker no longer breaks the window while a changed processing kind still does.
const baseline=['7dd707072403a05736f32d2bb3450949fed55d1cb761ba0e783e19cc03882543','393d2027b58036a6a2856fc4636875a98017c68840bee5447fc5adeee78a59e6','0cd67e00ee366a027de415a567cb188d9b9144330b442a64c722886e96c92c16'];
const macro='KIRIN_HYPHA_STOPPED_EVIDENCE';
const erase=text=>{let depth=0;const out=[];for(const line of text.split('\n')){
 if(!depth&&line.trim()==='#if defined ('+macro+')'){depth=1;continue}
 if(depth){if(/^\s*#if\b/.test(line))depth++;else if(/^\s*#endif\b/.test(line))depth--;continue}
 out.push(line)
}assert.equal(depth,0);return out.join('\n')};
test('default-OFF conditional source is byte-identical in three ordinary files',()=>{
 for(const [i,name] of ['juce_shell/src/signal/ProductRenderClock.h','juce_shell/src/signal/ProductPair.h','juce_shell/src/signal/ProductAdmissionDiag.cpp'].entries()){
  assert.equal(createHash('sha256').update(erase(read(name))).digest('hex'),baseline[i],name);
 }
 assert.match(read('juce_shell/CMakeLists.txt'),/option\(KIRIN_HYPHA_STOPPED_EVIDENCE "[^"]+" OFF\)/);
});
test('ordinary changes are not erased with a diagnostic block',()=>{
 const text=read('juce_shell/src/signal/ProductPair.h');
 assert.notEqual(createHash('sha256').update(erase(text+'\n// ordinary change')).digest('hex'),baseline[1]);
 assert.equal(erase('ordinary\n#if defined (KIRIN_HYPHA_STOPPED_EVIDENCE)\ndiagnostic\n#endif\nend'),'ordinary\nend');
});
test('only a retired exact window is read; writer stays outside existing registry',()=>{
 const clock=read('juce_shell/src/signal/ProductRenderClock.h'),pair=read('juce_shell/src/signal/ProductPair.h');
 assert.match(clock,/relative.use_count\(\) != 1[\s\S]*relative->retiredEvidence/);
 assert.match(clock,/edges\[1\]\.offset \+ frames != out.closed/);
 assert.match(pair,/lifetime->reclaimed.load\(\)[\s\S]*stopped_evidence::enqueue/);
 assert.match(read('juce_shell/src/signal/ProductAdmissionDiag.cpp'),/void appendWaitCauses\(\)\s*\{\s*#if defined \(KIRIN_HYPHA_STOPPED_EVIDENCE\)\s*stopped_evidence::flush/);
 const writer=read('juce_shell/src/signal/ProductStoppedEvidence.h');
 assert.match(writer,/storage::write_guard::permitMutation[\s\S]*storage::writeText/);
 assert.match(writer,/q\.overflow\.store\(true\)|q\.overflow\.store \(true\)/);
});
