import csv, re, struct, json, pathlib, sys
p=pathlib.Path(sys.argv[1]);s=p.read_text();span=s.split('for m in &r.metrics {',1)[1].split('    for (i, c)',1)[0]
fmt=re.search(r'"(\{lead\},,,,\{\}[^"]+)\\r\\n"',span)[1]
new='number(history_delta)' in span and 'PlotEvidence::History' in span and 'after_loud - after_silence' in span
header='identity,ordinal,plan,frequency_hz,level_cdbfs,take,receipt,gain_db,state,metric,unit,value,spread,basis,curve,x,pre,post,delta,low,high,x_unit,delta_unit,row_hz,reason'.split(',')
bad=0;print('state\tinput_delta\tjson_delta\tcsv_value\tcsv_delta\tunit\twidth\tresult')
for state in ('history','measured','varying','not_measured'):
 for delta in (-1.125,0.,2.375):
  evidence=json.loads(json.dumps({'after_silence':0.,'after_loud':delta}))
  truth=evidence['after_loud']-evidence['after_silence']
  d=str(truth) if state=='history' and new else ''
  vals=[state,'history','dB','0' if state=='measured' else '',str(abs(delta)) if state!='not_measured' else '', 'aligned']
  if new: vals += [d]
  vals += [str(min(delta,0)) if state=='varying' else '',str(max(delta,0)) if state=='varying' else '']
  if new: vals+=['dB' if d else '']
  row=next(csv.reader([fmt.format(*vals,lead='id,1,91,1000,-1800')]))
  ok=len(row)==len(header) and (row[11]=='' if state=='history' else True) and ((row[18]!='' and struct.pack('d',float(row[18]))==struct.pack('d',truth) and row[22]=='dB') if state=='history' else row[18]==row[22]=='')
  print(state,delta,truth,row[11],row[18],row[22],len(row),'PASS' if ok else 'FAIL',sep='\t');bad+=not ok
sys.exit(bool(bad))
