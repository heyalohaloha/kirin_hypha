import test from 'node:test';
import assert from 'node:assert/strict';
import {readSplitSource as readFileSync} from './h830/read_split_source.mjs';
const r=f=>readFileSync('crates/kirin_measure/src/'+f,'utf8');
const c=f=>readFileSync('juce_shell/src/'+f,'utf8');
test('one transport and decoder ATTACK size, compile-time maximum check, namespace v5 not v4',()=>{
 const t=r('analysis_exchange_transport.rs'),w=r('analysis_exchange_windows.rs'),a=r('attack_exchange_codec.rs');
 assert.match(t,/pub\(crate\) const ATTACK_SNAPSHOT_MAX_BYTES: u64 = 262_144/);
 assert.match(w,/ATTACK_CAPACITY: usize = super::ATTACK_SNAPSHOT_MAX_BYTES as usize/);
 assert.match(a,/pub\(super\) use crate::analysis_exchange_transport::ATTACK_SNAPSHOT_MAX_BYTES/);
 assert.match(a,/ATTACK_OBSERVATION_WORST_CASE_BYTES <= ATTACK_SNAPSHOT_MAX_BYTES as usize/);
 assert.match(w,/KirinHyphaAnalysis-v5-/);
 assert.doesNotMatch(w,/"Local\\\\KirinHyphaAnalysis-v4-/);
 assert.match(w,/format!\("\{name\}-access"\)/);
});
test('both transport branches reject oversize before any write; native fixture reads bit-identical max',()=>{
 const t=r('analysis_exchange_transport.rs'),a=r('attack_exchange_codec_tests.rs'),p=r('analysis_exchange_prefix_tests.rs');
 const check=t.indexOf('bytes.len() as u64 > ATTACK_SNAPSHOT_MAX_BYTES');
 assert.ok(check>0 && check<t.indexOf('#[cfg(windows)]',check));
 assert.match(t,/ATTACK analysis snapshot exceeds transport capacity/);
 assert.match(a,/assert_eq!\(bytes.len\(\), ATTACK_OBSERVATION_WORST_CASE_BYTES\)/);
 assert.match(a,/write_attack_snapshot\(directory.path\(\), &bytes\).unwrap\(\)/);
 assert.match(a,/assert_eq!\(recovered, bytes\)/);
 assert.match(p,/exact.len\(\) \+ 1/);
 assert.match(p,/ErrorKind::InvalidInput/);
 assert.match(p,/Some\(exact\)\s*\)/); // rustfmt が行を分ける
});
test('mixed build guard still refuses exact old PRE and carries existing bilingual stopped Measure reason',()=>{
 const e=c('signal/ProductControllerObserve.h'),r=c('signal/ProductRegistry.cpp'),m=c('measure/MeasureLayout.h'),j=c('HyphaJapaneseMeasureStops.cpp');
 assert.match(e,/HYPHA_SOURCE_COMMIT ":" HYPHA_SOURCE_STATE ":" JucePlugin_VersionString/);
 assert.match(r,/std::strcmp \(id.build, HYPHA_SOURCE_COMMIT ":" HYPHA_SOURCE_STATE ":" JucePlugin_VersionString\)/);
 assert.match(r,/PAIR_BUILD_MISMATCH/);
 assert.match(c('signal/ProductBlockMessage.h'),/PAIR_BUILD_MISMATCH.*BLOCKED PRE POST BUILD MISMATCH/);
 assert.match(m,/BLOCKED PRE POST BUILD MISMATCH.*PRE\/POST version mismatch/);
 assert.match(j,/PREとPOSTの版が違う/);
});
test('independent size arithmetic shows old Windows capacity was not sufficient',()=>{
 const max=92+1200*12+600*24+240*460+4+240*(20+8+8+8+20+2*(96+64))+(160+240*(48+20));
 assert.equal(max,247936);assert.ok(max>196608&&max<=262144);
 const caps=[2048,2048,16384,4096,262144,4096,2048];
 assert.equal(caps.reduce((n,c)=>n+Math.ceil((4+c)/64)*64,0),293312);
});
