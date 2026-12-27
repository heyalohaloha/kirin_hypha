"""Independent algebraic model of existing documented source loudness/headroom; no product audio."""
import math,csv,sys
def gain(a,ap,s,sp,ch,converted):
  # same documented +3.01 dB for a single channel duplicated on a stereo track
  listening=s+(10*math.log10(2) if ch==1 else 0)
  request=a-listening
  cap=max(-1.,min(ap,-.6) if converted else ap,sp)
  applied=min(request,max(0.,cap-sp))
  return request,applied,request-applied,sp+applied
with open(sys.argv[1]) as source,open(sys.argv[2],'w') as out:
 w=csv.writer(out,delimiter='\t',lineterminator='\n')
 w.writerow(['case','rate','channels','format','A_offset_LU','A_peak','source_LU','decoded_LU','requested_base','requested_codec','applied_base','applied_codec','delta_gain','shortfall_base','shortfall_codec','candidate_TP','ceiling_exceeded'])
 for r in csv.DictReader(source,delimiter='\t'):
  if r['case']!='song' or not r['decoded_LUFS']:continue
  rate=int(r['rate']);ch=int(r['ch']);dr=int(r['decoded_rate']);a=float(r['source_LUFS']);p=float(r['source_TP']);b=float(r['decoded_LUFS']);q=float(r['decoded_TP'])
  for offset in [-6.,0.,6.,12.]:
   for ap in [-1.,-.4]:
    x=gain(a+offset,ap,a,p,ch,rate!=48000);y=gain(a+offset,ap,b,q,ch,dr!=48000)
    cap=max(-1.,min(ap,-.6) if dr!=48000 else ap,q)
    w.writerow(['match',rate,ch,r['format'],offset,ap,a,b,x[0],y[0],x[1],y[1],y[1]-x[1],x[2],y[2],y[3],y[3]>cap+1e-9])
