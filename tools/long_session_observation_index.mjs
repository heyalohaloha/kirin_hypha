// Read-only QA observation summary. Does not start hosts, collect process data,
// remove files, change retention policies or assert product-level performance.
import {readFileSync} from 'node:fs';
export const knownCaps=Object.freeze({
 meter10Hz:6000,meter1Hz:7200,meterPoint1Hz:8640,spectrumFrames:180,perceptualFrames:60,
 runSummary:64,referenceMembers:64,referenceObservations:36000,seriesSongs:8,seriesBytes:32*1024*1024,
 sourceCacheEntries:3,materialEntries:192,materialBytesMax:150*1024*1024,materialScratchCount:3,
 diagnosticSegmentBytes:128*1024,diagnosticPreviousBytes:128*1024,recoverableBackupPairs:10,
});
export const observedOnly=['rssBytes','privateBytes','cpuPercent','diskFreeBytes','openEditorCount','tempFileCount','tempBytes','sharedFileCount','sharedBytes','unknownBackups'];
const count=x=>Number.isSafeInteger(x)&&x>=0;
export function summarize(rows){
 if(!Array.isArray(rows)||!rows.length||rows.length>28801)throw Error('bounded nonempty sample series required');
 let last=-1,firstTime=null,lastTime=null,identity=null,observed=0;
 const high={},first={},end={},seen={},over={};
 for(const r of rows){
  if(!r||!count(r.elapsedSec)||r.elapsedSec<=last||!r.sessionId||typeof r.sessionId!=='string')throw Error('ordered same-session samples required');
  if(identity===null){identity=r.sessionId;firstTime=r.elapsedSec;}
  if(r.sessionId!==identity)throw Error('different process/session; summarize separately');
  last=r.elapsedSec;lastTime=last;observed++;
  for(const field of [...Object.keys(knownCaps),...observedOnly]){
   const v=r[field];
   if(v===undefined||v===null)continue;
   if(!count(v))throw Error('invalid observation: '+field);
   if(!Object.hasOwn(first,field))first[field]=v;
   high[field]=Math.max(high[field]??v,v);end[field]=v;seen[field]=(seen[field]??0)+1;
   if(Object.hasOwn(knownCaps,field)&&v>knownCaps[field])over[field]=(over[field]??0)+1;
  }
 }
 const metrics=[...Object.keys(knownCaps),...observedOnly].map(field=>({
  field,observedSamples:seen[field]??0,first:first[field]??null,peak:high[field]??null,last:end[field]??null,
  delta:Object.hasOwn(first,field)?end[field]-first[field]:null,knownCap:knownCaps[field]??null,
  state:!seen[field]?'unobserved':over[field]?'reported_over_source_cap':seen[field]!==observed?'partial_observation':'observed_only',
 }));
 return {sessionId:identity,elapsedSec:lastTime-firstTime,samples:observed,metrics,releaseGrade:'not_assessed'};
}
if(process.argv[1]&&process.argv[1].endsWith('/long_session_observation_index.mjs')){
 try{
  if(process.argv.length!==3)throw Error('usage: node long_session_observation_index.mjs <authorized observation JSON>');
  console.log(JSON.stringify(summarize(JSON.parse(readFileSync(process.argv[2],'utf8'))),null,2));
 }catch(e){console.error(e.message);process.exitCode=2;}
}
