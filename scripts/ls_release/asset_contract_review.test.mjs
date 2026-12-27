import test from 'node:test';
import assert from 'node:assert/strict';
import {createHash} from 'node:crypto';
import {review} from './asset_contract_review.mjs';
const sha=x=>createHash('sha256').update(x).digest('hex');
const previous='a'.repeat(40),candidate='b'.repeat(40);
const paths=['asset/a.png','asset/b.png','asset/c.png','asset/d.png'];
const cmake=paths=>'set(KIRIN_HYPHA_DATA_SOURCES\n'+paths.map(x=>' ${CMAKE_CURRENT_SOURCE_DIR}/../'+x).join('\n')+')\nset(KIRIN_HYPHA_KIMERA_EMBEDDED 0)\njuce_add_binary_data(KirinHyphaData SOURCES ${KIRIN_HYPHA_DATA_SOURCES})\nset(KIRIN_HYPHA_WIDGETS_SOURCE src/x.cpp)\n';
function fixture({add=false,replace=false,missing=false,append=''}={}){
 const files=new Map(),a=cmake(paths),b=cmake(add?[...paths,'asset/e.png']:paths)+append;
 const assets=paths.map(p=>({path:p,status:'verified',sha256:sha(p),allowedUses:['binary','preview','source'],rightsEvidence:'TEST ONLY'}));
 const reg=JSON.stringify({schema:'hypha-asset-distribution-registry-v1',assets,embedContractSha256:sha(a)});
 for(const [commit,content] of [[previous,a],[candidate,b]]){
  files.set(commit+':juce_shell/CMakeLists.txt',Buffer.from(content));
  files.set(commit+':docs/provenance/asset_distribution_registry.json',Buffer.from(reg));
  for(const p of paths)files.set(commit+':'+p,Buffer.from(replace&&commit===candidate&&p===paths[0]?'changed bytes':p));
 }
 if(add)files.set(candidate+':asset/e.png',Buffer.from('test addition'));
 const read=(id,p)=>{if(missing&&id===candidate)throw Error('missing commit');const x=files.get(id+':'+p);if(!x)throw Error('missing source');return x;};
 const patch=(id,next,p)=>append?append.split('\n').filter(Boolean).map(x=>'+'+x).join('\n'):'';
 return {previous,candidate,read,patch,modules:()=>[]};
}
test('extra embedded asset is reported and cannot emit a candidate hash',()=>{
 const r=review(fixture({add:true}));assert.equal(r.embedded.added.length,1);assert.equal(r.decision,'許諾の確認が要る');assert.ok(!Object.hasOwn(r,'newEmbedContractSha256'));
});
test('one byte change remains a hold even if declaration unchanged',()=>{
 const r=review(fixture({replace:true}));assert.equal(r.embedded.changed.length,1);assert.ok(!Object.hasOwn(r,'newEmbedContractSha256'));
});
test('test-only CMake additions with same four assets produce only a maintainer review hash',()=>{
 const r=review(fixture({append:'add_executable(t test.cpp)\nadd_test(NAME t COMMAND t)\ntarget_link_libraries(t PRIVATE lib)\n'}));
 assert.equal(r.embedded.changed.length,0);assert.ok(r.sameFour);assert.match(r.newEmbedContractSha256,/^[0-9a-f]{64}$/);
 assert.equal(r.nonEmbeddingCmake.add_test.added,1);assert.equal(r.nonEmbeddingCmake.add_executable.added,1);assert.equal(r.nonEmbeddingCmake.target_link.added,1);assert.equal(r.distributionApproved,false);
});
test('missing commit throws without a candidate hash',()=>{
 assert.throws(()=>review(fixture({missing:true})),/missing commit/);
 assert.throws(()=>review({...fixture(),candidate:'--help'}),/exact local commit IDs required/);
});
test('unrecognized extra include or embed mutation cannot silently receive a review hash',()=>{
 const r=review(fixture({append:'include(cmake/Unreviewed.cmake)\n'}));
 assert.equal(r.decision,'許諾の確認が要る');assert.ok(!Object.hasOwn(r,'newEmbedContractSha256'));
});
