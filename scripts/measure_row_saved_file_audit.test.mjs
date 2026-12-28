import test from 'node:test';
import assert from 'node:assert/strict';
import {createHash} from 'node:crypto';
import * as savedAudit from './measure_row_saved_file_audit.mjs';
const {audit,compareLensObservation,compareSameMaterial}=savedAudit;
const a='a'.repeat(40),b='b'.repeat(40), h='a'.repeat(64);
const row=(id,unit,value)=>({id,unit,value,state:'measured',basis:{kind:'raw'},spread:null,curve:[]});
const ctx={hypha_version:'1.1.60',project_hash:'anonymous',pre_instance_id:'pre',post_instance_id:'post',wrapper:'vst3',sample_rate_hz:48000,buffer_frames:512};
const sound=()=>({...ctx,schema_version:1,source:{mode:'sound',start_sample:0,end_sample_exclusive:19200},plan:{id:'sound-lufs-m',duration_samples:19200},results:[row('pre_lufs_m','LUFS',-20),row('post_lufs_m','LUFS',-26),row('delta_lu','LU',-6)]});
const signal=()=>({...ctx,schema_version:1,source:{mode:'signal'},plan:{id:'signal-2',signal:'pink'},results:[row('pre_lufs_m','LUFS',-20),row('post_lufs_m','LUFS',-26),row('delta_lu','LU',-6),row('delay_1','samples',0)]});
const auto=(stopped=false,resume=false)=>({schema:'hypha.auto.v2',context:{...ctx,run:3,sample_rate:48000,...(resume?{resumed_runs:[1,2]}:{})},plan:[{},{}],states:['measured','not_measured'],completed:{1:{}},unavailable:stopped?{}:{2:'missing'},stopped});
const raw=x=>Buffer.from(JSON.stringify(x));
function csv(doc){const r=raw(doc),id='hypha.auto.v2:1.1.60:3:'+createHash('sha256').update(r).digest('hex');
 const head='identity,ordinal,plan,frequency_hz,level_cdbfs,take,receipt,gain_db,state,metric,unit,value,spread,basis,curve,x,pre,post,delta,low,high,x_unit,delta_unit,row_hz';
 const line=n=>[id,String(n),...Array(22).fill('')].join(',');
 const control=()=>{const f=[id,'0',...Array(22).fill('')];f[8]='control';f[9]='resumed_runs';f[11]='2';return f.join(',');};
 return Buffer.from([head,...(doc.context.resumed_runs?[control()]:[]),line(1),line(2)].join('\n'));
}
test('valid saved SOUND is facts, never normal acceptance',()=>{
 const out=audit(raw(sound()),null,{mode:'S',candidateCommit:a},{candidateCommit:a});
 assert.equal(out.grades.S2.state,'file_facts_only');assert.equal(out.grades.S1.state,'insufficient');assert.equal(out.grades.S3.state,'insufficient');assert.equal(out.releaseGrade,'not_assessed');
});
test('mixed saved identity and different version conflict, not a new grade',()=>{
 const x=raw(sound());
 assert.equal(audit(x,null,{mode:'S'},{rawSha256:h}).all.state,'contradiction');
 assert.equal(audit(x,null,{candidateCommit:a,mode:'S'},{candidateCommit:b}).all.state,'contradiction');
 const d=sound();d.results[2].value=0;assert.equal(audit(raw(d),null).all.state,'contradiction');
});
test('interrupted AUTO does not conclude full run; CSV identity separate',()=>{
 const d=auto(true),r=audit(raw(d),csv(d));assert.equal(r.grades.A2.state,'contradiction');assert.equal(r.f.unknown,1);assert.equal(r.link.state,'file_facts_only');
});
test('finished and resumed AUTO distinguish counts and paired CSV',()=>{
 const d=auto(false,true),r=audit(raw(d),csv(d));assert.equal(r.f.complete,true);assert.equal(r.f.resumeCount,2);assert.equal(r.link.state,'file_facts_only');
 assert.equal(audit(raw(d),Buffer.from('wrong')).grades.A3.state,'contradiction');
});
test('missing pair or metric does not become zero; SIGNAL has no product CSV',()=>{
 const x=signal(),out=audit(raw(x),null);assert.equal(out.link.state,'not_applicable');assert.equal(out.grades.G2.state,'file_facts_only');x.results.pop();assert.equal(audit(raw(x),null).all.state,'contradiction');
 const s=sound();delete s.pre_instance_id;assert.equal(audit(raw(s),null).all.state,'contradiction');
});
test('Lens exact value witness is separate from rounded display and ordinary acceptance',()=>{
 const r=audit(raw(sound()),null),o={rawSha256:r.actual.hash,mode:'S',rate:r.actual.rate,wrapper:r.actual.wrapper};
 assert.equal(compareLensObservation(r,o).state,'insufficient');
 assert.equal(compareLensObservation(r,{...o,rawSha256:h}).state,'contradiction');
 assert.equal(compareLensObservation(r,{...o,exactValues:{pre:-20,post:-26,delta:0,span:19200}}).state,'contradiction');
 assert.equal(compareLensObservation(r,{...o,exactValues:{pre:-20,post:-26,delta:-6,span:19200}}).state,'file_facts_only');
});
test('same material comparison requires separate same build and material witness',()=>{
 const r=audit(raw(sound()),null),w={materialSha256:h,candidateCommit:a};
 assert.equal(compareSameMaterial(r,r,w,{...w,candidateCommit:b}).state,'insufficient');
 assert.equal(compareSameMaterial(r,r,w,w).state,'reference_difference_only');
});
test('contradictory trial identity cannot turn into a successful Lens comparison',()=>{
 const bad=audit(raw(sound()),null,{mode:'S',candidateCommit:a},{candidateCommit:b});
 const obs={rawSha256:bad.actual.hash,mode:'S',rate:bad.actual.rate,wrapper:bad.actual.wrapper,exactValues:{pre:-20,post:-26,delta:-6,span:19200}};
 assert.equal(compareLensObservation(bad,obs).state,'contradiction');
});
test('contradictory trial identity cannot turn into same-material evidence',()=>{
 const ok=audit(raw(sound()),null,{mode:'S',candidateCommit:a},{candidateCommit:a});
 const bad=audit(raw(sound()),null,{mode:'S',candidateCommit:a},{candidateCommit:b});
 const w={materialSha256:h,candidateCommit:a};
 assert.equal(compareSameMaterial(ok,bad,w,w).state,'contradiction');
});
test('SIGNAL with measured PRE POST delta must agree arithmetically',()=>{
 const d=signal();d.results[2].value=0;
 assert.equal(audit(raw(d),null).all?.state,'contradiction');
});
test('invalid UTF-8 must not be silently replaced in saved-result identity',()=>{
 const d=sound();d.project_hash='anonymous';
 const x=Buffer.concat([Buffer.from(JSON.stringify(d).replace('anonymous','anonPLACEHOLDER')),Buffer.alloc(0)]);
 const raw=Buffer.concat([x.subarray(0,x.indexOf('PLACEHOLDER')),Buffer.from([0xff]),x.subarray(x.indexOf('PLACEHOLDER')+'PLACEHOLDER'.length)]);
 assert.equal(audit(raw,null).all?.state,'contradiction');
});
test('extra blank CSV record is not erased by trimming the file',()=>{
 const d=auto(false,true),x=Buffer.concat([csv(d),Buffer.from('\n\n')]);
 assert.equal(audit(raw(d),x).link.state,'contradiction');
});
test('numeric pair identity is not a saved file identity',()=>{
 const d=sound();d.pre_instance_id=123;
 assert.equal(audit(raw(d),null).all?.state,'contradiction');
});
test('SOUND interval length is relative to an arbitrary nonzero project position',()=>{
 const d=sound();d.source.start_sample=96000;d.source.end_sample_exclusive=115200;
 const out=audit(raw(d),null,{mode:'S'});
 assert.equal(out.f?.span,19200);
 assert.equal(out.grades?.S2.state,'file_facts_only');
 d.source.end_sample_exclusive+=1;
 assert.equal(audit(raw(d),null,{mode:'S'}).all?.state,'contradiction');
});
test('AUTO terminal accounting cannot mark an absent item measured',()=>{
 const d=auto(false,false);d.states[1]='measured';
 assert.equal(audit(raw(d),null).all?.state,'contradiction');
 const e=auto(true,false);e.states[1]='measured';
 assert.equal(audit(raw(e),null).all?.state,'contradiction');
});
test('AUTO receipt accounting is cumulative and must be arithmetically consistent',()=>{
 const d=auto(false,false);
 d.reports={1:{measured:1,missing:0,total:2,finished:false},2:{measured:1,missing:1,total:2,finished:true}};
 assert.equal(audit(raw(d),null).f?.complete,true);
 d.reports[2].missing=2;
 assert.equal(audit(raw(d),null).all?.state,'contradiction');
 d.reports[2].missing=1;d.reports[2].finished=false;
 assert.equal(audit(raw(d),null).all?.state,'contradiction');
});
test('AUTO cannot coerce unrecognized state to otherCompleted',()=>{
 const d=auto(false,false);d.states[0]='unknown_state';
 assert.equal(audit(raw(d),null).all?.state,'contradiction');
});

test('Record exact slot list count must match public frames; old omitted lists remain unknown',()=>{
 const record={frames:[{t_ms:100},{t_ms:200}],trace_slot_positions:[4800,9600],dropped_samples:0,integrity_degraded:false};
 assert.equal(savedAudit.auditRecordFacts(record).state,'file_facts_only');
 record.trace_slot_positions.pop();assert.equal(savedAudit.auditRecordFacts(record).state,'contradiction');
 delete record.trace_slot_positions;assert.equal(savedAudit.auditRecordFacts(record).state,'insufficient');
});
test('Record dropped samples and pass summary count preserve source arithmetic',()=>{
 const record={frames:[{}],trace_slot_positions:[4800],dropped_samples:1,integrity_degraded:false};
 assert.equal(savedAudit.auditRecordFacts(record).state,'contradiction');
 record.integrity_degraded=true;record.keep_passes=[{frames:100,summary_frames:101}];
 assert.equal(savedAudit.auditRecordFacts(record).state,'contradiction');
 record.keep_passes[0].summary_frames=100;assert.equal(savedAudit.auditRecordFacts(record).state,'file_facts_only');
});
test('Record PLR cannot be reconstructed from frame peaks; absent session facts stay unknown',()=>{
 const record={frames:[{true_peak:-2}],trace_slot_positions:[4800],lufs_i:-14,plr:7};
 const r=savedAudit.auditRecordFacts(record);assert.equal(r.state,'file_facts_only');
 assert.equal(r.plrArithmetic,'unverified_session_peak_not_serialized');
});

test('25 columns require exact reason, old 24 coverage unchanged',()=>{
 const d=auto(false), old=csv(d).toString().split('\n');
 const upgraded=(r)=>Buffer.from(old.map((line,i)=>{if(i===2){const fields=line.split(',');fields[8]='not_measured';line=fields.join(',');}return line+','+(i===0?'reason':i===2?r:'')}).join('\r\n')+'\r\n');
 assert.equal(audit(raw(d),csv(d)).link.state,'file_facts_only');
 assert.equal(audit(raw(d),upgraded(d.unavailable[2])).link.state,'file_facts_only');
 assert.equal(audit(raw(d),upgraded('incorrect')).link.state,'contradiction');
 assert.equal(audit(raw(d),Buffer.from(upgraded(d.unavailable[2]).toString().replace('row_hz,reason','reason,row_hz'))).link.state,'contradiction');
});
