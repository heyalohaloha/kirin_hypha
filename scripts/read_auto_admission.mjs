import fs from 'node:fs';
import {pathToFileURL} from 'node:url';

const reasons={
 pre_not_ready:['PRE の準備なし','PRE not ready','PRE/POST の接続表示を確認 / Check pair indicators'],
 evidence_stale:['証拠の期限切れ','Stale evidence','新しい通常確認を行う / Retry ordinary confirmation'],
 passive_playing:['再生中','Playback active','DAWの再生停止を確認 / Check stopped transport'],
 pre_withheld:['PRE が未着','PRE withheld','PRE の通常接続を確認 / Check PRE connection'],
 next_stage_refused:['次段拒否','Next stage refused','画面の停止理由を確認 / Check screen reason'],
 user_stop:['利用者停止','User stopped','必要時に通常画面から再開 / Resume normally if needed'],
 version_mismatch:['版違い','Version mismatch','両側の版を照合 / Compare installed versions'],
};
const tokens=/^[a-zA-Z0-9_-]{1,80}$/;
export function readLog(text,{since='00:00',support=false}={}){
 const presses=new Map(), counts=new Map(); let malformed=0,unlinked=0;
 for(const line of text.replace(/^\uFEFF/,'').split(/\r?\n/)){
  if(!line.trim())continue;
  const [time,event,...fields]=line.split('\t');
  if(!/^\d{4}-\d\d-\d\dT\d\d:\d\d:\d\d/.test(time)||!Number.isFinite(Date.parse(time))||!event||!fields.length){malformed++;continue;}
  const kv=Object.fromEntries(fields.filter(f=>f.includes('=')).map(f=>[f.slice(0,f.indexOf('=')),f.slice(f.indexOf('=')+1)]));
  if(time.slice(11,16)<since)continue;
  if(event==='LOGIC_AUTO_PRESS'){
   if(!/^\d+$/.test(kv.press??'')||!/^\d+$/.test(kv.pid??'')||!/^\d+$/.test(kv.control_generation??'')||!tokens.test(kv.observation??'')){malformed++;continue;}
   const key=[kv.pid,kv.press,kv.control_generation].join(':');
   const p=presses.get(key)??{time,host:'Logic',obs:[]};
   p.obs.push({time,stage:kv.observation});presses.set(key,p);
  }else if(event==='SIGNAL_WAIT'){
   let reason=kv.cause??'unknown';
   if(!tokens.test(reason)) reason='redacted_unknown';
   counts.set(reason,(counts.get(reason)??0)+1);unlinked++;
  }
 }
 const rows=[...presses.values()].map(p=>{
  const first=p.obs.find(o=>o.stage==='ui_press');
  const last=p.obs.at(-1);
  return {time:support?p.time.slice(11,19):p.time,host:p.host,
    stage:last.stage,observedSeconds:first?Math.max(0,(Date.parse(last.time)-Date.parse(first.time))/1000):null,
    completion:'不明 / unknown',note:'ログ上の最終観測であり完走・中断の確定ではない / Last observation, not completion or failure proof'};
 });
 return {rows, unlinked, malformed, reasons:[...counts].map(([cause,count])=>({cause,count,
  description:reasons[cause]??['不明','Unknown','通常画面の理由を確認 / Check ordinary screen reason']})),
  completionRate:null};
}
if(process.argv[1]&&import.meta.url===pathToFileURL(process.argv[1]).href){
 const args=process.argv.slice(2);const file=args.shift();
 if(!file)throw new Error('usage: read_auto_admission.mjs <file> [--since HH:MM] [--support]');
 let since='00:00',support=false;
 while(args.length){const a=args.shift();if(a==='--since'){since=args.shift();if(!/^(?:[01]\d|2[0-3]):[0-5]\d$/.test(since??''))throw new Error('invalid time');}else if(a==='--support')support=true;else throw new Error('unknown argument');}
 const result=readLog(fs.readFileSync(file,'utf8'),{since,support});
 for(const row of result.rows)console.log([row.time,row.host,row.stage,row.observedSeconds??'unknown',row.completion,row.note].join('\t'));
 console.log(JSON.stringify({unlinked:result.unlinked,malformed:result.malformed,reasons:result.reasons,completionRate:result.completionRate}));
}
