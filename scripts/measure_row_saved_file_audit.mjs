// Read-only review of an existing QA saved result; not the ordinary DAW/Lens reader.
// The reviewer never writes or assigns MASTER acceptance, and does not infer
// a candidate build, transport, or loaded module from the product version string.
import {readFileSync,lstatSync,realpathSync} from 'node:fs';
import {createHash} from 'node:crypto';
import {fileURLToPath} from 'node:url';
import {resolve} from 'node:path';
import {columns,reasonHeader,channelHeader,parseReasonRows} from './check_n1668_measure_readback.mjs';
const sha=b=>createHash('sha256').update(b).digest('hex');
const finite=x=>typeof x==='number'&&Number.isFinite(x);
const positive=x=>Number.isSafeInteger(x)&&x>0;
const nonnegative=x=>Number.isSafeInteger(x)&&x>=0;
const object=x=>x!==null&&typeof x==='object'&&!Array.isArray(x);
const resultStates=new Set('measured varying history low_coherence below_floor out_of_range uncalibrated delay_unstable not_measured changed'.split(' '));
const hash=x=>typeof x==='string'&&/^[a-f0-9]{64}$/.test(x);
const commit=x=>typeof x==='string'&&/^[a-f0-9]{40}$/.test(x);
const nonemptyText=x=>typeof x==='string'&&x.trim().length>0;
const same=(a,b)=>JSON.stringify(a)===JSON.stringify(b);
const incomplete=why=>({state:'insufficient',why});
const conflict=why=>({state:'contradiction',why});
const facts=why=>({state:'file_facts_only',why});
function common(d){
 const c=d.context??d;
 if(!nonemptyText(c.pre_instance_id)||!nonemptyText(c.post_instance_id)||c.pre_instance_id===c.post_instance_id||!nonemptyText(c.project_hash)||!['au','vst3','aax'].includes(c.wrapper)||!positive(c.sample_rate??c.sample_rate_hz)||!positive(c.buffer_frames))throw Error('invalid pair or format');
 return c;
}
function checkMetric(m){return m&&typeof m.id==='string'&&typeof m.unit==='string'&&typeof m.state==='string'&&(m.value===null||finite(m.value))&&(m.spread===null||m.spread===undefined||finite(m.spread));}
function sound(d){
 const r=d.results;
 if(!Array.isArray(r)||!r.every(checkMetric)||r.length!==3||new Set(r.map(x=>x.id)).size!==3)throw Error('three SOUND metrics required');
 const [pre,post,delta]=['pre_lufs_m','post_lufs_m','delta_lu'].map(id=>r.find(x=>x.id===id));
 if(!pre||!post||!delta||[pre,post,delta].some(x=>x.state!=='measured'||!finite(x.value))||pre.unit!=='LUFS'||post.unit!=='LUFS'||delta.unit!=='LU')throw Error('SOUND measured units');
 // Local diagnostic only: arithmetic agreement, not OS decimal-interval acceptance.
 if(Math.abs(post.value-pre.value-delta.value)>1e-9)throw Error('SOUND delta mismatch');
 const s=d.source, span=s.end_sample_exclusive-s.start_sample;
 if(!Number.isSafeInteger(s.start_sample)||!positive(span)||span!==d.plan?.duration_samples||d.plan?.id==='sound-lufs-m'&&span!==Math.ceil(d.sample_rate_hz*.4))throw Error('SOUND interval mismatch');
 return {mode:'S',shape:'valid',pre:pre.value,post:post.value,delta:delta.value,span,rate:d.sample_rate_hz,complete:true};
}
function signal(d){
 const p=d.plan;
 const required=p?.id==='signal-1'&&p.signal==='sine'?['pre_peak_dbfs','gain','thd','delay_1','delay_2','delay_3']:
 p?.id==='signal-2'&&['sine','pink'].includes(p.signal)?['pre_lufs_m','post_lufs_m','delta_lu','delay_1']:null;
 if(!required||!Array.isArray(d.results)||d.results.length!==required.length||!d.results.every(checkMetric)||!required.every(id=>d.results.filter(x=>x.id===id).length===1))throw Error('SIGNAL plan/result mismatch');
 const expected={pre_peak_dbfs:'dBFS',gain:'dB',thd:'dB',pre_lufs_m:'LUFS',post_lufs_m:'LUFS',delta_lu:'LU'};
 for(const m of d.results)if(m.unit!==(expected[m.id]??'samples')||m.state==='measured'&&!finite(m.value)||m.state!=='measured'&&m.value!==null)throw Error('SIGNAL metric state/unit mismatch');
 if(p.id==='signal-2'){
  const [pre,post,delta]=['pre_lufs_m','post_lufs_m','delta_lu'].map(id=>d.results.find(x=>x.id===id));
  if([pre,post,delta].every(x=>x.state==='measured')&&Math.abs(post.value-pre.value-delta.value)>1e-9)throw Error('SIGNAL delta mismatch');
 }
 const complete=d.results.every(x=>x.state==='measured');
 return {mode:'G',shape:'valid',complete,rows:d.results.map(m=>({id:m.id,unit:m.unit,value:m.value,state:m.state})),plan:p.id};
}
function auto(d){
 if(!Array.isArray(d.plan)||!d.plan.length||!Array.isArray(d.states)||d.states.length!==d.plan.length||typeof d.stopped!=='boolean'||!object(d.completed)||!object(d.unavailable))throw Error('AUTO document shape');
 const c=d.context, done=Object.keys(d.completed),gaps=Object.keys(d.unavailable);
 const ord=[...done,...gaps];
 if(new Set(ord).size!==ord.length||ord.some(x=>String(Number(x))!==x||!positive(Number(x))||Number(x)>d.plan.length))throw Error('AUTO duplicate or invalid ordinal');
 const unknown=d.plan.length-ord.length,measured=done.filter(x=>d.states[Number(x)-1]==='measured').length;
 for(let i=0;i<d.states.length;i++){
  const state=d.states[i];
  if(!resultStates.has(state)||(!Object.hasOwn(d.completed,String(i+1))&&state!=='not_measured'))throw Error('AUTO state contradicts item availability');
 }
 if(d.reports!==undefined){
  if(!object(d.reports))throw Error('AUTO report map');
  for(const [ordinal,r] of Object.entries(d.reports)){
   if(!object(r)||!positive(Number(ordinal))||String(Number(ordinal))!==ordinal||Number(ordinal)>d.plan.length)throw Error('AUTO report ordinal');
   const keys=['measured','missing','total','finished'];
   if(keys.some(k=>Object.hasOwn(r,k))){
    if(![r.measured,r.missing,r.total].every(nonnegative)||!positive(r.total)||typeof r.finished!=='boolean'||r.measured+r.missing>r.total||r.finished!==(r.measured+r.missing===r.total))throw Error('AUTO receipt accounting mismatch');
   }
  }
 }
 const missing=gaps.filter(x=>d.states[Number(x)-1]!=='not_measured');
 if(missing.length)throw Error('AUTO gap state mismatch');
 if(!d.stopped&&unknown)throw Error('AUTO claim terminal with unaccounted ordinals');
 return {mode:'A',shape:'valid',planned:d.plan.length,accounted:ord.length,completed:done.length,measured,otherCompleted:done.length-measured,gaps:gaps.length,unknown,complete:!d.stopped&&!unknown,stopped:d.stopped,run:c.run,resumeCount:c.resumed_runs?.length??0};
}
function csvEvidence(csv,b,d,f){
 if(!csv)return incomplete('paired CSV absent');
 let decoded;try{decoded=new TextDecoder('utf-8',{fatal:true}).decode(csv);}catch{return conflict('CSV invalid UTF-8');}
 const withChannel=decoded.startsWith(channelHeader+'\r\n');
 const withReason=withChannel||decoded.startsWith(reasonHeader+'\r\n');
 let rows;
 if(withReason){try{rows=parseReasonRows(decoded);}catch(e){return conflict(e.message);}}
 else{const legacy=decoded.replace(/\r?\n$/,'').split(/\r?\n/), header=legacy.shift();
  if(header!==columns.join(','))return conflict('CSV header');
  rows=legacy.map(row=>row.split(','));}
 const want='hypha.auto.v2:'+d.context.hypha_version+':'+d.context.run+':'+sha(b), ord=new Set(), unavailableSeen=new Set();let resume=0;
 for(const v of rows){const n=Number(v[1]);if(v.length!==(withChannel?26:withReason?25:24)||v[0]!==want||!Number.isSafeInteger(n)||n<0||n>f.planned)return conflict('CSV identity or ordinal');
  if(withReason){
   const primary=n>0&&!Object.hasOwn(d.completed,n)&&!v[9];
   if(primary&&v[8]!=='not_measured')return conflict('CSV unavailable state differs');
   // A plot row carries the reason of its own bin.
   if(v[9]==='plot'||v[9]==='plot_added'){const list=v[9]==='plot'?d.curves:d.added_curves;if(!list?.[Number(v[14])-1]?.bins?.some(b=>Object.is(b.x,Number(v[15]))&&(b.reason??'')===v[24]))return conflict('CSV reason differs');}
   else{
   const expected=primary||(n>0&&!Object.hasOwn(d.completed,n)&&v[8]==='not_measured'&&v[9]==='tail_gain_100ms') ? d.unavailable[n]??'' : '';
   if(v[24]!==expected)return conflict('CSV reason differs');
   }
   if(primary&&Object.hasOwn(d.unavailable,n))unavailableSeen.add(n);
  }
  if(n===0){if(v[8]!=='control'||v[9]!=='resumed_runs'||Number(v[11])!==f.resumeCount)return conflict('CSV resumed count');resume++;}else if(!withReason||v[8]!=='control')ord.add(n);
 }
 return ord.size===f.planned&&resume===(f.resumeCount?1:0)&&(!withReason||unavailableSeen.size===Object.keys(d.unavailable).length)?facts('identity and ordinal coverage; metric equality not certified'):conflict('CSV coverage');
}
export function audit(raw, csv, requested, claimed={}){
 const grades={};
 let f,actual,c,d;
 try{d=JSON.parse(new TextDecoder('utf-8',{fatal:true}).decode(raw));c=common(d);actual={hash:sha(raw),bytes:raw.length,version:c.hypha_version,rate:c.sample_rate??c.sample_rate_hz,wrapper:c.wrapper,run:c.run??null};
 f=d.schema==='hypha.auto.v2'?auto(d):d.schema_version===1&&d.source?.mode==='sound'?sound(d):d.schema_version===1&&d.source?.mode==='signal'?signal(d):null;
 if(!f)throw Error('unsupported saved result');
 }catch(e){return {all:conflict(e.message),releaseGrade:'not_assessed'};}
 const ids=[1,2,3,4].map(n=>f.mode+n);
 for(const id of ids)grades[id]=incomplete('source file cannot prove the current normal start, save or ordinary Lens receipt');
 // A SHA and version from the file are not a full build commit. A caller's
 // claimed evidence cannot create independent proof; explicitly flag mismatch.
 if(requested&&requested.mode!==f.mode)return {actual,f,all:conflict('wrong requested mode'),releaseGrade:'not_assessed'};
 if(commit(requested?.candidateCommit)&&commit(claimed.candidateCommit)&&requested.candidateCommit!==claimed.candidateCommit)
  return {actual,f,all:conflict('candidate mismatch; retake required'),releaseGrade:'not_assessed'};
 if(claimed.rawSha256&&claimed.rawSha256!==actual.hash)return {actual,f,all:conflict('different trial artifact'),releaseGrade:'not_assessed'};
 if(requested?.wrapper&&requested.wrapper!==actual.wrapper)return {actual,f,all:conflict('wrong wrapper'),releaseGrade:'not_assessed'};
 if(!f.complete)grades[ids[1]]=conflict('not an uninterrupted completed saved result');
 else grades[ids[1]]=facts('saved result shape and values; same-trial context and ordinary execution remain separate');
 const link=f.mode==='A'?csvEvidence(csv,raw,d,f):{state:'not_applicable'};
 if(link.state==='contradiction')grades[ids[2]]=link;
 else grades[ids[2]]=incomplete('file exists; independent save receipt and full candidate identity not established');
 if(claimed.lensSourceSha256&&claimed.lensSourceSha256!==actual.hash)grades[ids[3]]=conflict('Lens source hash differs');
 return {actual,f,link,ordinaryCandidateBound:false,grades,releaseGrade:'not_assessed'};
}
// Read-only facts from plugin_data Record; no HMAC verification or product acceptance.
export function auditRecordFacts(d){
 if(!object(d)||!Array.isArray(d.frames))return conflict('Record frames absent');
 if(d.dropped_samples!==undefined&&(!nonnegative(d.dropped_samples)||d.dropped_samples>0&&d.integrity_degraded!==true))return conflict('Record dropped samples/integrity mismatch');
 for(const k of ['trace_slot_positions','trace_comparison_slot_positions','trace_raw_host_slot_positions']){
  if(d[k]!==undefined&&(!Array.isArray(d[k])||!d[k].every(Number.isSafeInteger)||d[k].length!==0&&d[k].length!==d.frames.length))return conflict(k+' and frames count differ');
 }
 if(d.keep_passes!==undefined){
  if(!Array.isArray(d.keep_passes)||d.keep_passes.some(p=>!object(p)||!nonnegative(p.frames)||!nonnegative(p.summary_frames)||p.summary_frames>p.frames))return conflict('Record pass summary count exceeds accepted frames');
 }
 if(!Array.isArray(d.trace_slot_positions)||d.trace_slot_positions.length===0)return incomplete('legacy or unavailable selected slot positions');
 // A session max true peak is not serialized as an aggregate in PluginDataFile.
 // Frame peaks are not interchangeable with the engine SessionSummary max.
 return {...facts('Record slot counts, dropped-sample flag and pass counts only'),plrArithmetic:'unverified_session_peak_not_serialized'};
}
export function compareSameMaterial(left,right,lWitness,rWitness){
 if(left?.all?.state==='contradiction'||right?.all?.state==='contradiction')return conflict('contradictory saved trial cannot establish comparable evidence');
 // compare only if a caller supplies already observed independent material ID;
 // source documents themselves do not contain a reliable source material digest.
 if(!hash(lWitness?.materialSha256)||lWitness.materialSha256!==rWitness?.materialSha256||
 !commit(lWitness?.candidateCommit)||lWitness.candidateCommit!==rWitness?.candidateCommit||
 !left?.f||!right?.f||left.f.mode!==right.f.mode)return incomplete('same material, candidate and mode not established');
 if(left.f.mode!=='S'||left.f.span!==right.f.span||left.f.rate!==right.f.rate)return incomplete('exact SOUND comparable interval required');
 return {state:'reference_difference_only',differences:[['PRE LUFS',left.f.pre-right.f.pre],['POST LUFS',left.f.post-right.f.post],['delta LU',left.f.delta-right.f.delta]].sort((a,b)=>Math.abs(b[1])-Math.abs(a[1]))};
}
export function compareLensObservation(result, observation){
 if(result?.all?.state==='contradiction')return conflict('contradictory saved trial cannot establish Lens evidence');
 if(!result?.actual||!result.f||!observation)return incomplete('Lens observation absent');
 if(observation.rawSha256!==result.actual.hash)return conflict('different original');
 if(observation.mode!==result.f.mode||observation.rate!==result.actual.rate||observation.wrapper!==result.actual.wrapper)return conflict('Lens mode, rate or wrapper differs');
 if(!observation.exactValues)return incomplete('display-only rounded values; exact value comparison needs structured data');
 const f=result.f, expected=f.mode==='S'?{pre:f.pre,post:f.post,delta:f.delta,span:f.span}:f.mode==='A'?{planned:f.planned,accounted:f.accounted,completed:f.completed,measured:f.measured,otherCompleted:f.otherCompleted,gaps:f.gaps,unknown:f.unknown}: {rows:f.rows};
 if(!Object.keys(expected).every(key=>Object.hasOwn(observation.exactValues,key)))return incomplete('Lens values or counts missing');
 if(!Object.keys(expected).every(key=>same(expected[key],observation.exactValues[key])))return conflict('Lens recorded exact values differ');
 return facts('same original exact observation only; normal reader, candidate, owner acceptance separate');
}
const read=p=>{const s=lstatSync(p);if(!s.isFile()||s.size>16*1024*1024)throw Error('bounded ordinary file required');return readFileSync(p);};
if(process.argv[1]&&realpathSync(resolve(process.argv[1]))===fileURLToPath(import.meta.url)){
 try{
  if(process.argv.length<3||process.argv.length>4)throw Error('usage: node measure_row_saved_file_audit.mjs <authorized result> [paired CSV]');
  console.log(JSON.stringify(audit(read(process.argv[2]),process.argv[3]?read(process.argv[3]):null,null),null,2));
 }catch(e){console.error(e.message);process.exitCode=2;}
}
