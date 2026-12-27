"""Independent f64 analytic sources -> f32. Generate first 4096 for Rust cross-check."""
import csv, math, struct, sys
from pathlib import Path
TAU=2*math.pi
def make(rate,recipe,phase,take):
    lp=phase*math.pi/4;hp=.13*phase
    out=[]
    for i in range(rate):
        t=i/rate; l=TAU*60*t+lp;c=TAU*7000*t+hp
        if recipe=='clip_then_lowcut':
            v=max(-.18,min(.18,.25*math.sin(l)+.0625*math.sin(c)))
        elif recipe.startswith('hum'):
            hz=int(recipe[3:5]);v=.25*math.sin(l)+.0625*(1+.03*math.sin(l))*math.sin(c)+math.sqrt(2)*10**(-70/20)*math.sin(TAU*hz*t+.4*lp)
        elif recipe=='release100ms':
            d=.03*(1+1.2*math.exp(-t/.1));v=.25*math.sin(l)+.0625*(1+d*math.sin(l))*math.sin(c)
        elif recipe.startswith('tape_PM'):
            hz=float(recipe[7:]);j=.0001*math.sin(TAU*hz*t+lp);l+=TAU*60*j;c+=TAU*7000*j
            v=.25*math.sin(l)+.0625*(1+.03*math.sin(l))*math.sin(c)
        elif recipe=='between_take_drift':
            d=.03*10**((take-1)/20);v=.25*math.sin(l)+.0625*(1+d*math.sin(l))*math.sin(c)
        else: raise ValueError(recipe)
        out.append(v)
    if recipe=='clip_then_lowcut':
        k=math.tan(math.pi*30/rate);b=1/(1+k);a=(1-k)/(1+k)
        prev=out[-1];v=0
        for x in out:
            v=b*(x-prev)+a*v;prev=x
        v/=1-a**rate;prev=out[-1]
        for i,x in enumerate(out):
            v=b*(x-prev)+a*v;prev=x;out[i]=v
    return out
if __name__=='__main__':
    directory=Path(sys.argv[1]);directory.mkdir(parents=True,exist_ok=True)
    rate_filter=int(sys.argv[2]);recipe_filter=sys.argv[3];phase_filter=int(sys.argv[4])
    for r in csv.DictReader(open(Path(__file__).with_name('correlated.tsv')),delimiter='\t'):
        rate=int(r['rate']);phase=int(r['phase']);take=int(r['take']);recipe=r['recipe']
        if (rate,recipe,phase)!=(rate_filter,recipe_filter,phase_filter):continue
        pcm=make(rate,recipe,phase,take)
        (directory/f'{rate}-{recipe}-{phase}-{take}.f32').write_bytes(struct.pack('<4096f',*pcm[:4096]))
