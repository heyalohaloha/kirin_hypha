import sys,csv,importlib.util,numpy as np
from pathlib import Path
noise=Path(sys.argv[1]);sys.path.insert(0,str(noise.parent));from common_noise import Noise
# tail.py imports R4-fast.py using argv[1]; supply it explicitly.
tailpath=sys.argv[2];original=sys.argv[4];sys.argv[1]=sys.argv[3]
sp=importlib.util.spec_from_file_location('tail',tailpath);m=importlib.util.module_from_spec(sp);sp.loader.exec_module(m)
w=csv.writer(sys.stdout,delimiter='\t',lineterminator='\n')
r=csv.DictReader(open(original),delimiter='\t');w.writerow(r.fieldnames)
for x in r:
 case=x['case']
 if not case.startswith('white_'):
  w.writerow([x[k] for k in r.fieldnames]);continue
 fs=int(x['rate']);pi=int(x['phase']);lev=int(x['level_shift_dB']);take=int(x['take'])-1;t=np.arange(fs)/fs;a=10**(lev/20);phase=2*np.pi*60*t+pi*np.pi/4;car=2*np.pi*7000*t+.13*pi
 y=a*(.25*np.sin(phase)+.0625*np.sin(car))+np.array(Noise(1928+fs+take+pi*10).samples(fs,10**(float(case.split('_')[1])/20)))
 vals=m.envelope(y.astype(np.float32).astype(float),fs)
 w.writerow([fs,case,pi,lev,take+1,*vals])
