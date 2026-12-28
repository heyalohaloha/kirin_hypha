import test from 'node:test';
import assert from 'node:assert/strict';
import {mkdtempSync,writeFileSync,readFileSync,rmSync} from 'node:fs';
import {tmpdir} from 'node:os';
import {join} from 'node:path';
import {createHash} from 'node:crypto';
import {verifyCard,cardTsv} from './device_round.mjs';
import {audit} from './measure_row_saved_file_audit.mjs';
const cards=JSON.parse(readFileSync(new URL('./device_round_verify_rows.json',import.meta.url)));
const h=b=>createHash('sha256').update(b).digest('hex');
const candidateCommit='a'.repeat(40),candidate='1.1.60',time='2026-12-01T00:00:01Z';
const metric=(id,unit,value)=>({id,unit,value,state:'measured',basis:{kind:'raw'},spread:null,curve:[]});
const header='identity,ordinal,plan,frequency_hz,level_cdbfs,take,receipt,gain_db,state,metric,unit,value,spread,basis,curve,x,pre,post,delta,low,high,x_unit,delta_unit,row_hz';
function save(dir,path,data){const b=Buffer.isBuffer(data)?data:Buffer.from(JSON.stringify(data));writeFileSync(join(dir,path),b);return {path,sha256:h(b)};}
function make(dir,c,s,row){
 const run={mode:s.mode,run:s.mode==='A'?'7':'run-'+s.mode,candidateCommit,candidate,host:c.daw,os:c.os,wrapper:c.format,rate:48000,buffer:480,time};
 const common={hypha_version:candidate,daw:c.daw,os:c.os,wrapper:c.format.toLowerCase(),sample_rate_hz:48000,buffer_frames:480,measured_at_unix_ms:Date.parse(time),project_hash:'synthetic',pre_instance_id:'pre',post_instance_id:'post'};
 const facts={ordinaryEntry:true,started:true,materialSha256:'b'.repeat(64),transportStopped:true,sameTrialPrePost:true,intervalAndUnits:true,ordinarySave:true,handoffFolderConfirmed:true,ordinaryLens:true,
 preLoaded:true,postLoaded:true,comparisonMenu:true,selectedApp:'appA',selectedRoleMatches:true,outputApp:'appA',independentOutput:true,beforeApp:'appA',afterApp:'appA',correctionDb:0,sameAppMatchedAudio:true,comparisonStatePreserved:true,sameOutputAudio:true,dawOutput:true,noAppOutput:true,normalDawScreen:true,staleCNotice:false,staleInitialBadge:false,candidateScreen:true};
 if(row.id.endsWith('-5')){facts.afterApp='appB';facts.outputApp='appB';}
 let doc,csv;
 if(s.mode==='S')doc={...common,schema_version:1,source:{mode:'sound',start_sample:12,end_sample_exclusive:19212},plan:{id:'sound-lufs-m',signal:null,duration_samples:19200},results:[metric('pre_lufs_m','LUFS',-20),metric('post_lufs_m','LUFS',-26),metric('delta_lu','LU',-6)]};
 if(s.mode==='G')doc={...common,schema_version:1,source:{mode:'signal'},plan:{id:'signal-2',signal:'pink'},results:[metric('pre_lufs_m','LUFS',-20),metric('post_lufs_m','LUFS',-26),metric('delta_lu','LU',-6),metric('delay_1','samples',0)]};
 if(s.mode==='A')doc={schema:'hypha.auto.v2',condition_name:'AUTO',context:{...common,host:c.daw,run:7,pair_epoch:2,sample_rate:48000},
 plan:[{Static:1000}],stopped:false,states:['measured'],completed:{1:{recipe:{cell:{Static:1000},plan:11,actual_hz:1000,level_cdbfs:-3600},receipts:[77],evidence:[{point:{ordinal:1,run:7}}],values:[0]}},reports:{1:{ordinal:1,plan_id:11,session:7,pair_epoch:2,metrics:[{name:'m',unit:'dBFS',basis:'aligned',value:-36,spread:0,range:[-36,-36],state:'measured'}]}},unavailable:{},curves:[]};
 if(doc){const b=Buffer.from(JSON.stringify(doc));run.raw=save(dir,'sample.hyphameasure',b);
  if(s.mode==='A'){const id='hypha.auto.v2:1.1.60:7:'+h(b),make=x=>[id,...Array.from({length:23},(_,k)=>x[k+1]??'')].join(',');
   csv=Buffer.from([header,make({1:1,2:11,3:1000,4:-3600,5:1,6:77,7:0,8:'measured',9:'capture_gain',10:'dB',11:0,13:'aligned'}),make({1:1,2:11,3:1000,4:-3600,8:'measured',9:'m',10:'dBFS',11:-36,12:0,13:'aligned',19:-36,20:-36})].join('\r\n')+'\r\n');
   run.csv=save(dir,'sample.csv',csv);}
  const f=audit(b,csv,null).f;
  facts.savedSha256=h(b);
  facts.lens={rawSha256:h(b),mode:s.mode,rate:48000,wrapper:common.wrapper,exactValues:s.mode==='S'?{pre:f.pre,post:f.post,delta:f.delta,span:f.span}:s.mode==='G'?{rows:f.rows}:Object.fromEntries(['planned','accounted','completed','measured','otherCompleted','gaps','unknown'].map(k=>[k,f[k]]))};
 }
 const observe=()=>{run.observation=save(dir,'observation.json',{run:run.run,mode:run.mode,candidateCommit,time,facts});};
 observe();
 const index={card:c.code+'-'+c.part,candidate,candidateCommit,rate:48000,buffer:480,startedAt:'2026-12-01T00:00:00Z',runs:[run]};
 return {index,run,facts,observe};
}
let total=0;
for(const c of cards)for(const s of c.stages)for(const r of s.rows){
 const primary={S1:'started',A1:'transportStopped',G1:'transportStopped',S2:'intervalAndUnits',A2:'sameTrialPrePost',G2:'intervalAndUnits',S3:'ordinarySave',A3:'ordinarySave',G3:'ordinarySave',S4:'ordinaryLens',A4:'ordinaryLens',G4:'ordinaryLens','1':'comparisonMenu','2':'selectedRoleMatches','3':'independentOutput','4':'sameAppMatchedAudio','5':'independentOutput','6':'sameOutputAudio','7':'dawOutput','8':'noAppOutput','9':'candidateScreen'}[r.id.split('-').at(-1)];
 for(const [state,mutate] of [['満たした',x=>{}],['満たさない',x=>{x.facts[primary]=false;x.observe()}],['材料が足りない',x=>{delete x.facts[primary];x.observe()}]]){
  total++;
  test(r.id+' '+state,()=>{
   const dir=mkdtempSync(join(tmpdir(),'h608-'));
   try{const x=make(dir,c,s,r);mutate(x);const card={...c,stages:[{...s,rows:[r]}]};const o=verifyCard(card,dir,x.index);
    assert.ok(o.results[0].state.startsWith(state),JSON.stringify(o.results[0]));
    assert.equal(o.results[0].releaseGrade,'not_assessed');assert.equal(o.results[0].row,r.row);
    assert.ok(cardTsv(o).includes(r.id));
   }finally{rmSync(dir,{recursive:true,force:true});}
  });
 }
}
test('18 cards 151 rows 453 synthetic paths',()=>{assert.equal(cards.length,18);assert.equal(total,453)});

test('mixed original metadata rejects all affected rows and lists file',()=>{
 const c=cards.find(c=>c.stages.some(s=>s.mode==='S')),s=c.stages.find(s=>s.mode==='S'),r=s.rows[0],dir=mkdtempSync(join(tmpdir(),'h608-'));
 try{for(const [field,value] of [['hypha_version','other'],['daw','other'],['wrapper','aax'],['sample_rate_hz',44100],['buffer_frames',256],['os','Other']]){
  const x=make(dir,c,s,r);const doc=JSON.parse(readFileSync(join(dir,x.run.raw.path)));doc[field]=value;x.run.raw=save(dir,'sample.hyphameasure',doc);
  const o=verifyCard({...c,stages:[s]},dir,x.index);assert.equal(o.results[0].state,'満たさない');assert.ok(o.mixed[0].files.includes('sample.hyphameasure'));
 }const x=make(dir,c,s,r);x.run.candidateCommit='c'.repeat(40);assert.equal(verifyCard({...c,stages:[s]},dir,x.index).results[0].state,'満たさない');
 }finally{rmSync(dir,{recursive:true,force:true});}
});
test('same trial can support several conditions; repeated mode entries never overwrite silently',()=>{
 const c=cards.find(c=>c.stages.some(s=>s.mode==='S'&&s.rows.length===4)),s=c.stages.find(s=>s.mode==='S'),dir=mkdtempSync(join(tmpdir(),'h608-'));
 try{const x=make(dir,c,s,s.rows[0]);const card={...c,stages:[s]};const o=verifyCard(card,dir,x.index);assert.equal(o.results.filter(r=>r.state.startsWith('満たした')).length,4);
 x.index.runs.push({...x.run,run:'different-trial'});assert.ok(verifyCard(card,dir,x.index).results.every(r=>r.state==='満たさない'));
 }finally{rmSync(dir,{recursive:true,force:true});}
});
test('same bytes across another mode are contradictory, unrelated rows cannot acquire acceptance',()=>{
 const c=cards.find(c=>c.stages.some(s=>s.mode==='S')),s=c.stages.find(s=>s.mode==='S'),dir=mkdtempSync(join(tmpdir(),'h608-'));
 try{const x=make(dir,c,s,s.rows[0]);x.index.runs.push({...x.run,mode:'G',run:'other'});
 const o=verifyCard({...c,stages:[s]},dir,x.index);assert.ok(o.results.every(r=>r.state==='満たさない'));
 }finally{rmSync(dir,{recursive:true,force:true});}
});
test('resume matches complete current card, missing evidence remains pending and old local result cannot hide rows',()=>{
 const c=cards.find(c=>c.stages.some(s=>s.rows.length>1)),s=c.stages.find(s=>s.rows.length>1),dir=mkdtempSync(join(tmpdir(),'h608-'));
 try{const x=make(dir,c,s,s.rows[0]),card={...c,stages:[s]};const first=verifyCard(card,dir,x.index);
 x.index.resumeCardIdentity=first.cardIdentity;x.index.runs=[];
 const retry=verifyCard(card,dir,x.index);assert.equal(retry.remaining.length,s.rows.length);assert.equal(retry.results.length,s.rows.length);
 assert.throws(()=>verifyCard({...card,part:c.part+1},dir,x.index),/カード/);
 }finally{rmSync(dir,{recursive:true,force:true});}
});
test('folder bystander is never silently selected and is reported',()=>{
 const c=cards.find(c=>c.stages.some(s=>s.mode==='S')),s=c.stages.find(s=>s.mode==='S'),r=s.rows[0],dir=mkdtempSync(join(tmpdir(),'h608-'));
 try{const x=make(dir,c,s,r);save(dir,'other.hyphameasure',{schema_version:1,hypha_version:'previous'});const o=verifyCard({...c,stages:[s]},dir,x.index);assert.deepEqual(o.unused,['other.hyphameasure']);assert.ok(!o.results[0].files.some(x=>x.path==='other.hyphameasure'));}
 finally{rmSync(dir,{recursive:true,force:true});}
});
