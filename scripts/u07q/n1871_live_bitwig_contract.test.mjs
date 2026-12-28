import test from 'node:test';import assert from 'node:assert/strict';import {readFileSync} from 'node:fs';import {createHash} from 'node:crypto';
const read=p=>readFileSync(new URL('../../'+p,import.meta.url),'utf8');
test('normal approved family table is exactly the twelve frozen rows',()=>{
 const s=read('crates/kirin_measure/src/measure_probe_qualification.rs');
 const a=s.indexOf('const APPROVED_FAMILIES:');
 const table=s.slice(a,s.indexOf('\n];',a)+3);
 assert.equal(createHash('sha256').update(table).digest('hex'),'a38d2acc214bb436922939eb1017f827635486c44204c559a59679e080676310');
 assert.equal((table.match(/ApprovedFamily \{/g)||[]).length,12);
 assert.match(s,/#\[cfg\(feature = "u07q"\)\]\s*pub fn qualification_pair/);
 const privateLane=s.slice(s.indexOf('pub fn qualification_pair'));
 assert.match(privateLane,/Wrapper::Vst3, name\)\s*if mac && canonical_executable\(HostFamily::Bitwig, HostPlatform::MacOs, name\) =>\s*(?:\{\s*)?true/);
});
test('missing local Bitwig role records a refusal only, before preparation',()=>{
 const s=read('juce_shell/src/u07q/Controller.cpp');
 assert.match(s,/blocking_reason", "role_not_visible_in_this_process"/);
 const guard=s.indexOf('if (! processor.localBlindPairBinding (pair))');
 assert(guard>0&&guard<s.indexOf('auto run = makeRun'));
 assert.match(s,/missingRole \("selected PRE"\)/);
 assert.match(s,/if \(! p\) return bitwig \? missingRole/);
});
