import assert from 'node:assert/strict';
import { createHash } from 'node:crypto';
import { readFileSync } from 'node:fs';
import { join } from 'node:path';
import { test } from 'node:test';
import { checkMeasure } from './check_n1668_measure_readback.mjs';

const header='identity,ordinal,plan,frequency_hz,level_cdbfs,take,receipt,gain_db,state,metric,unit,value,spread,basis,curve,x,pre,post,delta,low,high,x_unit,delta_unit,row_hz';
const doc = () => ({schema:'hypha.auto.v2',condition_name:'AUTO',context:{run:7,pair_epoch:2,hypha_version:'1.1.60',sample_rate:48000,buffer_frames:480},
  plan:[{Static:1000},{Single:'Comp'}],stopped:false,states:['measured','not_measured'],
  completed:{1:{recipe:{cell:{Static:1000},plan:11,actual_hz:1000,level_cdbfs:-3600},receipts:[77],evidence:[{point:{ordinal:1,run:7}}],values:[0]}},
  reports:{1:{ordinal:1,plan_id:11,session:7,pair_epoch:2,metrics:[{name:'m',unit:'dBFS',basis:'aligned',value:-36,spread:0,range:[-36,-36],state:'measured'}]}},
  unavailable:{2:'Reason not inferred'},curves:[{ordinal:1,plan_id:11,unit:'dBFS',basis:'aligned',axis:'Hz',delta_unit:'dB',
    bins:[{x:1000,pre:-36,post:-36,delta:0,low:-36,high:-36,state:'measured'}]}]});
const json = (j=doc()) => Buffer.from(JSON.stringify(j));
function csv(bytes,edit = (rows)=>rows) {
  const identity='hypha.auto.v2:1.1.60:7:'+createHash('sha256').update(bytes).digest('hex');
  const make=(selected)=>[identity,...Array.from({length:23},(_,k)=>selected[k+1]??'')];
  const rows=[
    make({1:1,2:11,3:1000,4:-3600,5:1,6:77,7:0,8:'measured',9:'capture_gain',10:'dB',11:0,13:'aligned'}),
    make({1:1,2:11,3:1000,4:-3600,8:'measured',9:'m',10:'dBFS',11:-36,12:0,13:'aligned',19:-36,20:-36}),
    make({1:2,8:'not_measured'}),
    make({1:1,2:11,8:'measured',9:'plot',10:'dBFS',13:'aligned',14:1,15:1000,16:-36,17:-36,18:0,19:-36,20:-36,21:'Hz',22:'dB'}),
  ];
  return Buffer.from([header,...edit(rows).map(x=>x.join(','))].join('\r\n')+'\r\n');
}

test('writer-compatible columns preserve zero, null blank, curve units and source bytes', () => {
  const bytes=json();
  assert.equal(checkMeasure(bytes,csv(bytes)).status,'PASS');
  assert.equal(checkMeasure(bytes).status,'UNVERIFIED');
  assert.equal(checkMeasure(bytes,csv(bytes),'quick').status,'FAIL');
  const changed=Buffer.concat([bytes,Buffer.from(' ')]);
  assert.match(checkMeasure(changed,csv(bytes)).differences.join(),/identity/);
});

test('one changed numerical value and one removed row are found separately', () => {
  const bytes=json();
  const value=csv(bytes,rows=>{rows[1][11]=-35.9999; return rows});
  const row=csv(bytes,rows=>rows.slice(0,-1));
  assert.match(checkMeasure(bytes,value).differences.join(),/value/);
  assert.match(checkMeasure(bytes,row).differences.join(),/row 4 missing/);
});

test('exact CSV trailer does not absorb an added blank row or a changed final cell', () => {
  const sample = json({schema:'hypha.auto.v2',condition_name:'AUTO',context:{run:7,pair_epoch:2,hypha_version:'1.1.60',sample_rate:48000,buffer_frames:480},
    plan:[{Single:'Comp'}], completed:{}, reports:{}, unavailable:{1:'Unavailable for this trial'}, stopped:false,
    states:['not_measured'], curves:[]});
  const identity='hypha.auto.v2:1.1.60:7:'+createHash('sha256').update(sample).digest('hex');
  const row=[identity,...Array(23).fill('')]; row[1]=1; row[8]='not_measured';
  const content=[header,row.join(',')].join('\r\n');
  assert.equal(checkMeasure(sample,Buffer.from(content+'\r\n')).status,'PASS');
  assert.match(checkMeasure(sample,Buffer.from(content+'\r\n\r\n')).differences.join(),/extra rows/);
  assert.match(checkMeasure(sample,Buffer.from(content+' \r\n')).differences.join(),/row_hz/);
});

test('reason is required for actual unavailable, not coerced from unobserved', () => {
  const j=doc(); j.unavailable[2]='';
  assert.match(checkMeasure(json(j)).differences.join(),/without a reason/);
  const stopped=doc();
  stopped.stopped=true;
  delete stopped.unavailable[2];
  assert.equal(checkMeasure(json(stopped)).status,'UNVERIFIED');
});

test('equal numbers cannot take the place of the same mode and planned item', () => {
  const mode=doc(); mode.condition_name='SIGNAL';
  assert.match(checkMeasure(json(mode)).differences.join(),/schema\/condition/);
  const recipe=doc(); recipe.plan[0]={Static:1200};
  assert.match(checkMeasure(json(recipe)).differences.join(),/declared plan item/);
  const kind=doc(); kind.plan[1]={kind:'Unknown'};
  assert.match(checkMeasure(json(kind)).differences.join(),/invalid item/);
});

test('valid resumed run and mismatched pair/take remain different', () => {
  const j=doc();
  j.context.resumed_runs=[{run:6,pair_epoch:2}];
  j.reports[1].session=6;
  j.completed[1].evidence[0].point.run=6;
  const bytes=json(j);
  const resumed=csv(bytes,rows=>{
    const head=[rows[0][0],...Array(23).fill('')];
    head[1]=0;head[8]='control';head[9]='resumed_runs';head[10]='count';head[11]=1;
    return [head,...rows];
  });
  assert.equal(checkMeasure(bytes,resumed).status,'PASS');
  j.context.resumed_runs[0].pair_epoch=3;
  assert.match(checkMeasure(json(j)).differences.join(),/different pair/);
  j.context.resumed_runs=[];
  assert.match(checkMeasure(json(j)).differences.join(),/different run/);
});

test('SOUND, SIGNAL and missing value are distinguishable; do not invent a sidecar', () => {
  const result = (id,unit,value) => ({id,unit,value,state:'measured'});
  const sound={schema_version:1,sample_rate_hz:48000,source:{mode:'sound',start_sample:12,end_sample_exclusive:19212},
    plan:{id:'sound-lufs-m',signal:null,duration_samples:19200},results:[result('pre_lufs_m','LUFS',-23),result('post_lufs_m','LUFS',-23),result('delta_lu','LU',0)]};
  assert.equal(checkMeasure(json(sound)).status,'PASS');
  assert.equal(checkMeasure(json(sound),Buffer.from('other')).status,'UNVERIFIED');
  sound.source.end_sample_exclusive+=1;
  assert.match(checkMeasure(json(sound)).differences.join(),/400 ms/);
  const signal={...sound,source:{mode:'signal'},plan:{signal:'sine'},results:[result('pre','dBFS',-23)]};
  assert.equal(checkMeasure(json(signal)).status,'PASS');
  signal.results[0].value=null;
  assert.equal(checkMeasure(json(signal)).status,'FAIL');
});

const inputRoot=process.env.HYPHA_N1668_READONLY_ORIGINALS;
test('four recorded Windows AUTO files: originals read once, mutated copies only in memory',
  {skip: !inputRoot}, () => {
    for (const [time,n,plan] of [['165433',35,'quick'],['184002',35,'quick'],['191234',181,'full'],['195355',181,'full']]) {
      const original = readFileSync(join(inputRoot,'Hypha-MEASURE-20261222-'+time+'.hyphameasure'));
      const actual = checkMeasure(original);
      assert.equal(actual.status,'UNVERIFIED',time);
      assert.equal(actual.summary.filePlan,n,time);
      assert.equal(checkMeasure(original,undefined,plan).status,'FAIL',time);
      const reason = JSON.parse(original);
      reason.unavailable[Object.keys(reason.unavailable)[0]]='';
      assert.match(checkMeasure(json(reason)).differences.join(),/without a reason/,time);
      const wrongRun=JSON.parse(original);
      wrongRun.reports[Object.keys(wrongRun.reports)[0]].session=999999;
      assert.match(checkMeasure(json(wrongRun)).differences.join(),/different run/,time);
    }
  });
test('legacy SOUND/SIGNAL measured delta agrees with actual paired levels, not merely CSV identity',()=>{
 const result=(id,unit,value)=>({id,unit,value,state:'measured'});
 const j={schema_version:1,sample_rate_hz:48000,source:{mode:'sound',start_sample:12,end_sample_exclusive:19212},
 plan:{id:'sound-lufs-m',signal:null,duration_samples:19200},
 results:[result('pre_lufs_m','LUFS',-23),result('post_lufs_m','LUFS',-29),result('delta_lu','LU',0)]};
 assert.match(checkMeasure(json(j)).differences.join(),/delta arithmetic/);
 j.results[2].value=-6;assert.equal(checkMeasure(json(j)).status,'PASS');
 j.source={mode:'signal'};j.plan={id:'signal-2',signal:'pink'};j.results[2].value=0;
 assert.match(checkMeasure(json(j)).differences.join(),/delta arithmetic/);
 j.results[2].value=-6;assert.equal(checkMeasure(json(j)).status,'PASS');
});

test('reason format adds one exact field and keeps the old writer contract',()=>{
 const j=doc(), bytes=json(j);
 const original=csv(bytes).toString();
 const upgrade=(reason)=>Buffer.from(original.trimEnd().split('\r\n').map((line,i)=>line+','+(i===0?'reason':i===3?reason:'')).join('\r\n')+'\r\n');
 assert.equal(checkMeasure(bytes,csv(bytes)).status,'PASS');
 assert.equal(checkMeasure(bytes,upgrade(j.unavailable[2])).status,'PASS');
 assert.match(checkMeasure(bytes,upgrade('different')).differences.join(),/reason/);
 assert.match(checkMeasure(bytes,Buffer.from(upgrade(j.unavailable[2]).toString().replace('row_hz,reason','reason,row_hz'))).differences.join(),/header/);
 assert.equal(checkMeasure(bytes,Buffer.from(upgrade(j.unavailable[2]).toString().replace('row_hz,reason','row_hz,reason,extra'))).status,'FAIL');
});
test('reason exact roundtrip handles punctuation without altering 24 columns',()=>{
 const j=doc();j.unavailable[2]='A, "B"\nC';
 const bytes=json(j), original=csv(bytes).toString();
 const rows=original.trimEnd().split('\r\n');
 const encoded='"A, ""B""\nC"';
 const next=Buffer.from(rows.map((line,i)=>line+','+(i===0?'reason':i===3?encoded:'')).join('\r\n')+'\r\n');
 assert.equal(checkMeasure(bytes,next).status,'PASS');
 assert.equal(checkMeasure(bytes,Buffer.from(next.toString().replace('""B""','""X""'))).status,'FAIL');
});

test('new moving-tail reason remains exact, including signed six decimals and primary row',()=>{
 const j=doc();j.unavailable[2]='STILL MOVING; last 100 ms gain +1.000000 dB';
 j.reports[2]={ordinal:2,session:7,pair_epoch:2,plan_id:12,kind:18,qualifier:3,last_take:78,metrics:[]};
 const bytes=json(j), old=csv(bytes,rows=>{rows[2][2]=12;return rows}).toString().trimEnd().split('\r\n');
 const reason=j.unavailable[2], tail=Array(25).fill('');
 tail[0]=old[1].split(',')[0];tail[1]=2;tail[2]=12;tail[6]=78;tail[8]='not_measured';tail[9]='tail_gain_100ms';tail[10]='dB';tail[11]='+1.000000';tail[13]='still_moving';tail[24]=reason;
 const out=old.map((line,i)=>line+','+(i===0?'reason':i===3?reason:''));
 out.splice(4,0,tail.join(','));
 assert.equal(checkMeasure(bytes,Buffer.from(out.join('\r\n')+'\r\n')).status,'PASS');
 assert.equal(checkMeasure(bytes,Buffer.from(out.join('\r\n').replace(',+1.000000,',',1,')+'\r\n')).status,'FAIL');
 assert.equal(checkMeasure(bytes,Buffer.from(out.slice(0,4).concat(out.slice(5)).join('\r\n')+'\r\n')).status,'FAIL');
});
test('new end control rows keep reason blank with exact old fields',()=>{
 const j=doc();j.stopped=true;j.end={code:'evidence_stale',item:2,seconds:55,widest_callback_ms:640};
 const bytes=json(j),old=csv(bytes).toString().trimEnd().split('\r\n');
 const control=(metric,unit,value)=>{const r=Array(25).fill('');r[0]=old[1].split(',')[0];r[1]=2;r[8]='control';r[9]=metric;r[10]=unit;r[11]=value;return r.join(',');};
 const out=old.map((line,i)=>line+','+(i===0?'reason':i===3?j.unavailable[2]:''));
 out.splice(1,0,control('end_cause_evidence_stale','s',55),control('end_widest_callback','ms',640));
 assert.equal(checkMeasure(bytes,Buffer.from(out.join('\r\n')+'\r\n')).status,'PASS');
 assert.equal(checkMeasure(bytes,Buffer.from(out.join('\r\n').replace('end_cause_evidence_stale','end_cause_service_gap')+'\r\n')).status,'FAIL');
});

test('a quoted text field before the reason is one field',()=>{
 const j=doc();j.reports[1].metrics[0].basis='taken away; three takes, "each"';
 const bytes=json(j), rows=csv(bytes).toString().trimEnd().split('\r\n');
 const quoted='"taken away; three takes, ""each"""';
 const next=rows.map((line,i)=>line.replace(',m,dBFS,-36,0,aligned,',`,m,dBFS,-36,0,${quoted},`)+','+(i===0?'reason':i===3?j.unavailable[2]:''));
 assert.equal(checkMeasure(bytes,Buffer.from(next.join('\r\n')+'\r\n')).status,'PASS');
 assert.equal(checkMeasure(bytes,Buffer.from(next.join('\r\n').replace(quoted,'taken away; three takes, each')+'\r\n')).status,'FAIL');
});

test('the channel column after reason is read, and only rows with a signal may name one',()=>{
 const j=doc(), bytes=json(j), rows=csv(bytes).toString().trimEnd().split('\r\n');
 const make=(channels,reason=j.unavailable[2])=>Buffer.from(rows.map((line,i)=>line+','
   +(i===0?'reason,channel':(i===3?reason:'')+','+channels[i-1])).join('\r\n')+'\r\n');
 assert.equal(checkMeasure(bytes,make(['L','L','','L'])).status,'PASS');
 assert.match(checkMeasure(bytes,make(['L','L','L','L'])).differences.join(),/channel/);
 assert.match(checkMeasure(bytes,make(['L','left','','L'])).differences.join(),/channel/);
 assert.match(checkMeasure(bytes,Buffer.from(make(['L','L','','L']).toString().replace(/,L\r\n$/,'\r\n'))).differences.join(),/column count/);
});

test('a plot row keeps the reason of its own bin',()=>{
 const j=doc();j.curves[0].bins[0].reason='not taken, "here"';
 const bytes=json(j), rows=csv(bytes).toString().trimEnd().split('\r\n'), q='"not taken, ""here"""';
 const make=(plot)=>Buffer.from(rows.map((line,i)=>line+','+(i===0?'reason,channel':(i===3?j.unavailable[2]:i===4?plot:'')+','+(i===3?'':'L'))).join('\r\n')+'\r\n');
 assert.equal(checkMeasure(bytes,make(q)).status,'PASS');
 assert.match(checkMeasure(bytes,make('')).differences.join(),/reason/);
});
