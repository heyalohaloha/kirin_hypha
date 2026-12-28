"""Independent approximate intersample reconstruction; source vs actual SRC output."""
import pathlib,sys,csv,numpy as np
from truth import true_peak
p=pathlib.Path(sys.argv[1]);w=csv.writer(sys.stdout,delimiter='\t',lineterminator='\n')
w.writerow(['case','source_tp_approx','converted_tp_approx','delta','reason'])
for source in sorted(p.glob('*-source.f32')):
 key=source.name.removesuffix('-source.f32');kind=int(key.rsplit('-',1)[-1]);out=p/(key+'-converted.f32')
 a=np.fromfile(source,dtype='<f4')[:,None];b=np.fromfile(out,dtype='<f4')[:,None]
 pa=true_peak(a,16,64);pb=true_peak(b,16,64);delta=pb-pa
 reason=['impulse spectrum/finite zero-padded edges','square harmonics/overshoot and removed above Nyquist','19 kHz short finite tone edge/phase'][kind]
 w.writerow([key,pa,pb,delta,reason if abs(delta)>.1 else 'within 0.1dB'])
