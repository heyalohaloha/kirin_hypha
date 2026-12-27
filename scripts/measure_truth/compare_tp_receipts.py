"""Join actual same-runner baseline and 4x receipts; preserve outside rows."""
import sys
from pathlib import Path
def load(path):
    rows={}
    for raw in Path(path).read_text().splitlines():
        if not raw.startswith("TPROW\t"): continue
        _,rate,label,block,want,db,minus,status,l,r,cut=raw.split("\t")
        k=rate,label,block
        assert k not in rows
        rows[k]=(float(db),status,l,r,cut)
    return rows
def compare(old,new):
    assert old.keys()==new.keys() and old
    fail=0
    print("rate\tfixture\tblock\tbaseline\tcandidate\tcomparison\ttruth_status")
    for key in sorted(old):
        a,b=old[key],new[key]
        if int(key[0]) < 96000: ok=a[2:]==b[2:]
        else: ok=b[0]+1e-9>=a[0]
        status="PASS" if ok and b[1]!="OUT" else "OUT"
        print(*key,a[0],b[0],status,b[1],sep="\t")
        fail+=status=="OUT"
    return fail
if __name__=="__main__":
    sys.exit(bool(compare(load(sys.argv[1]),load(sys.argv[2]))))
