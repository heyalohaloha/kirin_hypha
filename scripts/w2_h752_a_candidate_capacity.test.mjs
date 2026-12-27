import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
const root=new URL('../',import.meta.url);
const source=(p)=>fs.readFileSync(new URL(p,root),'utf8');
test('PRE and POST use same bounded vector-refill helper, not fixed 32-entry arrays',()=>{
 const s=source('juce_shell/src/PluginProcessorCandidates.cpp');
 assert.doesNotMatch(s,/constexpr size_t kCap = 32/);
 assert.match(s,/readPairRows<KirinPreCandidateV2>/);
 assert.match(s,/readPairRows<KirinPostPairClaimV2>/);
 const h=source('juce_shell/src/HyphaPairCandidateBuffer.h');
 assert.match(h,/std::vector<Row>/);
 assert.match(h,/maximumCapacity = 512/);
 assert.match(h,/capacity \*= 2/);
 assert.match(h,/count < capacity/);
});
test('Incomplete candidate or claims snapshots cannot offer a selectable row',()=>{
 const menu=source('juce_shell/src/PluginEditorMenu.cpp');
 assert.match(menu,/const bool choicesComplete = preComplete && claimsComplete/);
 assert.match(menu,/labelEnabled\.add \(choicesComplete && ! inUse\)/);
 assert.match(menu,/if \(! choicesComplete && result >= 100/);
 assert.match(menu,/! claimsComplete \|\| claimedByOtherPost/);
 const ab=source('juce_shell/src/CandidateCompareMenu.h');
 assert.match(ab,/if \(! preComplete \|\| ! claimsComplete\)/);
});
test('bounded FFI model retains all rows below cap, marks 512 and 600 incomplete',()=>{
 function read(n){for(let cap=32;;cap*=2){let count=Math.min(n,cap);if(count<cap||cap===512)return {count,complete:count<cap};}}
 for(const n of [1,31,32,33,40,100,511]){const r=read(n);assert.deepEqual(r,{count:n,complete:true});}
 for(const n of [512,600])assert.deepEqual(read(n),{count:512,complete:false});
 assert.equal(Math.min(33,32),32);assert.equal(Math.min(40,32),32);
});
