"""Same independently defined N1829 envelope sources, not audio receipt."""
import sys,math,struct
from pathlib import Path
C={'tau0.1':(.1,.1,0,0),'tau1':(1,1,0,0),'tau10':(10,10,0,0),'tau100':(100,100,0,0),'tau1000':(1000,1000,0,0),'hold50':(10,100,50,0),'lookahead5':(10,100,0,5),'two_stage':(10,100,0,0),'delay480':(0,0,0,0),'unity':(0,0,0,0)}
d=Path(sys.argv[1]);d.mkdir(parents=True,exist_ok=True);fs=int(sys.argv[2]);case=sys.argv[3];a,r,h,l=C[case]
for role in ['attack','release']:
 x=[]
 for i in range(4096):
  t=i/fs*1000
  v=1. if a==0 else .5+.5*math.exp(-max(0,t+l)/a) if role=='attack' else 1-.5*(.6*math.exp(-max(0,t-h)/5)+.4*math.exp(-max(0,t-h)/100) if case=='two_stage' else math.exp(-max(0,t-h)/r))
  x.append(v)
 (d/(role+'.f32')).write_bytes(struct.pack('<4096f',*x))
