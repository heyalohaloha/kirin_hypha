"""Generate one synthetic fixture at a time. Keep only a small explicit set
of raw files; the JSON receipts plus deterministic recipes reproduce the rest.
Run the fixed C++ test component and retain all failures / pending Rust rows.
"""
import argparse,csv,hashlib,json,subprocess
from pathlib import Path
from make_fixture import generate
from truth import RATES,BLOCKS,TOL

CASES=['tone_-3','tone_-18','tone_-23','tone_-33','tone_-60','997','dual',
       'tp0','tp45','tp67.5','left','anti','center','noise','noise035','silence','impulse',
       'quiet_right','step','music']
LONG=['lra10','lra5','lra20','lra15']
def run(out,exe,rates,long_cases,retain_all=False):
    out.mkdir(parents=True,exist_ok=True)
    table=out/'TRUTH-METERS.tsv'
    with table.open('w',newline='') as tab,(out/'fixtures.tsv').open('w',newline='') as mat:
        w=csv.writer(tab,delimiter='\t',lineterminator='\n')
        w.writerow(['metric','fixture','rate','block','expected','product','tolerance','status','scope'])
        manifest=csv.writer(mat,delimiter='\t',lineterminator='\n')
        manifest.writerow(['fixture','rate','block','frames','sha256_pcm','sha256_json','retained_raw'])
        todo=[(name,r) for r in rates for name in CASES]
        if long_cases:todo += [(name,48000) for name in LONG]
        for i,(name,rate) in enumerate(todo):
            block=BLOCKS[i%len(BLOCKS)]
            base=out/f'{name}-{rate}-{block}'
            d=generate(name,rate,block,out,not name.startswith('lra'))
            product=subprocess.run([str(exe),str(base)],text=True,capture_output=True)
            for line in product.stdout.splitlines():w.writerow(line.split('\t'))
            if product.returncode not in (0,1) or product.stderr:
                w.writerow(['cpp_fixture_error',name,rate,block,'','','','UNVERIFIED',product.stderr.strip()])
            # This is an execution list, not a completed product measurement.
            for b in BLOCKS:
                for metric,k in [('lufs_m','lufs_m'),('lufs_s','lufs_s'),('lufs_i','lufs_i'),('lra','lra'),
                                 ('crest','crest_400ms'),('true_peak_session','true_peak_db'),
                                 ('sample_peak_hold','sample_peak_hold_db'),('sample_peak_latest','sample_peak_100ms_db'),
                                 ('correlation','correlation_3s'),('vu_left','vu_left_dbfs'),('vu_right','vu_right_dbfs'),
                                 ('plr','plr_db'),('rms','rms_400ms_db')]:
                    w.writerow([metric,name,rate,b,d['expected'].get(k),'',TOL.get(k,TOL.get(metric,'')),
                                'UNVERIFIED','Rust / actual meter or missing product endpoint'])
            retained= retain_all or (rate==48000 and name in ('tone_-23','tp45','silence','anti','left'))
            manifest.writerow([name,rate,block,d['frames'],d['sha256'],
                               hashlib.sha256(Path(str(base)+'.json').read_bytes()).hexdigest(),retained])
            if not retained:Path(str(base)+'.f32').unlink()
            tab.flush();mat.flush()
            print(f"{i+1}/{len(todo)} {name} {rate} cpp_rc={product.returncode}",flush=True)
        for rate in rates:
            for block in BLOCKS:
                p=subprocess.run([str(exe),'--needle',str(rate),str(block)],text=True,capture_output=True)
                for l in p.stdout.splitlines():w.writerow(l.split('\t'))
                if p.returncode not in (0,1):w.writerow(['needle_error','unit_step',rate,block,'','','','UNVERIFIED',p.stderr])
if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('out',type=Path);p.add_argument('exe',type=Path)
    p.add_argument('--rate',type=int,action='append',choices=RATES);p.add_argument('--long',action='store_true');p.add_argument('--retain-all',action='store_true')
    a=p.parse_args();run(a.out,a.exe,a.rate or RATES,a.long,a.retain_all)
