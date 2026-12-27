"""Reclassify the preserved 97,680 finite-transfer rows with independent
unit-B witness. Source support is exactly the same per rate in the prior
edgeformula generator; no transfer data is regenerated or overwritten."""
import numpy as np,csv,sys,math
path=sys.argv[1];rows=list(csv.DictReader(open(path),delimiter='\t'));N=131072;values={}
for fs in [44100,48000,88200,96000,176400,192000]:
 t=np.arange(N)/fs;last=N-1;k=np.log(.45*fs/10)*fs/last;fade=min(.01*fs,last/2);i=np.arange(N);edge=np.minimum(i,last-i);window=(1-np.cos(np.pi*np.clip(edge/fade,0,1)))/2
 raw=np.sin(2*np.pi*10*np.expm1(k*i/fs)/k)*window;x=(raw*(10**(-18/20)/max(abs(raw)))).astype(np.float32);X=np.fft.rfft(x)/N;freq=np.arange(len(X))*fs/N;support=(freq>=10)&(freq<.45*fs)&(abs(X)>1e-15)
 hz_list=sorted({float(r['hz']) for r in rows if int(r['rate'])==fs})
 for f in hz_list:
  center=1000*2**(round(2*np.log2(f/1000))/2);center=f if 2*center>.45*fs else center;lo=max(center/2,10);hi=min(2*center,.45*fs);B=np.zeros_like(freq)
  aa=(freq>lo)&(freq<=center);bb=(freq>center)&(freq<hi)
  B[aa]=np.cos(np.pi/2*np.log(center/freq[aa])/np.log(center/lo))**2;B[bb]=np.cos(np.pi/2*np.log(freq[bb]/center)/np.log(hi/center))**2;B*=support
  room=N-(N-1)*np.log(f/10)/np.log(.045*fs)-3*fs/f-3*np.sqrt(N*fs/(f*np.log(.045*fs)))
  u=np.sqrt(2*np.sum(B**2)/N);j=int(min(room,int(.7*N)-1))
  if room<=0 or not u>0:values[fs,f]=math.nan;continue
  b=np.fft.irfft(B,n=N);values[fs,f]=np.linalg.norm(b[j:int(.7*N)])/u
w=csv.DictWriter(sys.stdout,fieldnames=list(rows[0])+['r1','new_threshold','r1_unavailable','new_flag'],delimiter='\t');w.writeheader()
for r in rows:
 v=values[int(r['rate']),float(r['hz'])];rr=float(r['edge_r']);threshold=max(.003,1.2*v);unavailable=not math.isfinite(v) or v>.004;flag=unavailable or not math.isfinite(rr) or rr>threshold
 w.writerow(dict(r,r1=v,new_threshold=threshold,r1_unavailable=int(unavailable),new_flag=int(flag)))
