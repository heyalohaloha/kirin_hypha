"""TEST ONLY: old/new cap and sole-free identity model, not native commit."""
import json
for ordinal in range(33,41):
    pre=list(range(1,41)); claims=[x for x in pre if x!=ordinal]
    old_caps=(32,64)
    new_caps=(512,)
    available=[p for p in pre if p not in claims]
    old_admit=len(pre)<32 and len(claims)<32 and len(available)==1
    complete=len(pre)<512 and len(claims)<512
    new_admit=complete and available==[ordinal]
    assert not old_admit and new_admit
    print(json.dumps(dict(ordinal=ordinal,pre=40,claims=39,old_admit=old_admit,new_admit=new_admit,sole=available[0],old_cap_calls=len(old_caps)*2,new_cap_calls=len(new_caps)*2)))
for n in (512,600):
    assert not (min(n,512)<512)
