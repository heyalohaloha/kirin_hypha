"""Independent finite witness for actual StereoMeter and MONO output.
Retain prior analytic covariance truth, calculate 3-second time-domain power
and 100ms exact Hann/band bins by closed-form sums; no product code executed.
"""
import csv,sys,math,ast
import numpy as np
from scipy.signal import butter,sosfreqz
from pathlib import Path
s=ast.parse(Path(sys.argv[1]).read_text());keep={'matrix','energy','db'}
# use original analytic H matrix only, not original table driver
exec(compile(ast.Module(body=[x for x in s.body if isinstance(x,ast.FunctionDef) and x.name in keep],type_ignores=[]),'analytic_H','exec'))
C=dict([('gain_r0',0),('gain_r0.1',.1),('gain_r1',1),('gain_r6',6),('delay0',0),('delay1',1),('delay_half',.5),('delay1ms','ms'),('right_invert',-1),('right_lowcut',100),('width0',0),('width50',.5),('width150',1.5),('right_silent',0),('left_silent',0),('both_silent',0),('delay_3s','long')])
ctx={'same_source':(1,1),'uncorrelated':(1,1j),'opposite_source':(1,-1),'L_input_only':(1,0),'R_input_only':(0,1)}
def rect(n,x):
 # complex geometric sum; x measured in cycles/sample.
 x=np.remainder(x+.5,1)-.5
 return n*np.sinc(n*x)/np.sinc(x)*np.exp(1j*np.pi*x*(n-1))
def hann(n,x):return .5*rect(n,x)-.25*rect(n,x+1/(n-1))-.25*rect(n,x-1/(n-1))
def spectrum(n,N,f,fs,p,k):return .5*(p*hann(n,f/fs-k/N)+p.conjugate()*hann(n,-f/fs-k/N))
def energy3(x,y,n,f,fs):
 q=rect(n,2*f/fs);return (n/2*(x*y.conjugate()).real+.5*(x*y*q).real)
def fixture(fs,name,f,context):
 p=matrix(name,C[name],fs,f)@np.asarray(ctx[context],complex)*.1
 return np.where(abs(p)<1e-14,0j,p)
def finite(fs,name,f,context):
 l,r=fixture(fs,name,f,context);n=3*fs
 a=energy3(l,l,n,f,fs);b=energy3(r,r,n,f,fs);c=energy3(l,r,n,f,fs)
 a=max(0.,a);b=max(0.,b)
 # Exact zero channel is a known source statement, not numeric cancellation residue.
 if abs(l)<1e-14:a=0.
 if abs(r)<1e-14:b=0.
 bal=10*math.log10(a/b) if a and b else None
 corr=max(-1.,min(1.,c/math.sqrt(a*b)))if a and b else None
 state='numeric'if a and b else 'left_only'if a else 'right_only'if b else 'unavailable'
 # Product MONO outputs clamped band ratio only, not unclamped raw ratio.
 n=fs//10;N=1<<(n-1).bit_length();df=fs/N
 edges=10*(22000/10)**(np.arange(33)/32);i=int(np.searchsorted(edges,f,side='right')-1);i=max(0,min(31,i))
 first=max(1,math.ceil(edges[i]/df));last=min(N//2-1,math.floor(edges[i+1]/df))
 k=np.arange(first,last+1)if last>=first else np.array([max(1,min(N//2-1,math.floor(.5+math.sqrt(edges[i]*edges[i+1])/df)))])
 m=(l+r)/2;s=(l-r)/2;pm=float(np.sum(abs(spectrum(n,N,f,fs,m,k))**2));ps=float(np.sum(abs(spectrum(n,N,f,fs,s,k))**2));power=(pm+ps)*(4/(n-1))**2
 mono=10*math.log10(max(1e-6,pm/(pm+ps)))if power>1e-12 else None
 return bal,corr,mono,state,i,power
w=csv.writer(sys.stdout,delimiter='\t',lineterminator='\n');w.writerow('rate case hz context metric prior_truth prior_state finite_expected finite_state band band_power scope'.split())
cache={}
for r in csv.DictReader(open(sys.argv[2]),delimiter='\t'):
 ctx0=r['context'];metric=r['metric']
 if ctx0 not in ctx and ctx0!='delay' and r['state']!='out_of_range':continue
 if ctx0 in ctx:
  if metric=='mono_sum_raw':status='not_product_output';v=None;band='';power='';scope='MonoSumAnalyzer publishes clamped only (mono_sum.rs:178)'
  else:
   key=(int(r['rate']),r['case'],float(r['hz']),ctx0)
   if key not in cache:cache[key]=finite(*key)
   bal,corr,m,state,band,power=cache[key]
   v={'balance_L_over_R':bal,'corr':corr,'mono_sum_display':m}[metric]
   status=state if metric=='balance_L_over_R' else 'numeric'if v is not None else 'unavailable'
   scope='StereoMeter 3s scalar, single-tone synthetic' if metric!='mono_sum_display' else 'MonoSumAnalyzer 100ms clamped, selected band; <30Hz approximate'
   if ctx0=='uncorrelated':scope+='; finite coherent quadrature realization differs from prior incoherent complex covariance; no equivalence claim'
 elif ctx0=='delay':
  status='diagnostic_only' if metric!='R_relative_to_L_phase_wrapped' else 'derived_transfer'
  v=None;band='';power='';scope='No separate unwrapped relative phase or sample-delay metric found; wrapped can be derived from two diagonal phases, not new saved field'
 else:
  status='out_of_range';v=None;band='';power='';scope='fixed stereo response >0.45fs no field'
 w.writerow([r['rate'],r['case'],r['hz'],ctx0,metric,r['value'],r['state'],v,status,band,power,scope])
