#!/usr/bin/env python3
"""Source-level size envelopes. No actual mapping or audio process is opened."""
import csv,sys,json,pathlib
out=pathlib.Path(sys.argv[1])
# AnalysisRequest writer doesn't add an independent bound. Conservative maximal
# valid ASCII identity shapes, and both optional fields for an upper envelope;
# supported actual analysis modes do not use both simultaneously.
def js(x):return len(json.dumps(x,separators=(',',':'),ensure_ascii=True).encode())
req=js(dict(schema='kirin_hypha_analysis_request_v4',request_id='a'*36,requested_by_post_instance_id='b'*64,target_pre_instance_id='c'*64,sample_rate=192000,analysis_mode=3,channel_mode=3,spectrum_scope=1,state_epoch_samples=-9223372036854775808,expires_at_unix_ms=9223372036854775807,attack_band=8))
ready=js(dict(schema='kirin_hypha_analysis_ready_v1',request_id='a'*36,target_pre_instance_id='c'*64,sample_rate=192000,observed_presentation_end_samples=-9223372036854775808,rearm_required=False,expires_at_unix_ms=9223372036854775807))
spectrum=68+8*(36+256*4)
perceptual=32+16*201
attack=92+1200*12+600*24+240*460+4+240*(20+8+8+8+20+2*(96+64))+(160+240*(48+20))
assert spectrum==8548 and perceptual==3248 and attack==247936
slots=[
('Request',req,2048,2048,2048,'valid-bound conservative JSON model, no independent writer clamp; analysis_exchange_protocol.rs:13,15-36,151-160'),
('Ready',ready,2048,2048,2048,'valid-bound conservative JSON model, no independent writer clamp; analysis_exchange_protocol.rs:40-84,165-180'),
('Spectrum',spectrum,16384,16384,16384,'68+8*(36+256*4); spectrum_exchange_codec.rs:61-119, spectrum_runtime_spectrum_history.rs:5, spectrum.rs:25'),
('Perceptual',perceptual,4096,4096,4096,'32+16*201 fixed wire; perceptual_exchange_codec.rs:48-78, spectrum_runtime_state.rs:18'),
('Attack',attack,262144,196608,262144,'fixed max v5; attack_exchange_codec.rs:25-46; actual native fixture unrun'),
('Local Blind Request',4096,4096,4096,4096,'writer-reject bound; local_blind_capture_protocol.rs:16,276'),
('Local Blind Armed',2048,2048,2048,2048,'writer-reject bound; local_blind_capture_protocol.rs:17,380'),
]
rows=[]
for rate in [44100,48000,88200,96000,176400,192000]:
 for channels in [1,2]:
  for slot,w,read,old,new,ref in slots:
   rows.append([rate,channels,slot,w,read,old,new,max(0,w-old),max(0,w-new),'fixed wire maximum independent of rate/ch; validity of actual channel mode still required',ref])
assert len(rows)==84 and sum(x[7]>0 for x in rows)==12 and max(x[8] for x in rows)==0
with out.open('w',newline='') as f:
 w=csv.writer(f,delimiter='\t',lineterminator='\n');w.writerow(['rate_hz','channels','slot','writer_bytes_max_or_model','reader_max_bytes','old_windows_capacity','new_windows_capacity','old_deficit_bytes','new_deficit_bytes','classification','source']);w.writerows(rows)
print('84 rows; old attack deficits 12/84; new deficit 0; valid Request/Ready JSON conservative model',req,ready,'not native')
