// Offline reviewer only. Does not change product SAVE, signal selection, or admission.
import {readFileSync,realpathSync,lstatSync} from 'node:fs';
import {createHash} from 'node:crypto';
import {resolve} from 'node:path';
import {fileURLToPath} from 'node:url';
const states=['measured','varying','history','low_coherence','below_floor','out_of_range','uncalibrated','delay_unstable','not_measured','changed'];
const num=x=>typeof x==='number'&&Number.isFinite(x);
const optional=x=>x===null||num(x);
const text=(x)=>typeof x==='string'&&/^[A-Za-z][A-Za-z0-9_-]*$/.test(x);
const expected=Object.freeze({
 'signal-1:sine':[['pre_peak_dbfs','dBFS'],['gain','dB'],['thd','dB'],['delay_1','samples'],['delay_2','samples'],['delay_3','samples']],
 'signal-2:sine':[['pre_lufs_m','LUFS'],['post_lufs_m','LUFS'],['delta_lu','LU'],['delay_1','samples']],
 'signal-2:pink':[['pre_lufs_m','LUFS'],['post_lufs_m','LUFS'],['delta_lu','LU'],['delay_1','samples']],
});
const cols=['source_sha256','plan','signal','rate_hz','body_frames','repeats','levels_dbfs_json','frequencies_hz_json','metric_id','unit','state','value','spread','basis_json','evidence_json','nonmeasured_explanation_status'];
function quote(x){const s=String(x??'');return /[,"\r\n]/.test(s)?'"'+s.replaceAll('"','""')+'"':s;}
export function reviewCsv(doc,sha){
 if(!/^[a-f0-9]{64}$/.test(sha)||doc.schema_version!==1||doc.source?.mode!=='signal')throw Error('standalone SIGNAL v1 only');
 const p=doc.plan, rate=doc.sample_rate_hz, plan=expected[p?.id+':'+p?.signal];
 if(!plan||!Number.isSafeInteger(rate)||rate<=0||!Number.isSafeInteger(p.duration_samples)||p.duration_samples<=0||!Number.isSafeInteger(p.repeats)||p.repeats!==plan.filter(([id])=>id.startsWith('delay_')).length
  ||!Array.isArray(p.levels_dbfs)||p.levels_dbfs.length!==1||!p.levels_dbfs.every(num)||!Array.isArray(p.frequencies_hz)||p.frequencies_hz.length!==(p.signal==='pink'?0:1)||!p.frequencies_hz.every(num)||!Array.isArray(doc.results)
  ||doc.results.length!==plan.length)throw Error('unsupported or incomplete saved plan');
 const seen=new Set();const rows=[];
 for(const m of doc.results){
  if(!m||!text(m.id)||seen.has(m.id)||!plan.some(([id,u])=>id===m.id&&u===m.unit)||!states.includes(m.state)||!optional(m.value)||!optional(m.spread)||!Array.isArray(m.curve)||m.curve.length||m.basis?.kind!=='raw')throw Error('unexpected metric, state, unit or unsupported curve');
  if((m.state==='measured')!==num(m.value))throw Error('numeric value inconsistent with measurement state');
  // For this standalone wire family, varying evidence as defined by product
  // can be shown without manufacturing a center value. Other missing reasons
  // are state only, not diagnosis; the reviewer cannot add a cause.
  let evidence='';
  if(m.evidence!==undefined && m.evidence!==null){
   if(m.evidence.kind!=='varying'||!num(m.evidence.min)||!num(m.evidence.max)||m.evidence.min>m.evidence.max||m.state!=='varying')throw Error('unrecognized observed range');
   evidence=JSON.stringify(m.evidence);
  }
  rows.push([sha,p.id,p.signal,rate,p.duration_samples,p.repeats,JSON.stringify(p.levels_dbfs),JSON.stringify(p.frequencies_hz),m.id,m.unit,m.state,m.value,m.spread,JSON.stringify(m.basis),evidence,m.state==='measured'?'not_applicable':'state_only_reason_not_serialized']);
  seen.add(m.id);
 }
 return [cols,...rows].map(row=>row.map(quote).join(',')).join('\n')+'\n';
}
if(process.argv[1]&&realpathSync(resolve(process.argv[1]))===fileURLToPath(import.meta.url)){
 try{
  if(process.argv.length!==3)throw Error('usage: node signal_saved_review_csv.mjs <authorized saved SIGNAL .hyphameasure>');
  const path=process.argv[2],stat=lstatSync(path);
  if(!stat.isFile()||stat.size>16*1024*1024)throw Error('bounded regular file required');
  const b=readFileSync(path);
  process.stdout.write(reviewCsv(JSON.parse(b.toString('utf8')),createHash('sha256').update(b).digest('hex')));
 }catch(e){console.error(e.message);process.exitCode=2;}
}
