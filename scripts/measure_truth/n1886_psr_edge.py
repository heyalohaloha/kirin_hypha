"""Independent finite-frame peak interval witness (not native)."""
import csv,math,random,struct,sys
rng=random.Random(18860744)
w=csv.writer(sys.stdout,delimiter='\t',lineterminator='\n')
w.writerow(['seed_case','rate','old_edge_overhang_frames','edge_ms','inside_peak','outside_peak','window_true_peak','retained_overlap_peak','PSR_error_dB','effect'])
for i in range(1000):
    sr=(44100,48000,88200,96000,176400,192000)[i%6]
    chunk=rng.randint(1,sr//100);spill=rng.randrange(chunk)
    inside_peak=10**(-rng.uniform(0,70)/20)
    outside_peak=10**(-rng.uniform(0,70)/20) if spill else 0
    rest_peak=10**(-rng.uniform(0,70)/20)
    true=max(inside_peak,rest_peak)
    approx=max(inside_peak,rest_peak,outside_peak)
    diff=20*math.log10(approx/true)
    assert diff>=-1e-12 and spill<sr/100
    w.writerow([i,sr,spill,spill*1000/sr,inside_peak,outside_peak,true,approx,diff,'affected' if diff>1e-12 else 'same'])
# Old 30x100ms and new frame-based max are exactly the same for normal cadence.
for sr in (44100,48000,88200,96000,176400,192000):
 p=[10**(-rng.uniform(0,60)/20) for _ in range(500)]
 s=-20.123
 for i in range(29,len(p)):
    old=20*math.log10(max(p[i-29:i+1]))-s
    end=(i+1)*(sr//10);cutoff=end-3*sr
    new=20*math.log10(max(v for j,v in enumerate(p[:i+1]) if (j+1)*(sr//10)>cutoff))-s
    assert struct.pack('>d',old)==struct.pack('>d',new)
# Original independent truth table: supplied peak and S yield supplied PSR;
# no product replay or native claim.
n=bad=0
for r in csv.DictReader(open(sys.argv[1]),delimiter='\t'):
 if r['truth_psr'] and r['truth_tp_3s'] and r['truth_s']:
    n+=1
    if abs(float(r['truth_tp_3s'])-float(r['truth_s'])-float(r['truth_psr']))>1e-8:bad+=1
print(f'normal 6x471=2826 bit exact; original table measured {n}, arithmetic diff {bad}',file=sys.stderr)
