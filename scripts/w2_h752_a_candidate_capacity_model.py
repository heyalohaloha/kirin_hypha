"""Synthetic capacity/ownership presentation before/after, no product UI runtime."""
import json
for n in (1,31,32,33,40,100,511,512,600):
    pres=list(range(n));claims=list(reversed(pres))
    before_pres=pres[:32];before_claims=set(claims[:32])
    before_false_free=sum(x not in before_claims for x in before_pres)
    caps=[]
    for cap in (32,64,128,256,512):
        caps.append(cap)
        if n<cap: break
    after_pres=pres[:cap]; after_claims=set(claims[:cap])
    complete=n<cap
    known_owned=sum(x in after_claims for x in after_pres)
    enabled=sum(complete and x not in after_claims for x in after_pres)
    assert enabled==0
    if n<512: assert len(after_pres)==known_owned==n
    else: assert cap==512 and not complete
    if n in (33,40): assert len(before_pres)<n and before_false_free>0
    print(json.dumps(dict(n=n,before_shown=len(before_pres),before_false_free=before_false_free,after_shown=len(after_pres),after_known_owned=known_owned,after_enabled=enabled,after_complete=complete,missing=n-len(after_pres),caps=caps)))
