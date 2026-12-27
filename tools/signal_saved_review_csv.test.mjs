import test from 'node:test';
import assert from 'node:assert/strict';
import {reviewCsv} from './signal_saved_review_csv.mjs';
const sha='a'.repeat(64);
const pairs1=[['pre_peak_dbfs','dBFS',-18],['gain','dB',0],['thd','dB',-120],['delay_1','samples',0],['delay_2','samples',0],['delay_3','samples',0]];
const pairs2=[['pre_lufs_m','LUFS',-20],['post_lufs_m','LUFS',-26],['delta_lu','LU',-6],['delay_1','samples',0]];
function f(id,signal,rate=44100){const pairs=id==='signal-1'?pairs1:pairs2;
 return {schema_version:1,source:{mode:'signal'},sample_rate_hz:rate,plan:{id,signal,levels_dbfs:[-18],frequencies_hz:signal==='pink'?[]:[1000],duration_samples:rate,repeats:id==='signal-1'?3:1},results:pairs.map(([id,unit,value])=>({id,unit,value,spread:null,state:'measured',basis:{kind:'raw'},curve:[]}))};
}
function read(line){const res=[];let s='',quoted=false;for(let i=0;i<line.length;i++){const ch=line[i];if(ch==='"'){if(quoted&&line[i+1]==='"'){s+='"';i++;}else quoted=!quoted;}else if(ch===','&&!quoted){res.push(s);s='';}else s+=ch;}res.push(s);return res;}
for(const [id,wave] of [['signal-1','sine'],['signal-2','sine'],['signal-2','pink']])for(const sr of [44100,96000])test(id+' '+wave+' '+sr+' values and state roundtrip',()=>{
 const doc=f(id,wave,sr), out=reviewCsv(doc,sha).trimEnd().split('\n').map(read);const keys=out.shift();
 const rows=out.map(row=>Object.fromEntries(keys.map((key,i)=>[key,row[i]])));
 assert.equal(rows.length,doc.results.length);
 for(const r of rows){const m=doc.results.find(x=>x.id===r.metric_id);assert.equal(Number(r.value),m.value);assert.equal(r.unit,m.unit);assert.equal(r.state,m.state);assert.equal(Number(r.rate_hz),sr);assert.equal(Number(r.body_frames),doc.plan.duration_samples);assert.deepEqual(JSON.parse(r.basis_json),m.basis);assert.deepEqual(JSON.parse(r.frequencies_hz_json),doc.plan.frequencies_hz);}
});
test('varying evidence kept, absent value blank; zero remains distinct',()=>{
 const doc=f('signal-1','sine'), m=doc.results[1];m.state='varying';m.value=null;m.spread=2;m.evidence={kind:'varying',min:-1,max:1};
 const lines=reviewCsv(doc,sha).trimEnd().split('\n').map(read);
 const [header,...rows]=lines;
 const q=Object.fromEntries(header.map((k,i)=>[k,rows[1][i]]));
 assert.equal(q.value,'');assert.equal(q.nonmeasured_explanation_status,'state_only_reason_not_serialized');assert.deepEqual(JSON.parse(q.evidence_json),m.evidence);
 assert.equal(rows[3][header.indexOf('value')],'0');
});
test('wrong plan, mode, duplicated metric, unavailable zero, absent metric rejected',()=>{
 let x=f('signal-1','sine');x.plan.signal='pink';assert.throws(()=>reviewCsv(x,sha));
 x=f('signal-2','sine');x.source.mode='sound';assert.throws(()=>reviewCsv(x,sha));
 x=f('signal-1','sine');x.results[1]=x.results[0];assert.throws(()=>reviewCsv(x,sha));
 x=f('signal-1','sine');x.results[1].state='not_measured';assert.throws(()=>reviewCsv(x,sha));
 x=f('signal-2','pink');x.results.pop();assert.throws(()=>reviewCsv(x,sha));
});
