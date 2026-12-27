"""Concrete fixed recipe/value locations; source-based audit, not actual DAW.
Counts are validated against authoritative 34/184 source test; adaptive rows outside fixed list."""
import csv,sys
states=['measured','varying','below_floor','out_of_range','clipped','not_measured','stopped','pending','changed']
single=['Safety','Sync','Sweep','Pink']
quick=['AttackRelease','Step','Harmonics18','HarmonicSweep','Smpte','Alias','Left','Right','Mid','Side','Loudness','TruePeak']
full=['AttackRelease','Step','Burst','Harmonics18','Harmonics6','NoiseFloor','Thdn','Smpte','TwinTone','HarmonicSweep','Alias','Left','Right','Mid','Side','Loudness','TruePeak','TruePeakPair']
metrics={'Sync':['loopback'],'Sweep':['sweep_measured','sweep_valid','sweep_total'],
'Pink':['min_coherence'],'AttackRelease':['attack_63','attack_10_to_90','release_63','release_10_to_90','compressor_attack?','compressor_release?'],
'Step':['overshoot','settle'],'Burst':['overshoot','settle'],'Harmonics18':['thd'],'Harmonics6':['thd'],'HarmonicSweep':['harmonic_peak','harmonic_order','harmonic_input'],
'NoiseFloor':['noise_floor'],'Thdn':['thdn'],'Smpte':['excess'],'TwinTone':['excess'],'Alias':['excess'],'Left':['direct'],'Right':['direct'],'Mid':['direct'],'Side':['direct'],
'Loudness':['loudness'],'TruePeak':['true_peak'],'TruePeakPair':['true_peak'],'Cpu':['median','p99','median_budget','p99_budget','observations'],'LowHarmonics':['low_profile_metrics: conditional'],'LowModulation':['low_profile_metrics: conditional'],'LowStep':['low_profile_metrics: conditional']}
w=csv.writer(sys.stdout,delimiter='\t')
w.writerow(['mode','ordinal','recipe','concreteValue','calculation_source','ffi_source','screen_source','copy_source','csv_source','saved_source',*states])
for mode in ['QUICK','FULL']:
 cells=list(single)
 for third in ([7,17,26] if mode=='QUICK' else range(1,30)):
  for level in range(-2400,1,1200 if mode=='QUICK' else 600):cells.append(f'Gain({2*third},{level})')
 for level in range(-4200 if mode=='QUICK' else -3600,1,600 if mode=='QUICK' else 300):cells.append(f'Static({level})')
 cells+=(quick if mode=='QUICK' else full)+['Cpu']+([] if mode=='QUICK' else ['LowHarmonics','LowModulation','LowStep'])
 assert len(cells)==(34 if mode=='QUICK' else 184)
 for i,cell in enumerate(cells,1):
  take=1 if cell=='Safety' else 3
  vals=metrics.get(cell,[])
  if cell.startswith('Gain'):vals=['gain','input','thd']
  if cell.startswith('Static'):vals=['gain','input','tail_window_delta?']
  if cell=='Cpu':allvals=vals
  else:allvals=[f'capture_value_take_{j}' for j in range(1,take+1)]+vals
  for v in allvals:
   raw=v.startswith('capture_value_take_')
   status=['numeric if qualified','range/input coordinate only' if not raw else 'individual proven raw take; not aggregate','reason/no numeric','reason/no numeric','reason/no numeric','reason/no numeric','completed prior receipt only','reason/no numeric','previous result separately labelled only']
   w.writerow([mode,i,cell,v,'measure_product_auto.rs:289-440 / measure_auto_session.rs:125-152','measure_product_file.rs:69-330 / measure_display_auto_bin.rs:1-49','ProductAutoRows.h:250-310 / SignalResultPainter.cpp:403-424','measure_display_ffi.rs:172-224 / ProductAutoExport.h:20-41','measure_auto_file.rs:357-470','measure_auto_file.rs:142-316',*status])
for mode,vals in [('SIGNAL',['pre_lufs_m','post_lufs_m','delta_lu','pre_peak_dbfs','gain','thd','delay_1','delay_2','delay_3']),('SOUND',['pre_lufs_m','post_lufs_m','delta_lu'])]:
 for v in vals:
  w.writerow([mode,'',mode,v,'measure_product_signal_file.rs:102-139' if mode=='SIGNAL' else 'measure_sound_result.rs:37-133','measure_display_file_ffi.rs:55','SignalResultPainter.cpp:403-424','measure_display_ffi.rs:172-224','measure_result_bundle.rs:CSV v1','measure_export.rs:232-291','numeric if qualified','range only if exact endpoints','reason/no numeric','reason/no numeric','reason/no numeric','reason/no numeric','prior sealed result only','reason/no numeric','previous result separately labelled'])
