import { readFileSync, writeFileSync, realpathSync, statSync } from 'node:fs';
import { resolve, relative, isAbsolute, basename } from 'node:path';
import { createHash } from 'node:crypto';
import { pathToFileURL } from 'node:url';
import {verifyCard,cardTsv} from './device_round_verify.mjs';
export {verifyCard,cardTsv};
const hosts = [
 ['Mac','Logic Pro','AU','ML'],['Mac','REAPER','VST3','MR'],['Mac','Ableton Live','VST3','MA'],['Mac','Bitwig','VST3','MB'],['Mac','Studio Pro','VST3','MS'],['Mac','Pro Tools','AAX','MP'],
 ['Windows','Cubase','VST3','WC'],['Windows','Sonar','VST3','WN'],['Windows','REAPER','VST3','WR'],['Windows','Studio Pro','VST3','WS'],['Windows','Pro Tools','AAX','WP'],['Windows','Ableton Live','VST3','WA']
];
const durations = {S: 5, A: 20, G: 7, APP: 12};
const done = r=>r.status==='実機確認済'||r.status.startsWith('対象外');
const byRow=(a,b)=>a.row-b.row;
export function plan(input,{retry=false,observations=[]}={}) {
 if(!Array.isArray(input.rows)) throw new Error('rows required');
 const keys=new Set();
 for(const r of input.rows){if(!Number.isInteger(r.row)||!r.id||keys.has(r.row)||typeof r.status!=='string')throw new Error('invalid or duplicate row');keys.add(r.row);}
 // Reattempt only: a supervisor-confirmed outcome can remove a row. Local evidence cannot.
 const accepted=new Set(retry?observations.filter(x=>x.supervisorConfirmed===true&&x.supervisorRecord&&x.sourceSha256===input.sourceSha256).map(x=>x.row+':'+x.id):[]);
 const pending=r=>!done(r)&&!accepted.has(r.row+':'+r.id);
 const measures=input.rows.filter(r=>r.kind==='リリース検証'&&r.area==='Measure'&&pending(r));
 const apps=input.rows.filter(r=>r.kind==='リリース検証'&&r.area==='APP'&&pending(r));
 let assigned=new Set();
 const cards=hosts.flatMap(([os,daw,format,code])=>{
  const rows=[...measures,...apps].filter(r=>r.id.startsWith('M-'+code+'-')||r.id.startsWith('A-'+code+'-')).sort(byRow);
  rows.forEach(r=>assigned.add(r.row));
  const stages=[];
  for(const mode of ['S','A','G','APP']){
   const subset=rows.filter(r=>mode==='APP'?r.id.startsWith('A-'):r.id.endsWith(mode+'1')||r.id.endsWith(mode+'2')||r.id.endsWith(mode+'3')||r.id.endsWith(mode+'4'));
   if(!subset.length)continue;
   const pr=mode==='APP'?'2MIX → REFERENCE → APP':mode==='S'?'MEASURE → SOUND':mode==='A'?'MEASURE → AUTO':'MEASURE → SIGNAL';
   // Current candidate UI text must be checked against installed build; no fallback via internal debug.
   const action=mode==='APP'?'アプリを選ぶ → 比較メニュー → 音量を合わせる → 別のアプリを選ぶ → 未選択で閉じる → DAW → 比較を終了（DAWに戻る）':'通常入口 → 準備状態確認 → 当回測定 → 保存 → Lensで同原本を再読';
   const files=mode==='APP'?['同試行画面','独立出力識別音証拠','補正量記録','終了前後の状態']:['.hyphameasure','CSV','当回画面','診断行','Lens同原本証拠'];
   stages.push({mode,minutes:durations[mode],entry:pr,action,files,rows:subset.map(({row,id,target,condition,status,next})=>({row,id,target,condition,status,next})),blocker:subset.some(r=>r.status.includes('詰まり')||r.status.includes('構成上'))?'通常入口・配置を主管確認。未着の条件を成功に置換しない。':null});
  }
  let current={os,daw,format,code,part:1,minutes:5,project:'主管指定の既存専用QAプロジェクト（実名・固定候補版を実機担当が記録。未指定なら着手前に主管確認）',stages:[]};
  const result=[];
  for(const s of stages){
   if(current.minutes+s.minutes>45){result.push(current);current={...current,part:current.part+1,minutes:3,stages:[]};}
   current.stages.push(s);current.minutes+=s.minutes;
  }
  if(!stages.length) current.notice='該当する未完正式工程なし。表に存在しないDAWの正式行を作らない。';
  result.push(current);return result;
 });
 const followups=input.rows.filter(r=>pending(r)&&(r.area==='Hypha24'||r.kind==='追補・再確認'&&/Hypha|APP|MEASURE/.test(r.target)));
 return {sourceSha256:input.sourceSha256,cards,measure:measures.length,app:apps.length,unassigned:[...measures,...apps].filter(r=>!assigned.has(r.row)),followups:followups.map(r=>({row:r.row,id:r.id,target:r.target,condition:r.condition,next:r.next,route:'主管が同版実機・構成・source testを分類。コードのみで元指摘の実機合格にしない'})),savings:cards.flatMap(c=>c.stages.map(s=>({code:c.code,mode:s.mode,rows:s.rows.length,estimatedSeparateMinutes:s.rows.length*s.minutes,estimatedGroupedMinutes:s.minutes,estimatedMinutesSaved:Math.max(0,(s.rows.length-1)*s.minutes)}))),sourceOnly:[{type:'構造・表示文言・純粋計算・保存形式回帰',evidence:'固定commit、file:行、旧失敗→新成功テスト出力、SHA。実機行は自動採録不可。'}]};
}
export function judge(input, manifest, directory){
 const root=realpathSync(directory);
 const rows=new Map(input.rows.map(r=>[r.row+':'+r.id,r]));
 const seen=new Set();
 return manifest.map(m=>{
  const k=m.row+':'+m.id; const r=rows.get(k);const missing=[];
  if(!r) missing.push('行ID/行番号不一致');
  if(seen.has(k)) missing.push('同一行の重複');seen.add(k);
  if(m.sourceSha256!==input.sourceSha256)missing.push('表SHA不一致');
  for(const key of ['candidate','run','host','observed','criterion'])if(typeof m[key]!=='string'||!m[key].trim())missing.push(key+'欠落');
  if(r&&m.criterion!==r.condition)missing.push('達成条件不一致');
  const evidence=[];
  if(!Array.isArray(m.files)||!m.files.length)missing.push('証拠ファイルなし');
  for(const f of (Array.isArray(m.files)?m.files:[])){
   try {
    if(typeof f.path!=='string'||isAbsolute(f.path))throw Error('相対パス必要');
    const p=realpathSync(resolve(root,f.path)), rel=relative(root,p);
    if(rel==='..'||rel.startsWith('../')||rel.startsWith('..\\')||isAbsolute(rel)||!statSync(p).isFile())throw Error('証拠ルート外');
    const size=statSync(p).size;if(size<1||size>64*1024*1024)throw Error('証拠サイズ範囲外');
    const bytes=readFileSync(p);const sha256=createHash('sha256').update(bytes).digest('hex');
    let content;
    if(p.endsWith('.hyphameasure')){
      const j=JSON.parse(bytes.toString('utf8'));
      if(j.schema==='hypha.auto.v2'&&j.context&&Array.isArray(j.plan)&&Array.isArray(j.states)){
       const c=j.context;content={schema:j.schema,version:c.hypha_version,host:c.host,run:c.run,sampleRate:c.sample_rate,buffer:c.buffer_frames,planned:j.plan.length,measured:j.states.filter(x=>x==='measured').length,stopped:j.stopped};
       if(String(c.run)!==String(m.run))missing.push('AUTO run不一致');
       if(c.hypha_version!==m.candidate)missing.push('AUTO候補版不一致');
       if(c.host!==m.host)missing.push('AUTO host不一致');
      }else if(Number.isInteger(j.schema_version)&&j.hypha_version&&j.daw&&Array.isArray(j.results)&&j.results.length){
       content={schema:j.schema_version,version:j.hypha_version,host:j.daw,sampleRate:j.sample_rate_hz,buffer:j.buffer_frames,metrics:j.results.length};
       if(j.hypha_version!==m.candidate)missing.push('測定候補版不一致');
       if(j.daw!==m.host)missing.push('測定host不一致');
      }else{missing.push('測定原本構造未確認');}
    }else if(p.toLowerCase().endsWith('.csv')){
      content={header:bytes.toString('utf8').split(/\r?\n/,1)[0],lineCount:bytes.toString('utf8').split(/\r?\n/).filter(Boolean).length};
      if(content.lineCount<2)missing.push('CSVデータ行なし');
    }else if(p.toLowerCase().endsWith('.png')){
      if(bytes.length<24||bytes.subarray(0,8).toString('hex')!=='89504e470d0a1a0a')missing.push('PNG構造不正');
      else content={kind:'png',width:bytes.readUInt32BE(16),height:bytes.readUInt32BE(20),visualReview:'主管目視が必要'};
    }else if(/\.(log|txt|tsv)$/i.test(p)){
      const lines=bytes.toString('utf8').split(/\r?\n/);
      content={kind:'diagnostic',lineCount:lines.length,nonempty:lines.filter(Boolean).length,review:'指定の診断行と当回の対応は主管照合'};
    }
    if(sha256!==f.sha256)missing.push(basename(p)+' SHA不一致');
    evidence.push({file:rel,sha256,bytes:size,content});
   }catch(e){missing.push('証拠読取不可: '+String(f.path??''));}
  }
  return {row:m.row,id:m.id,candidate:m.candidate,run:m.run,observed:m.observed,criterion:r?.condition??null,evidence,missing,decision:missing.length?'不足':'主管照合候補（合格未確定）'};
 });
}
if(process.argv[1]&&import.meta.url===pathToFileURL(realpathSync(process.argv[1])).href){
 const args=process.argv.slice(2); const read=p=>JSON.parse(readFileSync(p,'utf8'));
 const mode=args.shift();const input=read(args.shift());
 if(mode==='--verify-card'){
   const root=args.shift(),result=verifyCard(input,root,read(resolve(root,'card-index.json')));
   process.stdout.write(args[0]==='--tsv'?cardTsv(result):JSON.stringify(result,null,2)+'\n');
 }else{
 const result=mode==='--judge'?judge(input,read(args.shift()),args.shift()):mode==='--retry'?plan(input,{retry:true,observations:read(args.shift())}):mode==='--plan'?plan(input):(()=>{throw Error('use --plan, --retry or --judge')})();
 const json=JSON.stringify(result,null,2)+'\n';if(args[0])writeFileSync(args[0],json);else process.stdout.write(json);}
}
