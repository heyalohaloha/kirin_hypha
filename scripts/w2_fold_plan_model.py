# Fixed source constants and queue counts; arithmetic only, not native plan_seconds.
from math import ceil
fs=48000
b={'Safety':.2,'Sync':4096/fs,'Sweep':131072/fs,'Pink':4,'AttackRelease':6,'Step':1,'Burst':.21,'Harmonics18':65536/fs,'Harmonics6':65536/fs,'NoiseFloor':1,'Thdn':65536/fs,'Smpte':1,'TwinTone':1,'HarmonicSweep':131072/fs,'Alias':8192*16/fs,'Left':131072/fs,'Right':131072/fs,'Mid':131072/fs,'Side':131072/fs,'Loudness':4,'TruePeak':1,'TruePeakPair':1,'Hardware':1,'LowHarmonics':1.1+sum(1+round(fs*ceil(hz*3/20)/hz)/fs for hz in [41,61,101,157]),'LowModulation':4.5,'LowStep':5}
q='AttackRelease Step Harmonics18 HarmonicSweep Smpte Alias Left Right Mid Side Loudness TruePeak'.split();f='AttackRelease Step Burst Harmonics18 Harmonics6 NoiseFloor Thdn Smpte TwinTone HarmonicSweep Alias Left Right Mid Side Loudness TruePeak TruePeakPair LowHarmonics LowModulation LowStep'.split();cost=lambda n,x:n*(x+.52+4096/fs)+ceil(n/3)*2+(n-ceil(n/3))*1.1
for name,others,g,statics,pace in [('QUICK',q,9,range(-4200,1,600),371/391),('FULL',f,145,range(-3600,1,300),1),('FULL calibrated',f+['Hardware'],145,range(-3600,1,300),1)]:
 old=(22+cost(1,b['Safety'])+sum(cost(3,b[k]) for k in ['Sync','Sweep','Pink']+others)+g*cost(3,1)+sum(cost(3,2 if v>=-1500 else 1) for v in statics))*pace;new=old+12*pace;limit=390 if name=='QUICK' else 1815
 print(f'{name}\t{old:.9f}\t{new:.9f}\t{limit}\t{new<=limit}')
 assert new<=limit
for sec in [1800.,1808.989,1815.]:
 m=int(sec/300+.5)*5;print('label',sec,m);assert m==30
