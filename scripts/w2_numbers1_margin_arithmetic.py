#!/usr/bin/env python3
# Explicit, source-only arithmetic; no native code, subprocess, or product audio.
from pathlib import Path
from math import ceil, floor
import csv, sys
rates=[44100,48000,88200,96000,176400,192000]
rows=[]
def rnd(x): return floor(x+0.5)
def capture(rate): return 262144 if rate>96000 else 131072 if rate>48000 else 65536
def bounds(kind,hz,rate,sec=1,lead=.1):
    if kind=='fold': return (8192,8192,0,8192,0,0,'IMPOSSIBLE')
    if kind=='harm':
        frames=capture(rate); hz=rnd(1000*frames/rate)*rate/frames
    else: frames=rnd(sec*rate)
    tail=ceil(.1*rate); first=ceil(lead*rate); n=ceil(max(2,ceil(.15*hz))*rate/hz)
    count=(frames-tail-first)//n
    g=rnd(max(1,ceil(.15*hz))*rate/hz); gainstart=frames-rnd(.1*rate)-3*g
    last=frames-tail
    if count<3: return (frames,n,'NM','NM',gainstart,tail,'NM')
    start=last-count*n
    return (frames,n,start,last,gainstart,tail,'OK' if start>=ceil(.15*rate) else 'EARLY')
def add(id,kind,hz,level,sec=1,src=''):
    row=[id,kind,hz,level,sec,src];
    for rate in rates:
        a=bounds(kind,hz,rate,sec,.1); b=bounds(kind,hz,rate,sec,.15)
        row.extend(['/'.join(map(str,a)), '/'.join(map(str,b))])
    rows.append(row)
for plan,thirds,levels in [('QUICK',[7,17,26],[-24,-12,0]),('FULL',range(1,30),[-24,-18,-12,-6,0])]:
    i=5
    for t in thirds:
        for level in levels:
            hz=rnd(20*2**(t/3)); add(f'{plan} {i}','gain',hz,level,src='measure_auto_refinement.rs:70-95;measure_stimulus_segments.rs:194-235;measure_metric_analysis.rs:216-231;level_frequency.rs:74-84;harmonic_temporal.rs:12-24,260-279;gain_windows.rs:112-120');i+=1
for id in ['QUICK 24','FULL 166','FULL 167','FULL 169','SIGNAL 27','SIGNAL 28']:
    add(id,'harm',1000,'-6' if id in ['FULL 167','SIGNAL 28'] else '-18',src='measure_stimulus_segments.rs:297-318;measure_tone_group.rs:102-141;harmonic_steady.rs:67-105;harmonic_temporal.rs:12-24,260-279')
for id,base in [('QUICK 26',20),('FULL 170',20),('FULL 171',1000),('SIGNAL 40',20),('SIGNAL 41',1000)]:
    add(id,'imd',base,'-18',src='measure_stimulus_segments.rs:320-335;measure_external_reference.rs:50-105,123-169;imd_temporal.rs:296-319,364-385')
for id in ['QUICK 27','FULL 173','SIGNAL 42']:
    add(id,'fold',0,'-18',src='measure_stimulus_segments.rs:409-447;measure_external_reference.rs:222-255,275-279;no safe window in current dwell')
for x in range(61):
    add(f'SIGNAL 11 x={x}','gain',rnd(20*2**(x/6)),'variable',src='measure_product_program.rs:55-99;measure_product_resolve.rs:115-134;shared grid reader as above')
for sec in [.1,.6,.7,1.,6.]:
    add(f'SIGNAL purpose1 wave1 frames={sec}*rate','gain',1000,'variable',sec,src='measure_product_program.rs:128-149;measure_metric_analysis.rs:216-231;gain_judgement.rs:18-25;gain_windows.rs:112-120')
for sec in [1,2]:
    add(f'SIGNAL12 dwell {sec}s','gain',1000,'variable',sec,src='measure_product_program.rs:64;measure_auto_session.rs:40-44;measure_stimulus_segments.rs:194-235;measure_metric_static.rs:177')
p=Path(sys.argv[1]); head=['item','kind','Hz/base (harmonic actual rate-specific)','dBFS','dwell secs (harm/fold rate-dependent)','source']
for r in rates: head +=[str(r)+' old:frames/w/start/end/gain_start/tail/state',str(r)+' new:frames/w/start/end/gain_start/tail/state']
with p.open('w') as f:
    w=csv.writer(f,delimiter='\t',lineterminator='\n');w.writerow(head);w.writerows(rows)
early=0; postbad=0; nm=0; folds=0
for row in rows:
    for i in range(6,18,2):
        old=row[i].split('/')[-1]; new=row[i+1].split('/')[-1];early+=old=='EARLY';postbad+=new=='EARLY';nm+=new=='NM';folds+=new=='IMPOSSIBLE'
print('ROWS',len(rows),'RATE_CASES',len(rows)*6,'BEFORE_EARLY',early,'CANDIDATE_EARLY',postbad,'NOT_MEASURED',nm,'FOLD_IMPOSSIBLE',folds)
assert early>0 and postbad==0
