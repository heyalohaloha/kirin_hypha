/** Read-only artifact inventory. Not a per-trial or release acceptance tool.
 * A raw saved artifact can be structurally accounted without proving the
 * candidate, host operation, independent output, CSV or normal Lens.
 */
import {readdirSync,lstatSync,openSync,readSync,closeSync,fstatSync,realpathSync,constants} from 'node:fs';
import {resolve,join} from 'node:path';
import {createHash} from 'node:crypto';
import {isDeepStrictEqual} from 'node:util';
import {fileURLToPath} from 'node:url';
const finite=n=>typeof n==='number'&&Number.isFinite(n);
const positive=n=>Number.isSafeInteger(n)&&n>0;
const object=x=>x!==null&&typeof x==='object'&&!Array.isArray(x);
const text=x=>typeof x==='string'&&x.trim().length>0;
const sha=b=>createHash('sha256').update(b).digest('hex');
const tsv=x=>x==null?'':String(x).replace(/[\t\r\n]/g,' ');
const states=new Set(['measured','varying','history','low_coherence','below_floor','out_of_range','uncalibrated','delay_unstable','not_measured','changed']);
const no=(reason,extra={})=>({state:'not_measured',reason,...extra});
const bad=(reason,extra={})=>({state:'fail',reason,...extra});
const yes=(reason,extra={})=>({state:'pass',reason,...extra});
const unknownAcceptance=()=>({sameRunCandidate:no('full candidate identity, same PID and role SHA not verified by raw file'),
 ordinaryStart:no('DAW stopped and normal start need separate evidence'),
 ordinarySave:no('ordinary save event and same source need separate evidence'),
 csv:no('ordinary CSV requires separately bound full SHA/run'),
 lens:no('normal same-original Lens needs separate evidence'),
 output:no('recording input does not establish final monitor output')});
function stableRead(path,max){
 let fd;
 try{
  const a=lstatSync(path);
  if(!a.isFile()||a.isSymbolicLink()||a.size<1||a.size>max) return null;
  fd=openSync(path,constants.O_RDONLY|constants.O_NOFOLLOW); const b=fstatSync(fd);
  if(!b.isFile()||a.ino!==b.ino||a.dev!==b.dev||a.size!==b.size||a.mtimeMs!==b.mtimeMs) return null;
  const bytes=Buffer.alloc(b.size);let n=0;
  while(n<bytes.length){const k=readSync(fd,bytes,n,bytes.length-n,n);if(!k)return null;n+=k;}
  const c=fstatSync(fd),d=lstatSync(path);
  if(!d.isFile()||d.isSymbolicLink()||c.ino!==b.ino||c.dev!==b.dev||c.size!==b.size||c.mtimeMs!==b.mtimeMs||c.ctimeMs!==b.ctimeMs||
    d.ino!==b.ino||d.dev!==b.dev||d.size!==b.size||d.mtimeMs!==b.mtimeMs) return null;
  return bytes;
 }catch{return null;}finally{if(fd!==undefined)closeSync(fd);}
}
export function inspectAutoDocument(doc){
 const base={scope:'saved-artifact-only',releaseGrade:false,acceptance:unknownAcceptance()};
 if(!object(doc)||doc.schema!=='hypha.auto.v2')return {...base,shape:no('not an AUTO v2 saved result')};
 const c=doc.context,plan=doc.plan,done=doc.completed,gaps=doc.unavailable,stopped=doc.stopped;
 const m={hyphaVersion:c?.hypha_version,host:c?.host,run:c?.run,rate:c?.sample_rate,buffer:c?.buffer_frames,measuredAt:doc.measured_at_unix_ms,resumeCount:Array.isArray(c?.resumed_runs)?c.resumed_runs.length:0,stopped};
 if(!object(c)||!text(c.host)||!text(c.hypha_version)||!positive(c.run)||!positive(c.sample_rate)||!positive(c.buffer_frames)||
    !Array.isArray(plan)||!positive(plan.length)||!object(done)||!object(gaps)||typeof stopped!=='boolean')return {...base,metadata:m,shape:bad('invalid explicit AUTO saved-result shape')};
 if(!Array.isArray(doc.states))return {...base,metadata:m,shape:no('producer states not present; no measured count inferred')};
 if(doc.states.length!==plan.length||doc.states.some(s=>!states.has(s)))return {...base,metadata:m,shape:bad('per-ordinal state coverage mismatch')};
 const keys=[...Object.keys(done),...Object.keys(gaps)];
 if(keys.some(k=>!/^([1-9][0-9]*)$/.test(k)||!Number.isSafeInteger(Number(k))||Number(k)>plan.length))return {...base,metadata:m,shape:bad('out-of-range or invalid ordinal')};
 const counts={planned:plan.length,accounted:0,recordedCompleted:0,measured:0,otherPresentation:0,unavailableWithReason:0,completedMaskedNotMeasured:0,notReached:0};
 const masked=[],gapOrdinals=[],unknown=[];
 for(let i=0;i<plan.length;i++){
  const k=String(i+1),s=doc.states[i],has=Object.hasOwn(done,k),gap=Object.hasOwn(gaps,k);
  if(has&&gap)return {...base,metadata:m,shape:bad('one ordinal is both completed and unavailable')};
  if(has){
   const entry=done[k];
   if(!object(entry)||!object(entry.recipe)||!positive(entry.recipe.plan)||!isDeepStrictEqual(entry.recipe.cell,plan[i])||!Array.isArray(entry.values)||
      entry.values.some(v=>v!==null&&!finite(v)))return {...base,metadata:m,shape:bad('invalid completed record or value shape')};
   counts.recordedCompleted++;counts.accounted++;
   if(s==='measured'){
    if(!entry.values.some(finite))return {...base,metadata:m,shape:bad('measured ordinal has no finite value')};
    counts.measured++;
   }else if(s==='not_measured'){counts.completedMaskedNotMeasured++;masked.push(i+1);}
   else counts.otherPresentation++;
  }else if(gap){
   if(s!=='not_measured'||!text(gaps[k]))return {...base,metadata:m,shape:bad('unavailable reason or producer state inconsistent')};
   counts.unavailableWithReason++;counts.accounted++;gapOrdinals.push(i+1);
  }else{
   if(s!=='not_measured')return {...base,metadata:m,shape:bad('measured presentation has no completed record')};
   counts.notReached++;unknown.push(i+1);
  }
 }
 // v2 contract uses the *saved* plan, not some later candidate's plan size.
 // A completed record marked not_measured may contain placeholder zero values;
 // never use those values as a measured signal or invent an unavailable reason.
 return {...base,metadata:m,shape:yes('document and per-ordinal saved structure only'),counts,maskedOrdinals:masked,
   unavailableOrdinals:gapOrdinals,unknownOrdinals:unknown,
   accountedTerminal:!stopped&&counts.accounted===counts.planned?yes('every saved ordinal accounted, stopped=false'):no('stopped or unaccounted ordinal')};
}
export function inspectSavedAuto(path){
 const b=stableRead(path,16*1024*1024);
 if(!b)return {scope:'saved-artifact-only',releaseGrade:false,shape:no('stable ordinary file absent or exceeds bound')};
 const identity={bytes:b.length,sha256:sha(b)};
 try{return {...inspectAutoDocument(JSON.parse(new TextDecoder('utf-8',{fatal:true}).decode(b))),artifact:identity};}
 catch{return {scope:'saved-artifact-only',releaseGrade:false,shape:bad('invalid UTF-8 or JSON'),artifact:identity};}
}
/** A bounded whole-file PCM amplitude inventory, only for classic PCM RIFF WAV.
 * No synthetic clock or tone conclusion. H546 is still the trial-clock analyzer.
 */
export function inspectWholeWav(path){
 const b=stableRead(path,32*1024*1024);
 const base={scope:'recorded-input-amplitude-only',releaseGrade:false,trialClock:no('whole-file peak is not same-trial interval'),output:no('final monitor path not established')};
 if(!b)return {...base,shape:no('stable file absent or exceeds bound')};
 const artifact={bytes:b.length,sha256:sha(b)};
 try{
  const tag=(pos,len=4)=>b.toString('ascii',pos,pos+len);
  if(b.length<12||tag(0)!=='RIFF'||tag(8)!=='WAVE'||b.readUInt32LE(4)+8!==b.length)return {...base,artifact,shape:no('not ordinary complete PCM RIFF WAV; use H546 format path')};
  let fmt=null,data=null;
  for(let at=12;at<b.length;){
   if(at+8>b.length)throw Error('truncated chunk header');
   const n=b.readUInt32LE(at+4),start=at+8,next=start+n+(n&1);
   if(next>b.length)throw Error('truncated chunk');
   if(tag(at)==='fmt '){
    if(fmt||n<16)throw Error('invalid duplicate or short fmt');
    const type=b.readUInt16LE(start),ch=b.readUInt16LE(start+2),rate=b.readUInt32LE(start+4),byteRate=b.readUInt32LE(start+8),stride=b.readUInt16LE(start+12),bits=b.readUInt16LE(start+14);
    if(type!==1||![1,2].includes(ch)||![16,24,32].includes(bits)||rate<8000||rate>384000||stride!==ch*bits/8||byteRate!==rate*stride)
     return {...base,artifact,shape:no('unsupported PCM geometry; use H546 format path')};
    fmt={channels:ch,rate,bits,stride};
   }else if(tag(at)==='data'){if(data)throw Error('duplicate data');data={start,n};}
   at=next;
  }
  if(!fmt||!data||!data.n||data.n%fmt.stride)throw Error('no complete PCM frames');
  let peak=0,nonzero=0;const sampleBytes=fmt.bits/8,peakByChannel=Array(fmt.channels).fill(0);
  for(let baseAt=data.start;baseAt<data.start+data.n;baseAt+=fmt.stride)
   for(let ch=0;ch<fmt.channels;ch++){
    const x=Math.abs(b.readIntLE(baseAt+ch*sampleBytes,sampleBytes)/2**(fmt.bits-1));
    if(x)nonzero++;peak=Math.max(peak,x);peakByChannel[ch]=Math.max(peakByChannel[ch],x);
   }
  return {...base,artifact,shape:yes('whole file geometry and PCM amplitude only'),metadata:{...fmt,frames:data.n/fmt.stride},
    amplitude:{peak,peakDbFS:peak?20*Math.log10(peak):null,peakByChannel,nonzeroSamples:nonzero,physicalZero:peak===0}};
 }catch(e){return {...base,artifact,shape:bad(e.message)};}
}
const header='identity,ordinal,plan,frequency_hz,level_cdbfs,take,receipt,gain_db,state,metric,unit,value,spread,basis,curve,x,pre,post,delta,low,high,x_unit,delta_unit,row_hz';
/** This establishes CSV source identity and ordinal coverage only, not
 * numerical CSV vs JSON equality, official receiver or release acceptance. */
export function inspectCsvLink(path,result){
 const b=stableRead(path,32*1024*1024);
 if(!b)return no('paired CSV absent, unstable or beyond bound');
 const artifact={bytes:b.length,sha256:sha(b)};
 if(result.shape?.state!=='pass'||!result.artifact?.sha256||!result.counts)return no('matching raw AUTO original unavailable',{artifact});
 let lines;
 try{lines=new TextDecoder('utf-8',{fatal:true}).decode(b).split(/\r?\n/).filter(Boolean);}
 catch{return bad('invalid CSV UTF-8',{artifact});}
 if(lines.shift()!==header)return bad('CSV fixed header mismatch',{artifact});
 const want='hypha.auto.v2:'+result.metadata.hyphaVersion+':'+result.metadata.run+':'+result.artifact.sha256;
 const ord=new Set();let zero=0;
 for(const line of lines){
  const c=line.split(','),o=Number(c[1]);
  if(c.length!==24||c[0]!==want||String(o)!==c[1]||!Number.isSafeInteger(o)||o<0||o>result.counts.planned)
    return bad('CSV identity, width, or ordinal mismatch',{artifact});
  if(o===0){
   if(c[8]!=='control'||c[9]!=='resumed_runs'||Number(c[11])!==result.metadata.resumeCount)
    return bad('CSV continuation control mismatch',{artifact});
   zero++;
  }else ord.add(o);
 }
 if(ord.size!==result.counts.planned||zero!==(result.metadata.resumeCount?1:0))return bad('CSV ordinal coverage or continuation missing',{artifact});
 return yes('CSV identity and ordinal coverage match; numerical and normal reader evidence separate',{artifact,rows:lines.length,ordinals:ord.size});
}
export function inventory(folder,kind){
 if(!['auto','wav'].includes(kind))throw new Error('expected auto or wav');
 const suffix=kind==='auto'?'.hyphameasure':'.wav';
 return readdirSync(folder,{withFileTypes:true}).filter(d=>d.isFile()&&d.name.toLowerCase().endsWith(suffix))
  .map(d=>d.name).sort().map(name=>{const result=(kind==='auto'?inspectSavedAuto:inspectWholeWav)(join(folder,name));
    return {name,...result,...(kind==='auto'?{csvLink:inspectCsvLink(join(folder,name.replace(/\.hyphameasure$/i,'.csv')),result)}:{})};});
}
if(process.argv[1]&&realpathSync(resolve(process.argv[1]))===fileURLToPath(import.meta.url)){
 if(process.argv.length!==4||!['auto','wav'].includes(process.argv[2])){
  process.stderr.write('usage: node measure_saved_qa_inventory.mjs auto|wav <existing authorized QA folder>\n');process.exitCode=2;
 }else{
  try {const kind=process.argv[2],items=inventory(resolve(process.argv[3]),kind);
    if(kind==='auto'){
      console.log('file\tbytes\tsha256\tshape\treason\trun\thost\trate\tbuffer\tplanned\taccounted\tcompleted\tmeasured\tmasked\twith_reason\tunknown\tstopped\tcsv_identity_coverage\tcsv_SHA256\tordinary_release');
      for(const x of items){const c=x.counts,m=x.metadata;console.log([x.name,x.artifact?.bytes,x.artifact?.sha256,x.shape.state,x.shape.reason,m?.run,m?.host?.replace(/[\t\r\n]/g,' '),m?.rate,m?.buffer,c?.planned,c?.accounted,c?.recordedCompleted,c?.measured,c?.completedMaskedNotMeasured,c?.unavailableWithReason,c?.notReached,m?.stopped,x.csvLink?.state,x.csvLink?.artifact?.sha256,'not_measured'].map(tsv).join('\t'));}
    }else{
      console.log('file\tbytes\tsha256\tshape\treason\trate\tbits\tframes\tpeak\tpeak_dBFS\tnonzero\ttrial_clock\tfinal_output');
      for(const x of items){const m=x.metadata,a=x.amplitude;console.log([x.name,x.artifact?.bytes,x.artifact?.sha256,x.shape.state,x.shape.reason,m?.rate,m?.bits,m?.frames,a?.peak,a?.peakDbFS,a?.nonzeroSamples,'not_measured','not_measured'].map(tsv).join('\t'));}
    }
  }catch(e){process.stderr.write('inventory unavailable: '+e.message+'\n');process.exitCode=2;}
 }
}
