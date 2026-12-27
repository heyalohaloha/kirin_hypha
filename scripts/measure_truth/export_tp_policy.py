"""Export *implementation* coefficients for OS cross-check, separate from independent truth.
Source vendor/ebur128/src/interp.rs:89–109; 48 taps/Hann. No product inputs.
"""
import math,struct,json
from pathlib import Path
def f32(x):return struct.unpack('<f',struct.pack('<f',x))[0]
def table():
 values=[]
 for j in range(48):
  m=j-24
  w=.5*(1-math.cos(2*math.pi*j/48))
  v=w if m==0 else w*math.sin(m*math.pi/4)/(m*math.pi/4)
  v=f32(v); values.append({'tap':j,'phase':j%4,'history_index':j//4,'coefficient':v,'f32_le_hex':struct.pack('<f',v).hex()})
 return values
def receipt():
 rates=[8000,16000,44100,48000,88200,96000,176400,192000]
 return {'policy':'Hypha 4x 8–192 kHz, unchanged >192 kHz','source':'vendor/ebur128/src/interp.rs:89–109; true_peak.rs:49–58',
 'upstream':'0052abf06d8844f0972657c71e327d7eeee8967c',
 'coefficient_note':'independent Python transcription of IMPLEMENTATION coefficients; not independent truth; runtime floating point bits require verification',
 'coefficients':table(),'expectations':[{'rate':r,'factor':4,'tone_hz':r/4,'phase_deg':45,'analytic_dbtp':-1,'limit_low':-1.2,'limit_high':-.8,'maximum_grid_underread_20k_db':20*math.log10(math.cos(math.pi*min(20000,r*.45)/(r*4))), 'product':'未実行'} for r in rates]}
if __name__=='__main__':
 p=Path(__file__).with_name('true_peak_policy.json')
 p.write_text(json.dumps(receipt(),indent=2,ensure_ascii=False)+'\n')
