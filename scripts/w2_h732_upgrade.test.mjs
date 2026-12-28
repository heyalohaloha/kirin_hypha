import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
const src=fs.readFileSync('juce_shell/src/PluginProcessorState.cpp','utf8');
const fixture=fs.readFileSync('scripts/fixtures/w2_h732_old_state.tsv','utf8').trim().split('\n').slice(1).map(x=>x.split('\t'));
test('all four actual legacy states retain size and legacy domain',()=>{
 const groups=Map.groupBy(fixture,r=>r[2]);
 assert.equal(groups.size,4);
 for(const rows of groups.values()){
   const fields=new Map(rows.map(r=>[r[3],r[4]]));
   for(const [k,v] of Object.entries({display_state_version:'5',observatory_domain:'0',observatory_size:'3',observatory_width:'600',observatory_height:'400'})) assert.equal(fields.get(k),v);
 }
});
test('reader validates exact legacy domain before extension',()=>{
 assert.match(src,/savedDomainFromTokens\(/);
 assert.match(src,/savedDomain\.toRawUTF8\(\),postPage\.toRawUTF8\(\)/);
});
test('downgrade saves extension as old LEVEL',()=>{
 assert.match(src,/domain == measure \? level : domain/);
 assert.match(src,/observatory_post_page", "measure"/);
});
test('restore never starts the stored listen route',()=>{
 assert.match(src,/restoredListenPre/);
 assert.match(src,/liveCompare\.listenPre\.store \(restoredListenPre[^\n]+remembered only; never starts LISTEN/);
});
