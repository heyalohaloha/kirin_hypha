"""Analytic complex transfer vs product one_axis finite sweep FFT.
Fixed stereo branch 2b24879a4b; generator RESPONSE_FRAMES=131072, 10–.45fs,
10ms fade. Actual PCM float32. No Rust/DAW execution."""
import numpy as np,csv,math
from scipy.signal import sosfilt,butter,sosfreqz
w=csv.writer(__import__('sys').stdout,delimiter='\t')
w.writerow(['group','rate','basis','case','hz','output','source','gain_truth','gain_obs','error_db','phase_error_rad','state','derived_tail_missing','short_window_spread','new_state','gain_window_spread','peak_delay','tail_r','edge_r','old_subset'])
base=[('identity',[[1,0],[0,1]],[0,0]),('swap',[[0,1],[1,0]],[0,0]),('near_swap',[[.001,1],[1,.001]],[0,0]),('mono',[[.5,.5],[.5,.5]],[0,0]),('width0',[[.5,.5],[.5,.5]],[0,0]),('width200',[[1.5,-.5],[-.5,1.5]],[0,0]),('panL',[[1,0],[0,.25]],[0,0]),('one_silent',[[1,0],[0,0]],[0,0]),('invertR',[[1,0],[0,-1]],[0,0]),('cross20',[[1,.1],[.1,1]],[0,0]),('cross100',[[1,1e-5],[1e-5,1]],[0,0]),('delayL',[[1,0],[0,1]],[32,0]),('delayR',[[1,0],[0,1]],[0,4096])]
fresh=[]
for i in range(20):
 if i%4==0:
  a=[.2,.6,1.,1.4,1.8][i//4];fresh.append((f'width-{i}',[[(1+a)/2,(1-a)/2],[(1-a)/2,(1+a)/2]],[0,0]))
 elif i%4==1:
  a=10**(-[40,60,80,110,120][i//4]/20);fresh.append((f'leak-{i}',[[1,a],[a,1]],[0,0]))
 elif i%4==2:fresh.append((f'delay-{i}',[[1,.01],[.03,.8]],[0,[.05,.5,7,128,2048][i//4]]))
 else:fresh.append((f'ms-eq-{i}',[[1,.1],[.1,.7]],[0,0]))
N=131072
M=np.array([[.5,.5],[.5,-.5]])
Mi=np.array([[1.,1.],[1.,-1.]])
for fs in [44100,48000,88200,96000,176400,192000]:
 t=np.arange(N)/fs;last=N-1;k=np.log(.45*fs/10)*fs/last;fade=min(.01*fs,last/2)
 def sweep(delay):
  i=np.arange(N)-delay;edge=np.minimum(i,last-i);window=(1-np.cos(np.pi*np.clip(edge/fade,0,1)))/2
  return np.sin(2*np.pi*10*np.expm1(k*np.maximum(i,0)/fs)/k)*window
 raw=sweep(0);scale=10**(-18/20)/max(abs(raw));x=(raw*scale).astype(np.float32);P=np.fft.rfft(x)/N
 grid=np.array([20*2**(i/3) for i in range(31)]);bins=np.rint(grid*N/fs).astype(int)
 good=(bins>0)&(bins<.45*N)
 for group,cases in [('design',base),('fresh',fresh)]:
  for name,mat,d in cases:
   old_subset=any(d) or name in ('identity','swap','near_swap','mono')
   H=np.array(mat,dtype=float);delay=np.array(d)
   for basis in ['LR','MS']:
    B=Mi if basis=='MS' else np.eye(2);C=M if basis=='MS' else np.eye(2)
    X=np.fft.rfft(x)/N
    for source in range(2):
     v=H@B[:,source]
     y=np.array([v[ch]*sweep(delay[ch])*scale for ch in range(2)])
     if name.startswith('ms-eq'):
      sos=butter(2,1200,fs=fs,output='sos');mid=M@y;mid[0]=sosfilt(sos,mid[0]);y=Mi@mid
     y=y.astype(np.float32).astype(float);Y=np.fft.rfft(C@y,axis=1)/N
     # Five weighted deconvolution apertures, no extrapolated input.
     Hfull=Y/np.where(abs(X)>1e-15,X,1e-15)
     freq=np.arange(len(X))*fs/N;support=(freq>=10)&(freq<.45*fs)&(abs(X)>1e-15);Hfull[:,~support]=0;unit=np.fft.irfft(support.astype(float),n=N)
     # The direct transfer uses finite FFT; ratio valid only inside stated
     # source band. Unmeasured frequencies are not new observations.
     raw=np.fft.irfft(Hfull,n=N,axis=1);peak_delay=np.argmax(abs(raw[:,:int(.45*N)]),axis=1)
     before=int(.42*(N-1)/np.log(.45*fs/10)*np.log(2));after=int(.45*N)
     intervals=[(before,after),(before,int(after*.25)),(before,int(after*.5)),(before,int(after/np.sqrt(2))),(int(before*.5),after),(int(before/np.sqrt(2)),after)]
     delays=[];gains=[]
     for l,r in intervals:
      idx=np.arange(-l,r+1);left=np.minimum(1.,(idx+l)/max(1,l//3));right=np.minimum(1.,(r-idx)/max(1,r//6));wgt=.5-.5*np.cos(np.pi*np.minimum(left,right))
      sig=np.zeros((2,N));weighted=raw[:,idx%N]*wgt
      sig[:,idx%N]=weighted
      u=np.zeros(N);u[idx%N]=unit[idx%N]*wgt;normal=np.fft.rfft(u)[bins];z=np.fft.rfft(sig,axis=1)[:,bins]/np.where(abs(normal)>.5,normal,np.nan)
      delays.append(np.angle(z));gains.append(20*np.log10(np.maximum(abs(z),1e-300)))
     spread=np.max(abs(np.angle(np.exp(1j*(np.array(delays)[1:]-delays[0])))),axis=0)/(2*np.pi*bins[None,:]/N);gainspread=np.max(abs(np.array(gains)[1:]-gains[0]),axis=0)
     fgrid=bins*fs/N;cross=(N-1)*np.log(fgrid/10)/np.log(.045*fs)
     witness=np.full((2,len(bins)),np.nan);edge_witness=witness.copy()
     for center in 1000*2.**np.arange(-5,5.1,.5):
      sel=np.where((fgrid>=center*2**(-.25))&(fgrid<center*2**.25))[0]
      if not len(sel):continue
      B0=np.where((freq>center/2)&(freq<center*2),np.cos(np.pi/2*np.log2(np.maximum(freq,1e-9)/center))**2,0)
      BW=B0*support;hb=np.fft.irfft(Hfull*BW,n=N,axis=1);u=np.sqrt(np.sum(np.fft.irfft(BW,n=N)**2));ufull=np.sqrt(np.sum(np.fft.irfft(B0,n=N)**2));e=np.cumsum((hb[:,:int(.7*N)]**2)[:,::-1],axis=1)[:,::-1]
      for i in sel:
       f=fgrid[i];room=N-cross[i]-3*fs/f-3*np.sqrt(N*fs/(f*np.log(.045*fs)));j=int(max(0,min(room,e.shape[1]-1)));den=np.abs(Hfull[:,bins[i]])
       witness[:,i]=np.sqrt(e[:,j])/np.maximum(u*den,1.e-300);edge_witness[:,i]=np.sqrt(e[:,j])/np.maximum((ufull if center*2>.45*fs else u)*den,1e-300)
     for i,b in enumerate(bins):
      if not good[i]:continue
      hz=b*fs/N;diag=np.diag(np.exp(-2j*np.pi*hz*delay/fs));ideal=diag@H@B[:,source]
      if name.startswith('ms-eq'):
       _,h=sosfreqz(sos,worN=[hz],fs=fs);ideal=Mi@np.diag([h[0],1])@M@ideal
      ideal=C@ideal;obs=Y[:,b]/X[b]
      for out in range(2):
       truth=20*np.log10(max(abs(ideal[out]),1e-300));actual=20*np.log10(max(abs(obs[out]),1e-300));err=actual-truth
       state='FLOOR_EXPECTED' if truth<-100 else 'PASS' if abs(err)<= (.3 if truth<-20 else .02) else 'OUTSIDE'
       phase=np.angle(obs[out]/ideal[out]) if abs(ideal[out])>1e-12 else ''
       sweep_t=(N-1)*np.log(hz/10)/np.log(.45*fs/10)
       tail=bool(sweep_t+peak_delay[out]+fs*(.085+3/hz)>=N)
       sp=float(spread[out,i])
       new='MISSING_TAIL' if tail else 'WINDOW_UNSTABLE' if sp>.5 else state
       w.writerow([group,fs,basis,name,hz,out,source,truth,actual,err,phase,state,tail,sp,new,float(gainspread[out,i]),int(peak_delay[out]),witness[out,i],edge_witness[out,i],old_subset])
