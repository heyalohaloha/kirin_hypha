"""Structural coverage eligibility ONLY; never count product passes."""
import csv,sys,collections
# Key classification derived from Rust adapter dispatch. Product execution remains 0.
p=sys.argv[1]
r=collections.defaultdict(collections.Counter)
why=collections.defaultdict(collections.Counter)
for q in csv.DictReader(open(p),delimiter='\t'):
 src=q['source'];m=q['metric'];state=q['state'];v=bool(q['truth']);c=q['conditions'];x=q['recipe']
 # isolate row identity by owning source
 if 'sweep96' in src or 'N1826-' in src:
  tag='N1826:'+('phase' if 'phase' in src else 'hidden' if 'hidden' in src else q['noise'])
  if 'phase' in src or 'hidden' in src:mode='UNRESOLVED';reason='matched route/alignment+tail capture; independent exact delayed/hidden fixture exists'
  else:mode='value' if state=='value' and v else 'reason';reason='native separated 96-order readback and real same-owner captures'
 elif 'quiet-xorshift' in src:
  tag='N1827:quiet';mode='UNRESOLVED';reason='gate only not full numeric/reason contract; actual FULL and transfer paired quiet capture needed'
 elif 'detuned-states' in src:
  tag='N1827:detuned';mode='reason';reason='R4 native stationary per-row receipt'
 elif 'N1828-' in src or 'holdout-xorshift' in src:
  tag='N1828:holdout' if 'holdout' in src else 'N1828:correlated'
  mode='reason';reason='native last450ms temporal state; numeric settled scalar not counted'
 elif 'N1829-' in src:
  tag='N1829:time'
  valid=m in ('attack63','attack10_90','release63','release10_90') and 'channel=L;' in c
  mode='value' if valid and v else 'reason' if valid and state=='not_measured' else 'UNRESOLVED';reason='aligned envelope and other channels/step/different conditions require corresponding product entry'
 elif 'fold-1sec' in src:
  tag='N1830:FOLD-1s';mode='value' if state=='independent_value' else 'reason' if state in ('nonunique','not_fold') else 'UNRESOLVED';reason='same 1s native and verified capture floor/fundamental'
 elif 'N1830-' in src:
  tag='N1830:distortion';valid=m.split(':')[0] in ('Harmonics6','Harmonics18','THD+N','LowHarmonics','SMPTE','TwinTone') and not ('dense=;' in c and v)
  mode='value' if valid and v else 'reason' if valid else 'UNRESOLVED';reason='true analog mechanism/fold overlap, oversampling/traces/TP separate and LowModulation actual'
 elif 'N1831-' in src:
  tag='N1831:stereo';valid=('context=LR' in c or 'context=MS' in c) and state!='out_of_range'
  mode='value' if valid and v else 'reason' if valid else 'UNRESOLVED';reason='energy/phase slopes, rate/band exception, WIDTH and actual saved data'
 elif 'level-independent' in src:
  tag='N1832:independent';mode='value' if v else 'reason';reason='independent Rust vs Python only, not product'
 elif 'level-r2' in src or 'N1832-' in src:
  tag='N1832:level';valid=m in ('VU_L','VU_R','LUFS_M','LUFS_S','LUFS_I','CREST','MAX_M','PSR','PEAK','PEAK_HOLD','CORR','LRA')
  mode='value' if valid and v else 'reason' if valid and m in ('LUFS_M','LUFS_S','LUFS_I','PSR','MAX_M') and 'role=DELTA;' not in c else 'UNRESOLVED';reason='TP8 not product 4x/2x, raw/SHARP/PLR/specific maxima/floor, actual acceptance contract'
 else:raise ValueError(q)
 r[tag][mode]+=1
 if mode=='UNRESOLVED':why[tag][reason]+=1
w=csv.writer(sys.stdout,delimiter='\t',lineterminator='\n');w.writerow(('section','value_candidate','reason_candidate','UNRESOLVED','total','native_pass','remaining_requirement'))
for k,x in sorted(r.items()):w.writerow((k,x['value'],x['reason'],x['UNRESOLVED'],x.total(),0,';'.join(why[k])))
w.writerow(('TOTAL',sum(x['value']for x in r.values()),sum(x['reason']for x in r.values()),sum(x['UNRESOLVED']for x in r.values()),sum(x.total()for x in r.values()),0,'native unexecuted'))
