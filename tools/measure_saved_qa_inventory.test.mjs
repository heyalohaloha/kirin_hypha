import {test} from 'node:test';
import assert from 'node:assert/strict';
import {mkdtempSync,writeFileSync,symlinkSync,rmSync,readFileSync} from 'node:fs';
import {execFileSync} from 'node:child_process';
import {tmpdir} from 'node:os';
import {join} from 'node:path';
import {fileURLToPath} from 'node:url';
import {createHash} from 'node:crypto';
import {inspectAutoDocument,inspectSavedAuto,inspectWholeWav,inventory} from './measure_saved_qa_inventory.mjs';
const root=t=>{const d=mkdtempSync(join(tmpdir(),'h549-fixture-'));t.after(()=>rmSync(d,{recursive:true,force:true}));return d;};
function fixture(planned,done,masked,r=1){
 const plan=Array.from({length:planned},(_,i)=>({SyntheticCell:i+1}));
 const doc={schema:'hypha.auto.v2',context:{hypha_version:'test',host:'fixture-only',run:r,sample_rate:48000,buffer_frames:512},
  plan,completed:{},unavailable:{},states:Array(planned).fill('not_measured'),stopped:false};
 for(let i=1;i<=planned;i++){
  if(i<=done){
   const omit=i>done-masked;
   doc.completed[i]={recipe:{plan:17,cell:{...plan[i-1]}},values:omit?[0,0,0]:[i/100]};
   if(!omit)doc.states[i-1]='measured';
  }else doc.unavailable[i]='synthetic unavailable';
 }
 return doc;
}
for(const [p,c,m] of [[35,30,1],[35,31,0],[181,174,0],[181,174,1]]){
 test('anonymous old-plan geometry '+p+'/'+c+'/'+m,()=>{
  const x=inspectAutoDocument(fixture(p,c,m));
  assert.equal(x.shape.state,'pass');assert.equal(x.counts.accounted,p);assert.equal(x.counts.recordedCompleted,c);
  assert.equal(x.counts.measured,c-m);assert.equal(x.counts.completedMaskedNotMeasured,m);
  assert.equal(x.counts.unavailableWithReason,p-c);assert.equal(x.counts.notReached,0);
  assert.equal(x.accountedTerminal.state,'pass');assert.equal(x.releaseGrade,false);
  for(const v of Object.values(x.acceptance))assert.equal(v.state,'not_measured');
 });
}
test('later plan has its own geometry, never hardcoded old lengths',()=>{
 for(const n of [34,184,185])assert.equal(inspectAutoDocument(fixture(n,n,0)).counts.planned,n);
});
test('recipe.plan is a plan identifier (not the ordinal), recipe cell must agree',()=>{
 const d=fixture(3,2,0); d.completed[2].recipe.plan=1;
 assert.equal(inspectAutoDocument(d).shape.state,'pass');
 d.completed[2].recipe.cell.SyntheticCell=99;assert.equal(inspectAutoDocument(d).shape.state,'fail');
});
test('duplicate completed/unavailable refuses shape',()=>{
 const d=fixture(3,2,0);d.unavailable[1]='duplicate';assert.equal(inspectAutoDocument(d).shape.state,'fail');
});
test('missing unavailable reason or masked state mismatch refuses shape',()=>{
 const d=fixture(3,2,0);d.unavailable[3]='';assert.equal(inspectAutoDocument(d).shape.state,'fail');
 d.unavailable[3]='not available';d.states[2]='measured';assert.equal(inspectAutoDocument(d).shape.state,'fail');
});
test('legacy omitted states are unknown, not zero or full acceptance',()=>{
 const d=fixture(3,2,0);delete d.states;assert.equal(inspectAutoDocument(d).shape.state,'not_measured');
});
test('states wrong coverage, unknown state and out-of-bound ordinal refused',()=>{
 const d=fixture(3,2,0);d.states.pop();assert.equal(inspectAutoDocument(d).shape.state,'fail');
 d.states.push('garbage');assert.equal(inspectAutoDocument(d).shape.state,'fail');
 d.states[2]='not_measured';d.unavailable[4]='extra';assert.equal(inspectAutoDocument(d).shape.state,'fail');
});
test('measured ordinal with no record, or record with no finite values refuses',()=>{
 const d=fixture(3,2,0);delete d.completed[1];assert.equal(inspectAutoDocument(d).shape.state,'fail');
 const e=fixture(3,2,0);e.completed[1].values=[null];assert.equal(inspectAutoDocument(e).shape.state,'fail');
});
test('stopped or not reached is distinct from zero and from accounted terminal',()=>{
 const d=fixture(3,2,1);delete d.unavailable[3];d.stopped=true;
 const x=inspectAutoDocument(d);assert.equal(x.shape.state,'pass');assert.equal(x.counts.notReached,1);
 assert.equal(x.accountedTerminal.state,'not_measured');assert.equal(x.releaseGrade,false);
});
test('other display states counted separately',()=>{
 const d=fixture(3,2,0);d.states[1]='varying';const x=inspectAutoDocument(d);
 assert.equal(x.counts.otherPresentation,1);assert.equal(x.counts.measured,1);
});
test('ordinary file hashes matched, wrong type and symlink are not accepted',t=>{
 const d=root(t),p=join(d,'anonymous.hyphameasure'),bytes=Buffer.from(JSON.stringify(fixture(4,3,1)));
 writeFileSync(p,bytes);symlinkSync(p,join(d,'linked.hyphameasure'));
 const x=inspectSavedAuto(p);assert.equal(x.artifact.sha256,createHash('sha256').update(bytes).digest('hex'));
 assert.equal(inspectSavedAuto(join(d,'linked.hyphameasure')).shape.state,'not_measured');
 assert.deepEqual(inventory(d,'auto').map(x=>x.name),['anonymous.hyphameasure']);assert.deepEqual(readFileSync(p),bytes);
 writeFileSync(join(d,'bad.hyphameasure'),'broken');assert.equal(inspectSavedAuto(join(d,'bad.hyphameasure')).shape.state,'fail');
 writeFileSync(join(d,'sound.hyphameasure'),JSON.stringify({schema_version:1}));assert.equal(inspectSavedAuto(join(d,'sound.hyphameasure')).shape.state,'not_measured');
});
function wav({bits=24,frames=4,channels=2,values=[0,32,-33,0,0,0,1,-2],type=1}={}){
 const stride=bits*channels/8,raw=Buffer.alloc(frames*stride),header=Buffer.alloc(44);
 for(let i=0;i<frames*channels;i++)raw.writeIntLE(values[i%values.length],i*bits/8,bits/8);
 header.write('RIFF');header.writeUInt32LE(raw.length+36,4);header.write('WAVEfmt ',8);header.writeUInt32LE(16,16);
 header.writeUInt16LE(type,20);header.writeUInt16LE(channels,22);header.writeUInt32LE(48000,24);header.writeUInt32LE(48000*stride,28);
 header.writeUInt16LE(stride,32);header.writeUInt16LE(bits,34);header.write('data',36);header.writeUInt32LE(raw.length,40);
 return Buffer.concat([header,raw]);
}
test('whole-file low nonzero peak is -108-ish dBFS, no fabricated time/monitor evidence',t=>{
 const d=root(t),p=join(d,'rec.wav');writeFileSync(p,wav());
 const x=inspectWholeWav(p);assert.equal(x.shape.state,'pass');assert.equal(x.metadata.frames,4);assert.equal(x.amplitude.peak,33/2**23);
 assert.equal(x.amplitude.physicalZero,false);assert.equal(x.amplitude.nonzeroSamples,4);
 assert.equal(x.trialClock.state,'not_measured');assert.equal(x.output.state,'not_measured');assert.equal(x.releaseGrade,false);
});
test('PCM zero is amplitude only, not same-trial silence',t=>{
 const p=join(root(t),'zero.wav');writeFileSync(p,wav({values:[0]}));const x=inspectWholeWav(p);
 assert.equal(x.amplitude.physicalZero,true);assert.equal(x.amplitude.peakDbFS,null);assert.equal(x.trialClock.state,'not_measured');
});
test('non PCM, truncated RIFF and symbolic path fail closed or unknown',t=>{
 const d=root(t),p=join(d,'bad.wav');writeFileSync(p,wav({type:3}));assert.equal(inspectWholeWav(p).shape.state,'not_measured');
 writeFileSync(p,wav().subarray(0,-2));assert.equal(inspectWholeWav(p).shape.state,'not_measured');
 symlinkSync(p,join(d,'virtual.wav'));assert.equal(inspectWholeWav(join(d,'virtual.wav')).shape.state,'not_measured');
});
test('single command supplies TSV and distinguishes result shape from ordinary grade',t=>{
 const d=root(t),p=join(d,'one.hyphameasure');writeFileSync(p,JSON.stringify(fixture(35,30,1)));
 const cli=fileURLToPath(new URL('./measure_saved_qa_inventory.mjs',import.meta.url));
 const s=execFileSync(process.execPath,[cli,'auto',d],{encoding:'utf8'}).trim().split('\n');
 assert.equal(s.length,2);const h=s[0].split('\t'),v=s[1].split('\t');
 assert.equal(h.length,v.length);assert.equal(v[h.indexOf('shape')],'pass');assert.equal(v[h.indexOf('ordinary_release')],'not_measured');
 assert.equal(v[h.indexOf('measured')],'29');assert.equal(v[h.indexOf('planned')],'35');
});

test('CSV identity and all planned ordinals only; ordinary evidence unchanged',t=>{
 const d=root(t),p=join(d,'one.hyphameasure'),c=join(d,'one.csv');
 const b=Buffer.from(JSON.stringify(fixture(3,2,1)));writeFileSync(p,b);
 const id='hypha.auto.v2:test:1:'+createHash('sha256').update(b).digest('hex');
 const header='identity,ordinal,plan,frequency_hz,level_cdbfs,take,receipt,gain_db,state,metric,unit,value,spread,basis,curve,x,pre,post,delta,low,high,x_unit,delta_unit,row_hz';
 const line=(ordinal,key=id)=>[key,String(ordinal),...Array(22).fill('')].join(',');
 assert.equal(inventory(d,'auto')[0].csvLink.state,'not_measured');
 writeFileSync(c,[header,line(1),line(2),line(3)].join('\r\n'));
 let x=inventory(d,'auto')[0];assert.equal(x.csvLink.state,'pass');assert.equal(x.csvLink.ordinals,3);
 assert.equal(x.acceptance.csv.state,'not_measured');assert.equal(x.releaseGrade,false);
 writeFileSync(c,[header,line(1),line(3)].join('\n'));assert.equal(inventory(d,'auto')[0].csvLink.state,'fail');
 writeFileSync(c,[header,line(1),line(2,'wrong'),line(3)].join('\n'));assert.equal(inventory(d,'auto')[0].csvLink.state,'fail');
});
