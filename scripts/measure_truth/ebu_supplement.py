"""Explicit table cases, not a claim of certification. Run after matrix."""
from pathlib import Path
import argparse,csv,json,subprocess,hashlib
from make_fixture import generate
def run(out,exe):
    out.mkdir(parents=True,exist_ok=True)
    with (out/'TRUTH-EBU.tsv').open('w',newline='') as f:
        w=csv.writer(f,delimiter='\t',lineterminator='\n')
        w.writerow(['metric','fixture','rate','block','expected','product','tolerance','status','scope'])
        for name in ['ebu1','ebu2','ebu3','ebu4','ebu5','ebu9','ebu12']+['standard_tp'+str(i) for i in range(15,20)]:
            d=generate(name,48000,480,out,name.startswith('standard_tp'))
            base=out/(name+'-48000-480')
            e=d['expected']
            standard = {'ebu1':-23,'ebu2':-33,'ebu3':-23,'ebu4':-23,'ebu5':-23}
            if name in standard:
                k='lufs_i';want=standard[name];actual=e[k];passed=abs(want-actual)<=.1
                w.writerow([k,name,48000,480,want,actual,'±0.1','ORACLE_PASS' if passed else 'ORACLE_FAIL','Table 1 independent oracle self-calibration (not product)'])
            if name in ('ebu9','ebu12'):
                k='lufs_s' if name=='ebu9' else 'lufs_m';actual=e[k]
                w.writerow([k,name,48000,480,-23,actual,'±0.1','ORACLE_PASS' if abs(-23-actual)<=.1 else 'ORACLE_FAIL','Table 1 independent final-window check; continuous extrema not verified'])
            if name.startswith('standard_tp'):
                want=3 if name.endswith('19') else -6;actual=e['true_peak_db']
                w.writerow(['true_peak_db',name,48000,480,want,actual,'-0.4:+0.2','ORACLE_PASS' if -.4<=actual-want<=.2 else 'ORACLE_FAIL','Table 1 independent TP 15–19 self-calibration'])
            result=subprocess.run([str(exe),str(base)],text=True,capture_output=True)
            for l in result.stdout.splitlines():w.writerow(l.split('\t'))
            if result.returncode not in (0,1):w.writerow(['cpp error',name,48000,480,'','','','UNVERIFIED',result.stderr])
            Path(str(base)+'.f32').unlink()
            f.flush()
            print(name,result.returncode,flush=True)
if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('out',type=Path);p.add_argument('exe',type=Path);a=p.parse_args();run(a.out,a.exe)
