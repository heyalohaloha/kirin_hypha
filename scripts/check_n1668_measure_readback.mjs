import { createHash } from 'node:crypto';
import { readFileSync, statSync } from 'node:fs';
import { pathToFileURL } from 'node:url';

const limit = 16 * 1024 * 1024;
export const columns = 'identity,ordinal,plan,frequency_hz,level_cdbfs,take,receipt,gain_db,state,metric,unit,value,spread,basis,curve,x,pre,post,delta,low,high,x_unit,delta_unit,row_hz'.split(',');
// Old 24-column rows remain untouched. With the reason column, a text field holding a
// delimiter, quote or line break is quoted (RFC 4180); any other field stays bare.
export const reasonHeader = columns.join(',') + ',reason';
// The current writer adds one more column after reason. Its values are fixed words; the JSON holds
// no captured layout, so only the word and the rows that must stay empty can be checked.
export const channelHeader = reasonHeader + ',channel';
const channels = new Set(['','L','R','MID','SIDE','L-R','M-S','MONO','LR_SUM','LR_MAX']);
export function parseReasonRows(text) {
  const withChannel=text.startsWith(channelHeader+'\r\n');
  if (!withChannel && !text.startsWith(reasonHeader+'\r\n')) throw Error('CSV header differs');
  let pos=(withChannel?channelHeader:reasonHeader).length+2;
  const rows=[];
  while(pos<text.length) {
    const fields=[];
    const quotedField=(name)=>{
      let value='',closed=false;
      pos++;
      while(pos<text.length) {
        const c=text[pos++];
        if(c==='"') {
          if(text[pos]==='"') {value+='"';pos++;}
          else {closed=true;break;}
        } else value+=c;
      }
      if(!closed||!/[,"\r\n]/.test(value)) throw Error(name);
      return value;
    };
    for(let i=0;i<columns.length;i++) {
      if(text[pos]==='"') {
        const value=quotedField('CSV field quoting differs');
        if(text[pos]!==',') throw Error('CSV row column count differs');
        fields.push(value);pos++;continue;
      }
      const end=text.indexOf(',',pos);
      if(end<0) throw Error('CSV row column count differs');
      const field=text.slice(pos,end);
      if(/[\r\n"]/.test(field)) throw Error('CSV row column count differs');
      fields.push(field);pos=end+1;
    }
    let reason='';
    if(text[pos]==='"') {
      reason=quotedField('CSV reason quoting differs');
    } else {
      const end=text.indexOf(withChannel?',':'\r\n',pos);
      if(end<0) throw Error(withChannel?'CSV row column count differs':'CSV does not use writer CRLF');
      reason=text.slice(pos,end);pos=end;
      if(/[,"\r\n]/.test(reason)) throw Error('CSV reason field differs');
    }
    const row=[...fields,reason];
    if(withChannel) {
      if(text[pos]!==',') throw Error('CSV row column count differs');
      const end=text.indexOf('\r\n',++pos);
      if(end<0) throw Error('CSV does not use writer CRLF');
      const channel=text.slice(pos,end);pos=end;
      if(!channels.has(channel)) throw Error('CSV channel differs');
      row.push(channel);
    }
    if(text.slice(pos,pos+2)!=='\r\n') throw Error('CSV row column count differs');
    pos+=2;rows.push(row);
  }
  return rows;
}
const allowedStates = new Set('measured varying history low_coherence below_floor out_of_range uncalibrated delay_unstable not_measured changed'.split(' '));
const map = x => x !== null && typeof x === 'object' && !Array.isArray(x);
const number = x => typeof x === 'number' && Number.isFinite(x);
const integer = x => (Number.isSafeInteger(x) || typeof x === 'bigint');
const positiveId = x => integer(x) && x > 0 && BigInt(x) <= (1n << 64n) - 1n;
const id = x => positiveId(x) ? String(x) : undefined;
const statesForCpu = [['median','ms'],['p99','ms'],['median_budget','percent'],['p99_budget','percent'],['observations','count']];
const maxPlan = 16384;
const validCell = x => {
  if (!map(x) || Object.keys(x).length!==1) return false;
  const [[kind,value]]=Object.entries(x);
  const level=v=>Number.isInteger(v) && v>=-32768 && v<=32767;
  if (kind==='Single') return typeof value==='string' && value.length>0;
  if (['Static','HistoryStatic'].includes(kind)) return level(value);
  return ['Gain','HistoryGain'].includes(kind) && Array.isArray(value) && value.length===2
    && Number.isInteger(value[0]) && value[0]>=0 && value[0]<=255 && level(value[1]);
};
const present = (o,k) => Object.hasOwn(o,k);
const safe = (e,k) => !present(e,k) || e[k] === null || number(e[k]);

function readInput(path) {
  const s=statSync(path);
  if (!s.isFile() || s.size>limit) throw new Error('expected a regular file within the writer size limit');
  const bytes=readFileSync(path);
  if (bytes.length>limit) throw new Error('file changed size before read');
  return bytes;
}

function parse(bytes) {
  return JSON.parse(new TextDecoder('utf-8',{fatal:true}).decode(bytes), (_key,v,ctx) =>
    typeof v==='number' && !Number.isSafeInteger(v) && /^-?\d+$/.test(ctx?.source ?? '') ? BigInt(ctx.source) : v);
}

function status(differences, unknown, summary) {
  return {status:differences.length?'FAIL':unknown.length?'UNVERIFIED':'PASS', summary, differences, unknown};
}

function checkLegacy(j,csv,standard,diff,unknown) {
  const mode=j.source?.mode;
  const summary={mode:mode ?? 'unknown',results:Array.isArray(j.results)?j.results.length:0};
  if (j.schema_version!==1 || !['sound','signal'].includes(mode)) diff.push('unrecognized measurement schema/mode');
  if (standard!==undefined) diff.push('QUICK/FULL checks are only for AUTO v2');
  if (!Number.isSafeInteger(j.sample_rate_hz) || j.sample_rate_hz<=0 || !map(j.plan) || !Array.isArray(j.results))
    diff.push('v1 measurement identity/plan/results missing');
  if (mode==='sound') {
    const {start_sample:a,end_sample_exclusive:b}=j.source;
    if (!integer(a) || !integer(b) || b<=a) diff.push('SOUND interval is missing or reversed');
    if (j.plan?.id==='sound-lufs-m' && Number.isSafeInteger(j.sample_rate_hz) && j.sample_rate_hz>0) {
      const frames=(BigInt(j.sample_rate_hz)*2n+4n)/5n;
      if (!integer(a) || !integer(b) || !integer(j.plan.duration_samples) || BigInt(b)-BigInt(a)!==frames
          || BigInt(j.plan.duration_samples)!==frames)
        diff.push('SOUND interval is not the same 400 ms sample window');
      const expected=new Map([['pre_lufs_m','LUFS'],['post_lufs_m','LUFS'],['delta_lu','LU']]);
      if (j.plan.signal!==null || !Array.isArray(j.results) || j.results.length!==3
          || new Set(j.results.map(x=>x?.id)).size!==3 || j.results.some(x=>!map(x)
              || typeof x.unit!=='string' || expected.get(x.id)!==x.unit.trim() || !number(x.value)))
        diff.push('SOUND must have its normal three raw-unit results and no test signal');
    } else if (j.plan?.id!=='sound-lufs-m') unknown.push('Other legacy SOUND plans require their own integrity rules');
  } else if (mode==='signal' && ['start_sample','end_sample_exclusive'].some(k=>present(j.source,k))) {
    diff.push('SIGNAL is not a SOUND playback interval');
  }
  for (const [i,x] of (Array.isArray(j.results)?j.results:[]).entries())
    if (!map(x) || typeof x.id!=='string' || !x.id || typeof x.unit!=='string' || !x.unit || !allowedStates.has(x.state)
        || !present(x,'value') || !safe(x,'value') || !safe(x,'spread') || (x.state==='measured' && !number(x.value)))
      diff.push('v1 result field ' + (i+1) + ' invalid');
  if ((mode==='sound'&&j.plan?.id==='sound-lufs-m'||mode==='signal'&&j.plan?.id==='signal-2')&&Array.isArray(j.results)){
    const [pre,post,delta]=['pre_lufs_m','post_lufs_m','delta_lu'].map(id=>j.results.find(x=>x?.id===id));
    if ([pre,post,delta].every(x=>x?.state==='measured'&&number(x.value))&&pre.unit==='LUFS'&&post.unit==='LUFS'&&delta.unit==='LU'&&Math.abs(post.value-pre.value-delta.value)>1e-9)
      diff.push('paired level delta arithmetic mismatch');
  }
  if (csv!==undefined) unknown.push('CSV comparison is defined by the ordinary AUTO writer only');
  return status(diff,unknown,summary);
}

function series(j,diff) {
  const n=j.plan.length,c=j.context,r=j.reports, where=new Map([[id(c.run),id(c.pair_epoch)]]);
  if (!map(c) || !positiveId(c.run) || !positiveId(c.pair_epoch)
      || typeof c.hypha_version!=='string' || !c.hypha_version || /[,:\r\n]/.test(c.hypha_version))
    diff.push('AUTO version/run/pair must be exact');
  if (!Number.isSafeInteger(c.sample_rate) || c.sample_rate<=0 || !Number.isSafeInteger(c.buffer_frames) || c.buffer_frames<=0)
    diff.push('AUTO rate/buffer missing or invalid');
  const older=c.resumed_runs ?? [];
  if ((present(c,'resumed_runs') && (!Array.isArray(c.resumed_runs) || c.resumed_runs.length===0)) || !Array.isArray(older)) {
    diff.push('resumed_runs must be an array when present');
  } else for (const x of older) {
    if (!map(x) || Object.keys(x).length!==2 || !positiveId(x.run)
        || id(x.pair_epoch)!==id(c.pair_epoch) || where.has(id(x.run)))
      diff.push('resumed_runs has an invalid/duplicate/current run or a different pair');
    else where.set(id(x.run),id(x.pair_epoch));
  }
  const inPlan=k=>/^[1-9][0-9]*$/.test(k) && +k<=n;
  const verified=(k,kind)=>{ if (!inPlan(k)) diff.push(kind+' ordinal '+k+' is outside the plan'); };
  for (const [k,value] of Object.entries(j.unavailable)) {
    verified(k,'unavailable');
    if (typeof value!=='string' || !value.trim()) diff.push('ordinal '+k+' is unavailable without a reason');
    if (present(j.completed,k)) diff.push('ordinal '+k+' is both completed and unavailable');
  }
  for (const [k,o] of Object.entries(j.completed)) {
    verified(k,'completed');
    if (!map(o) || !map(o.recipe) || !positiveId(o.recipe.plan) || !number(o.recipe.actual_hz)
        || !Number.isSafeInteger(o.recipe.level_cdbfs) || !Array.isArray(o.values) || o.values.some(v=>!number(v))
        || !Array.isArray(o.receipts) || o.receipts.some(v=>!positiveId(v)) || !Array.isArray(o.evidence)) {
      diff.push('ordinal '+k+' observation has an invalid recipe, value, receipt or evidence');
      continue;
    }
    if (inPlan(k) && JSON.stringify(o.recipe.cell)!==JSON.stringify(j.plan[+k-1]))
      diff.push('ordinal '+k+' recipe does not match its declared plan item');
    if (o.recipe.cell?.Single!=='Cpu' && o.values.length!==o.receipts.length) diff.push('ordinal '+k+' take/receipt count differs');
    for (const p of o.evidence)
      if (!map(p?.point) || !inPlan(String(p.point.ordinal)) || !where.has(id(p.point.run)))
        diff.push('ordinal '+k+' evidence points to a different run or ordinal');
  }
  for (const [k,x] of Object.entries(r)) {
    verified(k,'report');
    if (!map(x) || String(x.ordinal)!==k || !where.has(id(x.session)) || id(x.pair_epoch)!==where.get(id(x.session))
        || !positiveId(x.plan_id) || !Array.isArray(x.metrics)
        || (map(j.completed[k]?.recipe) && id(x.plan_id)!==id(j.completed[k].recipe.plan))) {
      diff.push('ordinal '+k+' report has a different run, pair, ordinal or plan');
      continue;
    }
    for (const m of x.metrics)
      if (!map(m) || !allowedStates.has(m.state) || typeof m.name!=='string' || typeof m.unit!=='string'
          || typeof m.basis!=='string' || !present(m,'value') || (m.state==='measured')!==number(m.value)
          || !safe(m,'value') || !safe(m,'spread') || (m.spread!==null && m.spread!==undefined && m.spread<0)
          || (m.range!==null && (!Array.isArray(m.range) || m.range.length!==2 || !m.range.every(number) || m.range[0]>m.range[1])))
        diff.push('ordinal '+k+' report metric/units/value state invalid');
  }
  const accounted=Object.keys(j.completed).length+Object.keys(j.unavailable).length;
  if (typeof j.stopped!=='boolean' || accounted>n || (!j.stopped && accounted!==n))
    diff.push('AUTO completion and accounted plan positions disagree');
  for (let i=1;i<=n;i++)
    if (!allowedStates.has(j.states[i-1]) || (!present(j.completed,String(i)) && j.states[i-1]!=='not_measured'))
      diff.push('ordinal '+i+' state differs from its result availability');
  if (j.added_curves!==undefined && (!Array.isArray(j.added_curves) || !j.added_curves.length))
    diff.push('added curves must be a list with something in it, or absent');
  for (const [i,c] of [...j.curves, ...(j.added_curves ?? [])].entries())
    if (!map(c) || !inPlan(String(c.ordinal)) || !positiveId(c.plan_id) || !safe(c,'row') || !Array.isArray(c.bins)
        || [c.unit,c.axis,c.basis].some(x=>typeof x!=='string' || !x)
        || c.bins.some(x=>!map(x) || !number(x.x) || !allowedStates.has(x.state)
            || !['pre','post','delta','low','high'].every(k=>safe(x,k))))
      diff.push('curve '+(i+1)+' source fields invalid');
}

function* projected(j,identity,withReason=false) {
  const fields=withReason?[...columns,'reason']:columns;
  const row = values => fields.map(k=>values[k] ?? '');
  if (j.context.resumed_runs?.length)
    yield row({identity,ordinal:0,state:'control',metric:'resumed_runs',unit:'count',value:j.context.resumed_runs.length});
  if (withReason && j.end!==undefined) {
    const end=j.end;
    const u32=n=>Number.isSafeInteger(n)&&n>=0&&n<=0xffffffff;
    if (!map(end)||typeof end.code!=='string'||!/^[a-z_]{1,40}$/.test(end.code)
        ||!u32(end.item)||!u32(end.seconds)||(end.widest_callback_ms!==undefined&&(!u32(end.widest_callback_ms)||!end.widest_callback_ms)))
      throw Error('Invalid AUTO end note');
    yield row({identity,ordinal:end.item,state:'control',metric:'end_cause_'+end.code,unit:'s',value:end.seconds});
    if(end.widest_callback_ms!==undefined)
      yield row({identity,ordinal:end.item,state:'control',metric:'end_widest_callback',unit:'ms',value:end.widest_callback_ms});
  }
  for (const [i,state] of j.states.entries()) {
    const ordinal=i+1,o=j.completed[ordinal],r=j.reports[ordinal];
    if (!o) {
      const reason=j.unavailable[ordinal];
      yield row({identity,ordinal,plan:r?.plan_id,state:'not_measured',reason});
      // The legacy verifier's 24-field projection remains as before.
      if (withReason && r?.kind===18 && r.qualifier===3 && typeof reason==='string') {
        const tail=/^STILL MOVING; last 100 ms gain ([+-](?:0|[1-9]\d*)\.\d{6}) dB$/.exec(reason);
        if (tail) {
          const value=Number(tail[1]);
          if (Number.isFinite(value))
            yield row({identity,ordinal,plan:r.plan_id,receipt:r.last_take,state:'not_measured',
              metric:'tail_gain_100ms',unit:'dB',value:Math.abs(value)<5e-7?'+0.000000':tail[1],basis:'still_moving',reason});
        }
      }
      continue;
    }
    const p=o.recipe;
    const lead={identity,ordinal,plan:p.plan,frequency_hz:p.actual_hz,level_cdbfs:p.level_cdbfs};
    if (p.cell?.Single==='Cpu') {
      for (const [index,value] of o.values.slice(0,5).entries()) {
        const [metric,unit]=statesForCpu[index];
        yield row({...lead,state,metric,unit,value,basis:'raw'});
      }
    } else {
      const quiet=p.cell?.Single==='NoiseFloor';
      const basis=quiet || ['Safety','Sync'].includes(p.cell?.Single)?'raw':'aligned';
      for (const [i,value] of o.values.entries())
        yield row({...lead,take:i+1,receipt:o.receipts[i],gain_db:quiet?'':value,state,
          metric:quiet?'quiet':'capture_gain',unit:quiet?'dBFS':'dB',value,basis});
    }
    if (r?.control_state==='verified_digital_zero') yield row({...lead,state:r.control_state,metric:'control'});
    for (const m of r?.metrics ?? [])
      yield row({...lead,state:m.state,metric:m.name,unit:m.unit,value:m.value,spread:m.spread,basis:m.basis,low:m.range?.[0],high:m.range?.[1]});
  }
  for (const [i,c] of j.curves.entries())
    for (const b of c.bins)
      yield row({identity,ordinal:c.ordinal,plan:c.plan_id,state:b.state,metric:'plot',unit:c.unit,basis:c.basis,
        curve:i+1,x:b.x,pre:b.pre,post:b.post,delta:b.delta,low:b.low,high:b.high,
        x_unit:c.axis,delta_unit:c.delta_unit,row_hz:c.row,reason:b.reason}); // the bin's own reason
  // The sweep's added frequencies: after every curve, numbered in their own list.
  for (const [i,c] of (j.added_curves ?? []).entries())
    for (const b of c.bins)
      yield row({identity,ordinal:c.ordinal,plan:c.plan_id,state:b.state,metric:'plot_added',unit:c.unit,basis:c.basis,
        curve:i+1,x:b.x,pre:b.pre,post:b.post,delta:b.delta,low:b.low,high:b.high,
        x_unit:c.axis,delta_unit:c.delta_unit,row_hz:c.row,reason:b.reason});
}

// Rows that carry no measured signal: controls, unfinished items and the processing-time item.
function noChannel(j,row) {
  const ordinal=row[1], metric=row[9], o=j.completed[ordinal];
  return metric==='control' || String(metric).startsWith('end_') || !o || o.recipe.cell?.Single==='Cpu';
}

function cellsMatch(value,raw) {
  if (typeof value==='bigint' || Number.isSafeInteger(value) && !Object.is(value,-0))
    return raw===String(value);
  if (typeof value==='number')
    return /^-?(?:0|[1-9][0-9]*)(?:\.[0-9]+)?(?:[eE][+-]?[0-9]+)?$/.test(raw) && Object.is(Number(raw),value);
  return raw===value;
}

function compareCsv(j,csv,identity,diff) {
  const text=new TextDecoder('utf-8',{fatal:true}).decode(csv);
  const withChannel=text.startsWith(channelHeader+'\r\n');
  const withReason=withChannel || text.startsWith(reasonHeader+'\r\n');
  const fields=withReason?[...columns,'reason']:columns;
  const width=fields.length+(withChannel?1:0);
  let lines;
  if(withReason) {
    try { lines=parseReasonRows(text); } catch(e) { diff.push(e.message); return; }
  } else {
    if (!text.endsWith('\r\n') || /(?<!\r)\n|\r(?!\n)/.test(text)) diff.push('CSV does not use writer CRLF');
    // Old files retain the previous strict byte/line handling.
    const body=text.endsWith('\r\n')?text.slice(0,-2):text;
    lines=body.split(/\r?\n/);
    if (lines.shift()!==columns.join(',')) diff.push('CSV header differs');
    lines=lines.map(line=>line.split(','));
  }
  let n=0;
  for (const row of projected(j,identity,withReason)) {
    const actual=lines[n];
    n++;
    if (!actual) { diff.push('CSV row '+n+' missing'); break; }
    if (actual.length!==width) { diff.push('CSV row '+n+' column count differs'); continue; }
    const wrong=row.flatMap((v,i)=>cellsMatch(v,actual[i])?[]:[fields[i]]);
    if (withChannel && actual[width-1] && noChannel(j,row)) wrong.push('channel');
    if (wrong.length) diff.push('CSV row '+n+' differs: '+wrong.join(','));
    if (diff.length>=32) break;
  }
  if (diff.length<32 && n<lines.length) diff.push('CSV has extra rows');
}

export function checkMeasure(jsonBytes,csvBytes,standard) {
  const differences=[],unknown=[];
  let j;
  try { j=parse(jsonBytes); } catch { return status(['JSON not readable'],unknown,{}); }
  if (!map(j)) return status(['JSON root is not a record'],unknown,{});
  if (j.schema!=='hypha.auto.v2') return checkLegacy(j,csvBytes,standard,differences,unknown);
  const summary={mode:'auto',filePlan:Array.isArray(j.plan)?j.plan.length:null,
    completed:map(j.completed)?Object.keys(j.completed).length:null,
    statesMeasured:Array.isArray(j.states)?j.states.filter(x=>x==='measured').length:null,
    unavailable:map(j.unavailable)?Object.keys(j.unavailable).length:null,stopped:j.stopped};
  if (!map(j.context) || !map(j.reports) || !map(j.completed) || !map(j.unavailable) || !Array.isArray(j.curves)
      || !Array.isArray(j.plan) || !j.plan.length || j.plan.length>maxPlan || !Array.isArray(j.states)
      || j.states.length!==j.plan.length) return status(['AUTO JSON shape/plan/state count invalid'],unknown,summary);
  if (standard!==undefined && !['quick','full'].includes(standard)) differences.push('expected quick or full');
  else if (standard!==undefined && summary.filePlan!==(standard==='quick'?34:184))
    differences.push('file plan '+summary.filePlan+' differs from requested standard '+standard);
  if (j.condition_name!=='AUTO') differences.push('AUTO schema/condition name disagree');
  if (!j.plan.every(validCell)) differences.push('AUTO plan contains an invalid item');
  series(j,differences);
  if (csvBytes===undefined) unknown.push('No original CSV supplied; JSON/CSV equality is unverified');
  else if (differences.length===0) {
    const identity='hypha.auto.v2:'+j.context.hypha_version+':'+j.context.run+':'+createHash('sha256').update(jsonBytes).digest('hex');
    try { compareCsv(j,csvBytes,identity,differences); } catch(e) { differences.push(e.message==='Invalid AUTO end note'?e.message:'CSV is not readable UTF-8'); }
  } else unknown.push('CSV equality not checked because prerequisite JSON checks did not pass');
  return status(differences,unknown,summary);
}

function main(args) {
  const parsed=new Map();
  for (let i=0;i<args.length;i+=2) {
    if (!['--json','--csv','--standard'].includes(args[i]) || !args[i+1] || parsed.has(args[i])) throw new Error('usage: --json FILE [--csv FILE] [--standard quick|full]');
    parsed.set(args[i],args[i+1]);
  }
  if (!parsed.has('--json')) throw new Error('--json FILE is required');
  const verdict=checkMeasure(readInput(parsed.get('--json')),parsed.has('--csv')?readInput(parsed.get('--csv')):undefined,parsed.get('--standard'));
  console.log(verdict.status+' '+JSON.stringify(verdict.summary));
  for (const msg of verdict.differences) console.log('DIFF '+msg);
  for (const msg of verdict.unknown) console.log('UNVERIFIED '+msg);
  return verdict.status==='PASS'?0:verdict.status==='FAIL'?1:2;
}

if (process.argv[1] && import.meta.url===pathToFileURL(process.argv[1]).href) {
  try { process.exitCode=main(process.argv.slice(2)); }
  catch (e) { console.error('ERROR '+e.message); process.exitCode=2; }
}
