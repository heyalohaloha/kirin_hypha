"""One actual LiveTap audio comparison for every rate × block.
Small retained fixtures only; no audio playback."""
import csv,subprocess
from pathlib import Path
import argparse
from make_fixture import generate
from truth import RATES,BLOCKS
if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('out',type=Path);p.add_argument('exe',type=Path);a=p.parse_args()
    a.out.mkdir(parents=True,exist_ok=True)
    with (a.out/'TRUTH-VU.tsv').open('w',newline='') as f:
        w=csv.writer(f,delimiter='\t',lineterminator='\n')
        w.writerow(['metric','fixture','rate','block','expected','product','tolerance','status','scope'])
        for rate in RATES:
            for name,block in zip(('tone_-18','left','anti','silence','step','music'),BLOCKS):
                generate(name,rate,block,a.out,False)
                base=a.out/f'{name}-{rate}-{block}'
                r=subprocess.run([str(a.exe),str(base)],capture_output=True,text=True)
                for l in r.stdout.splitlines():w.writerow(l.split('\t'))
                if r.returncode not in (0,1):w.writerow(['error',name,rate,block,'','','','UNVERIFIED',r.stderr])
                Path(str(base)+'.f32').unlink();f.flush()
                print(name,rate,block,r.returncode,flush=True)
