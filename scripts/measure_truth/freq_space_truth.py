"""Mathematical truth, NOT product measurements. Tone range and 1/3 octave integrated noise."""
import csv,math,sys
import numpy as np
RATES=[44100,48000,88200,96000,176400,192000]
FREQ=[20*10**(i/10) for i in range(31)]
def main(path):
 with open(path,'w') as f:
  w=csv.writer(f,delimiter='\t',lineterminator='\n');w.writerow(['metric','fixture','rate','block','expected','product','tolerance','status','scope'])
  def row(k,name,r,v,tol,scope):w.writerow([k,name,r,'-',v,'未実行',tol,'UNVERIFIED',scope])
  for r in RATES:
   for freq in FREQ:
    name=f'{freq:.6f}Hz -20dBFS';row('frequency peak',name,r,freq,'1/48oct','analytic sinusoid, FULL finite aperture lower bands approximate');row('amplitude peak',name,r,-20,.1,'analytic amplitude, peak estimator distinct from mean per band')
    row('false separated peak',name,r,'<-60','dBFS','single tone has no second component; finite Hann main lobe excluded, actual UI/test needed')
   for i in range(29):
    fc=25*2**(i/3);lo=fc/2**(1/6);hi=fc*2**(1/6)
    if hi>=r/2:continue
    row('white octave relative power',f'{fc:.4f}Hz',r,10*math.log10((hi-lo)/(25*(2**(1/6)-2**(-1/6)))),.1,'flat PSD integral; +3.0103dB/oct relative to 25Hz band, not finite random realization')
    row('pink octave relative power',f'{fc:.4f}Hz',r,0,.1,'1/f PSD integral; exact ratio, not finite random realization')
   for name,a,b,phi in [('left',1,0,0),('right',0,1,0),('center',1,1,0),('reverse',1,1,math.pi),('quadrature',1,1,math.pi/2)]+[(f'delay {ms}ms',1,1,2*math.pi*997*ms/1000) for ms in [.1,.2,.3,.4,.5,.6,.7,.8,.9,1.]]:
    corr=math.cos(phi) if a*b else 'missing';balance=20*math.log10(a/b) if a*b else 'left_only' if a else 'right_only'
    row('SPACE correlation',name,r,corr,.01,'analytic normalized cross power (whole cycles)');row('SPACE balance',name,r,balance,.1,'analytic energy ratio / one-side state')
    mid=(a*a+b*b+2*a*b*math.cos(phi))/4;side=(a*a+b*b-2*a*b*math.cos(phi))/4
    row('SPACE M energy fraction',name,r,mid/(mid+side),.01,'independent normalized M/S definition, product width not presumed same');row('SPACE S energy fraction',name,r,side/(mid+side),.01,'independent normalized M/S definition')
if __name__=='__main__':main(sys.argv[1])
