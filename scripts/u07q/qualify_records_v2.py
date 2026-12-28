#!/usr/bin/env python3
"""N1871 offline U07Q native evidence v2 checks. No live qualification issued."""
import csv, hashlib, io, json, math, struct
P,F,M,NA='PASS','FAIL','MISSING','NOT_APPLICABLE'
ROLES=('pre','post','tap_a','tap_b')
HOST=('os_build','architecture','executable','host_version')
FORMAT=('wrapper','rate_hz','frames','channels','precision')
BIND=('plan','preparation','pair','run','clock','epoch')
HDR=('event','tick_ns','render','frames','written',*BIND)
def integer(v):
    if isinstance(v,bool): raise ValueError('bool')
    if isinstance(v,int): return v
    if isinstance(v,str) and v.isdecimal(): return int(v)
    raise ValueError('not integer')
def sha(b): return hashlib.sha256(b).hexdigest()
def valid_span(x,b):
    if not b or not b.endswith(b'\n'): raise ValueError('truncated CSV')
    reader=csv.reader(io.StringIO(b.decode('utf8'),newline=''))
    if tuple(next(reader,()))!=HDR:raise ValueError('header')
    result=[]; binding=[integer(x['receipt_binding'][k]) for k in BIND]
    if min(binding)<=0 or max(binding)>=2**64:raise ValueError('binding')
    for row in reader:
        if len(row)!=len(HDR):raise ValueError('row width')
        a=[integer(v) for v in row]
        e,t,p,n,w,*rb=a
        if rb!=binding or e not in (1,2,4,6) or t<=0 or p<0 or n<=0 or n>4096 or p+n>2**63-1 or ((not 1<=w<=n) if e==1 else w!=0):raise ValueError('receipt')
        result.append(a)
    if not result:raise ValueError('empty')
    pre=[a for a in result if a[0]==1]; post=[a for a in result if a[0]==6]
    press,release=integer(x['pressed_ns']),integer(x['released_ns'])
    pp=bool(pre and press>0 and release>press and all(press<a[1]<release for a in pre)
         and all(b[2]==a[2]+a[4] and b[1]>a[1] for a,b in zip(pre,pre[1:])))
    if not pp:return False,False,False
    start,end=pre[0][2],pre[-1][2]+pre[-1][4]
    post_end=post[0][2] if post else 0
    anchor=bool(post and post[0][2]<start)
    last=0
    if anchor:
        for a in post:
            if a[2]!=post_end or a[1]<=last:break
            post_end+=a[3];last=a[1]
    pc=anchor and post_end>=end
    bind=pc and x.get('post_clear_capture_coverage')=='covered' and integer(x['post_clear_capture_missing_frames'])==0 and integer(x['pre_first_frame'])==start and integer(x['pre_end_frame'])==end and integer(x['post_end_frame'])==post_end
    return pp,pc,bind
def pilot_check(x,pcm):
    """Independent check from exact stored PCM; no judge-scalar-only PASS.
    Ambiguous filtered/multiple arrivals remain MISSING (manual independent test).
    Whole-sample correlation is checked against reported fractional lag within 1 sample.
    Reference digest checks exact A bytes against the planned source digest, not a DSP oracle.
    """
    import numpy as np
    if set(pcm)!={'A.f32','B.f32','M.f32'}:return M
    for k,d in pcm.items():
        if not d or len(d)%4 or sha(d)!=x[k+'_sha256']:return F
    q=x.get('pdc_judge_observation')
    if not isinstance(q,dict):return M
    c,rate,frames,sync,a_first,a_ref,skip,input_frames=(integer(v) for v in (
        q['channels'],q['rate_hz'],q['program_frames'],q['sync_frames'],x['a_first_frame'],
        q['a_reference_frame'],q['m_offset_frames'],q['input_frames']))
    if c not in (1,2) or c!=integer(x['pin']['channels']) or rate!=integer(x['pin']['rate_hz']) or not 8000<=rate<=384000 or frames<4096 or not 1<=sync<=frames:
        return F
    a,b,m=(np.frombuffer(pcm[k],dtype='<f4').reshape(-1,c) for k in ('A.f32','B.f32','M.f32'))
    if not all(np.isfinite(v).all() for v in (a,b,m)):return F
    bstart=integer(x['b_first_frame']);mstart=integer(x['m_first_frame'])
    if a_ref<a_first or a_ref<bstart or skip<0 or input_frames!=len(m)-skip or a_ref+frames>a_first+len(a):return F
    if mstart+skip!=a_ref:return F
    cut=a[a_ref-a_first:a_ref-a_first+frames,:]
    if c==2 and not np.array_equal(cut[:,0].view('<u4'),cut[:,1].view('<u4')):return F
    digest=hashlib.sha256(struct.pack('<IQQ',rate,sync,frames)+cut[:,0].astype('<f4').tobytes()).hexdigest()
    if digest!=str(q['program_digest']).lower():return F
    # Actual independent B silence over the exact common span, as in the writer.
    first=max(a_first,bstart);end=min(a_first+len(a),bstart+len(b))
    if first>mstart or end<mstart+len(m) or end<=first:return F
    pk=float(np.max(np.abs(b[first-bstart:end-bstart])))
    if pk>=1e-7 or abs(pk-float(q['b_max']))>1e-10:return F
    lags=q['pilot_lag_samples'];peaks=q['pilot_normalized_peak']
    if len(lags)!=c or len(peaks)!=c:return F
    ref=cut[:4096,0].astype(np.float64)
    if not np.any(ref):return F
    rpower=np.sum(ref**2)
    inconclusive=False
    for ch,(lag,peak) in enumerate(zip(lags,peaks)):
        if not math.isfinite(lag) or not math.isfinite(peak) or not 0<=lag<=rate or math.ceil(lag)+frames>input_frames or not 0<=peak<=1.00000001:return F
        # Independently calculate normalized cross-correlation, not production's
        # phase-turn or multi-arrival algorithm. No conclusive answer when weak.
        inp=m[skip:skip+min(input_frames,rate+len(ref)),ch].astype(np.float64)
        if len(inp)<rate+len(ref):return F
        nfft=1<<(len(inp)+len(ref)-2).bit_length()
        dot=np.fft.irfft(np.fft.rfft(inp,nfft)*np.fft.rfft(ref[::-1],nfft),nfft)[len(ref)-1:len(inp)]
        energy=np.concatenate(([0.],np.cumsum(inp**2)))
        den=np.sqrt(np.maximum(0.,energy[len(ref):]-energy[:-len(ref)])*rpower)
        score=np.abs(np.divide(dot,den,out=np.zeros_like(dot),where=den>rpower*1e-12))
        best=int(np.argmax(score));top=float(score[best])
        second=float(max(np.max(score[:max(0,best-2)],initial=0),np.max(score[best+3:],initial=0)))
        if top<.95 or second>=.95*top:inconclusive=True;continue
        if abs(best-lag)>1.0:return F
    return M if inconclusive else P

def relative_check(x,head):
    z={k:NA for k in CONDITIONS}
    z['current']=P if x.get('commit')==head and x.get('source')=='clean source' else F
    z['relative']=M
    try:
        o=x['relative_observation']
        if not o['retired'] or not o['observed']:return z
        if o['queue_overflow'] is not False:z['relative']=F;return z
        a,b=x['pre'],x['post']
        if any(a[k]!=b[k] for k in (*HOST,*FORMAT,'clock_source','buffer_frames')):z['relative']=F;return z
        rate=integer(b['rate_hz']);frames=integer(b['frames'])
        opened,closed,pa,pb,worker=(integer(o[k]) for k in ('opened','closed','pre_elapsed_ns','post_elapsed_ns','worker_tag'))
        exact=all(integer(x[k])>0 for k in ('process','run','take','plan','pair_generation','clock_id','preparation'))
        exact=exact and integer(x['pre_process'])==integer(x['post_process'])==integer(x['process'])
        integer(o['stopped_position'])
        exact=exact and all(integer(h[k])>0 for h in (a,b) for k in ('prepare','clock_epoch'))
        valid=(exact and integer(b['wrapper'])==2 and integer(b['clock_source'])==4 and 8000<=rate<=384000 and 1<=frames<=4096
            and integer(b['channels']) in (1,2) and integer(b['precision']) in (32,64)
            and closed==opened and closed>=(rate+1)//2 and pa>=500000000 and pb>=500000000
            and worker&3==1 and (worker>>2)<closed
            and all(o[k] is True for k in ('retired','observed','continuous','eligible','same_worker','same_processing')))
        z['relative']=P if valid else F
    except KeyError:pass
    except (TypeError,ValueError,OverflowError):z['relative']=F
    return z

def evaluate_new(x,b,head,base,pcm=None):
    if x.get('qualification_trace_version')==2 and x.get('route')=='stopped_pair_relative':return relative_check(x,head)
    if x.get('qualification_trace_version')!=2:
        return {**base(x,b,head),'relative':M}
    # Feed the legacy structural reader only its own historical columns.
    # New strict parser below is authoritative for the 3 receipt checks.
    z=base(x,None,head);z['relative']=M
    if x.get('source')!='clean source':z['current']=F
    pin=x.get('pin',{})
    try:
        allrows=[pin,*[x[r] for r in ROLES]]
        if any(not isinstance(r[k],str) or not r[k].strip() for r in allrows for k in HOST):z['host']=F
        if any(type(r[k]) is not int for r in allrows for k in FORMAT):z['format']=F
        if type(pin['buffer_frames']) is not int:z['buffer']=F
        if any(not isinstance(x[r+'_id'],str) or not x[r+'_id'].strip() or integer(x[r+'_prepare'])<=0 for r in ROLES):z['roles']=F
    except KeyError:pass
    except (ValueError,TypeError):z['roles']=F
    win= str(pin.get('os_build','')).startswith('Windows') and pin.get('wrapper')==2
    try:
        observations=x['passive_observations']
        good_pos=[]; good_cad=[]
        for r in ROLES:
            a=observations[r]; rate=integer(x[r]['rate_hz']); frames=integer(x[r]['frames'])
            t,checked,native,elapsed,samples,count=(integer(a[k]) for k in ('callback_ns','checked_ns','native_render','cadence_elapsed_ns','cadence_samples','cadence_callbacks'))
            valid=t>0 and 0<=checked-t<=500_000_000 and a['native'] is True and a['stopped'] is True and a['position_reported'] is True and a['idle'] is True and 0<=native<=2**63-1-frames
            expected=samples*1_000_000_000//rate
            continuous=count>=8 and samples==(count-1)*frames and elapsed>0 and isinstance(a['cadence_prefetch'],bool)
            if win:continuous=continuous and frames==integer(pin['buffer_frames']) and expected*85//100<=elapsed<=expected*115//100
            good_cad.append(valid and continuous);good_pos.append(valid)
        z['cadence']=P if all(good_cad) else F
        z['native']=P if all(good_pos) and integer(x['paired_clock_closed'])>0 and x['paired_clock_fault'] is False and x.get('clock')=={1:'AU render',2:'VST3 continuous',3:'AAX DAE'}.get(integer(pin['wrapper'])) else F
        z['positive']=P if z['roles']==P and all(0<=integer(observations[r]['checked_ns'])-integer(x[r+'_positive_ns'])<=600_000_000_000 and integer(x[r+'_positive_ns'])>0 for r in ('tap_a','tap_b')) else F
    except KeyError:pass
    except (ValueError,TypeError,ZeroDivisionError,OverflowError):z['native']=z['cadence']=F
    if b is not None and x.get('callbacks.csv_sha256'):
        z['csv_sha']=P if sha(b)==x['callbacks.csv_sha256'] else F
        try:
            pre,post,bound=valid_span(x,b)
            z['pre_span']=P if pre else F
            z['post_span']=P if post else F
            z['bind']=P if bound and z['csv_sha']==P and x['independent_taps'] is True and all(integer(x[k+'_quiet_frames'])*2>=integer(pin['rate_hz']) for k in ('a','b')) else F
        except KeyError:z['bind']=M
        except (ValueError,TypeError,UnicodeError,OverflowError):z['pre_span']=z['post_span']=z['bind']=F
    if pcm is not None:
        try:z['pilot']=pilot_check(x,pcm)
        except (KeyError,ImportError):z['pilot']=M
        except (ValueError,TypeError,OverflowError):z['pilot']=F
    # Relative route must be a separate actual stopped-pair observation.
    # Native trace never implies it. New explicit schema pending supervisor.
    if x.get('clock') in ('AU render','VST3 continuous','AAX DAE') and z['native']==P:z['relative']=NA
    # A record classification is not live qualification, only evidence checks.
    return z

CONDITIONS={
'host':'identical pin and 4 role hosts',
'format':'identical pin/4 role format and supported numeric bounds',
'roles':'4 distinct IDs and positive preparation epochs',
'buffer':'operator-confirmed buffer; Windows VST3 also equals callback frames',
'native':'explicit wrapper-specific native coordinate, not relative',
'positive':'two independent positive controls within 600 seconds at press',
'cadence':'current passive stopped native cadence evidence (not receipt cadence)',
'csv_sha':'callback file SHA matches declaration',
'pre_span':'structural contiguous PRE writes inside press/release',
'post_span':'structural continuous event6 POST clear covers entire PRE range',
'bind':'explicit exact binding and recorded product coverage conclusion',
'normal':'record states ordinary uninterrupted capture',
'pilot':'documented channel-by-channel measured actual pilot lag',
'current':'same fixed product candidate version, no historical promotion'}
def eq_roles(x,keys):
    rows=[x.get('pin')]+[x.get(r) for r in ROLES]
    if not all(isinstance(r,dict) and all(k in r and r[k] is not None for k in keys) for r in rows): return M
    return P if all(tuple(r[k] for k in keys)==tuple(rows[0][k] for k in keys) for r in rows) else F
def asint(v):
    try:return int(v)
    except (TypeError,ValueError):return None
def evaluate_legacy(x,b,head):
    z={k:M for k in CONDITIONS}
    pin=x.get('pin') or {}
    z['host']=eq_roles(x,HOST); z['format']=eq_roles(x,FORMAT)
    if z['format']==P:
        w,s,n,c,p=[asint(pin.get(k)) for k in FORMAT]
        if not (w in (1,2,3) and s is not None and 8000<=s<=384000 and n is not None and 1<=n<=4096 and c in (1,2) and p in (32,64)): z['format']=F
    ids=[x.get(r+'_id') for r in ROLES]; epo=[asint(x.get(r+'_prepare')) for r in ROLES]
    if all(ids) and all(v is not None for v in epo): z['roles']=P if len(set(ids))==4 and min(epo)>0 else F
    n=asint(pin.get('buffer_frames')); f=asint(pin.get('frames'))
    if n is not None and x.get('buffer_source'):
        z['buffer']=P if x['buffer_source']=='operator-confirmed DAW setting' and 1<=n<=4096 else F
        if str(pin.get('os_build','')).startswith('Windows') and pin.get('wrapper')==2:
            if f is None:z['buffer']=M
            elif f!=n:z['buffer']=F
    clock=x.get('clock'); expected={1:'AU render',2:'VST3 continuous',3:'AAX engine'}.get(pin.get('wrapper'))
    if clock is not None: z['native']=P if clock==expected else F
    press,release=asint(x.get('pressed_ns')),asint(x.get('released_ns'))
    pa,pb=asint(x.get('tap_a_positive_ns')),asint(x.get('tap_b_positive_ns'))
    if press and pa and pb: z['positive']=P if 0<=press-pa<=600_000_000_000 and 0<=press-pb<=600_000_000_000 and z['roles']==P else F
    if b is not None and x.get('callbacks.csv_sha256'):z['csv_sha']=P if hashlib.sha256(b).hexdigest()==x['callbacks.csv_sha256'] else F
    if b is not None and press and release:
        try:
            rdr=csv.DictReader(io.StringIO(b.decode()))
            coord='render' if 'render' in rdr.fieldnames else 'relative_frame'
            if rdr.fieldnames!=['event','tick_ns',coord,'frames','written']:raise ValueError('header')
            a=[tuple(int(r[k]) for k in rdr.fieldnames) for r in rdr]
            if any(e not in (1,2,4,6) or t<=0 or p<0 or not 1<=n<=4096 or (not 1<=w<=n if e==1 else w!=0) for e,t,p,n,w in a):raise ValueError('bounds')
            pre=[(t,p,w) for e,t,p,n,w in a if e==1]
            if pre:
                z['pre_span']=P if all(press<t<release for t,p,w in pre) and all(q==p+w for (_,p,w),(_,q,_) in zip(pre,pre[1:])) else F
                start,end=pre[0][1],pre[-1][1]+pre[-1][2]
                post=[(p,n) for e,t,p,n,w in a if e==6]
                if post:
                    anchor=post[0][0]; endpost=anchor
                    for p,n in post:
                        if p!=endpost:break
                        endpost+=n
                    z['post_span']=P if anchor<start and endpost>=end else F
        except (ValueError,TypeError,UnicodeError,KeyError):z['pre_span']=z['post_span']=F
    cov=x.get('post_clear_capture_coverage')
    if cov is not None and cov!='covered':z['bind']=F
    if isinstance(x.get('interrupted'),bool) and 'status' in x:
        z['normal']=P if not x['interrupted'] and x['status'] in ('take captured','series captured, review required') else F
    if x.get('commit'):z['current']=P if x['commit']==head else F
    return z

def strict_json(raw):
    def pairs(items):
        x={}
        for k,v in items:
            if k in x:raise ValueError("duplicate key")
            x[k]=v
        return x
    def constant(s):raise ValueError("nonfinite JSON")
    return json.loads(raw,object_pairs_hook=pairs,parse_constant=constant)

def collect_record(path,head,expected_sha=None):
    try:raw=path.read_bytes()
    except OSError:return [str(path),"","","","","","NOT_COMPLETE","Unreadable record",*([M]*15)]
    try:
        x=strict_json(raw)
        if not isinstance(x,dict):raise ValueError("object")
        cb=path.parent/'callbacks.csv'
        b=cb.read_bytes() if cb.is_file() else None
        pcm={k:(path.parent/k).read_bytes() for k in ('A.f32','B.f32','M.f32') if (path.parent/k).is_file()}
        z=evaluate_new(x,b,head,evaluate_legacy,pcm or None)
        modern=x.get('qualification_trace_version')==2
        overall="HISTORICAL" if not modern else "NOT_COMPLETE"
        receipt=expected_sha is not None and sha(raw)==expected_sha
        reason="" if not modern or receipt else "Missing or mismatched independent receipt digest"
        if modern and receipt and all(v in (P,NA) for v in z.values()):
            overall="RELATIVE_EVIDENCE_ONLY" if x.get('route')=='stopped_pair_relative' else "NATIVE_EVIDENCE_ONLY"
        return [str(path),sha(raw),x.get('commit'),(x.get('pin') or {}).get('executable'),x.get('status'),x.get('kind'),overall,reason,*z.values()]
    except (ValueError,TypeError,KeyError,UnicodeError,AttributeError,OverflowError,OSError):
        return [str(path),sha(raw),"","","","","NOT_COMPLETE","Malformed or unreadable record",*([F]*15)]

def main():
    import argparse, pathlib
    parser=argparse.ArgumentParser(description="Read-only U07Q evidence; never grants DAW qualification")
    parser.add_argument('--head',required=True)
    parser.add_argument('--output',type=pathlib.Path,required=True)
    parser.add_argument('--manifest',type=pathlib.Path,help='Independent original receipt JSON map: folder/evidence.json -> sha256')
    parser.add_argument('root',type=pathlib.Path,nargs='+')
    args=parser.parse_args()
    seen=set()
    manifest=strict_json(args.manifest.read_bytes()) if args.manifest else {}
    if not isinstance(manifest,dict):raise ValueError('manifest must be object')
    with args.output.open('w',newline='') as output:
        writer=csv.writer(output,delimiter='\t')
        writer.writerow(['record','sha256','commit','host','status','kind','classification','error',*CONDITIONS,'relative'])
        for root in args.root:
            for path in sorted(root.rglob('evidence.json')):
                if path in seen:continue
                seen.add(path);writer.writerow(collect_record(path,args.head,manifest.get(str(path.relative_to(root)))))
    print("records",len(seen),"NATIVE/RELATIVE_EVIDENCE_ONLY never grants live qualification")

if __name__=='__main__':main()
