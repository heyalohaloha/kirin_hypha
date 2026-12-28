"""Read-only local payload inventory. Signature markers are not verification."""
import argparse,csv,hashlib,os,pathlib,plistlib,stat,struct,sys
FIELDS=('path','kind','size','sha256','cpu','signature_marker','version_source')
def header(p):
    cpu_name=lambda x:{0x1000007:'x86_64',0x100000c:'arm64',0x8664:'x86_64',0xaa64:'arm64',0x14c:'x86'}.get(x,hex(x))
    with p.open('rb') as fp:
        def macho(offset):
            fp.seek(offset); b=fp.read(32)
            if b[:4] not in (b'\xcf\xfa\xed\xfe',b'\xce\xfa\xed\xfe'):return ('unknown','unknown')
            cpu=cpu_name(int.from_bytes(b[4:8],'little')); n=int.from_bytes(b[16:20],'little')
            size=int.from_bytes(b[20:24],'little')
            if n>8192 or size>16*1024*1024:return cpu,'unknown'
            fp.seek(offset+(32 if b[0]==207 else 28)); data=fp.read(size); pos=0
            for _ in range(n):
                if pos+8>len(data):return cpu,'unknown'
                cmd,sz=struct.unpack_from('<II',data,pos)
                if sz<8 or pos+sz>len(data):return cpu,'unknown'
                if cmd==0x1d:return cpu,'LC_CODE_SIGNATURE'
                pos+=sz
            return cpu,'no LC_CODE_SIGNATURE'
        b=fp.read(4096)
        if b[:4] in (b'\xca\xfe\xba\xbe',b'\xca\xfe\xba\xbf'):
            count=int.from_bytes(b[4:8],'big'); step=20 if b[3]==190 else 32
            if count>8:return 'Mach-O fat','unknown'
            offsets=[int.from_bytes(b[16+i*step:16+i*step+(4 if step==20 else 8)],'big') for i in range(count)]
            slices=[macho(offset) for offset in offsets]
            return 'Mach-O fat:'+','.join(x[0] for x in slices),','.join(x[1] for x in slices)
        if b[:4] in (b'\xcf\xfa\xed\xfe',b'\xce\xfa\xed\xfe'):
            cpu,sig=macho(0);return 'Mach-O:'+cpu,sig
        if b[:2]==b'MZ' and len(b)>=64:
            pos=int.from_bytes(b[60:64],'little');fp.seek(pos); pe=fp.read(512)
            if pe[:4]==b'PE\0\0':
                option=24; magic=int.from_bytes(pe[option:option+2],'little')
                sec=option+(112 if magic==0x20b else 96)+4*8
                signed=len(pe)>=sec+8 and any(pe[sec:sec+4]) and any(pe[sec+4:sec+8])
                return 'PE:'+cpu_name(int.from_bytes(pe[4:6],'little')),'security directory present' if signed else 'no security directory'
    return '-','CodeResources present' if p.name=='CodeResources' and p.parent.name=='_CodeSignature' else '-'
def digest(p):
    h=hashlib.sha256()
    with p.open('rb') as f:
        for b in iter(lambda:f.read(1048576),b''):h.update(b)
    return h.hexdigest()
def snapshot(root):
    rows=[]
    for base,dirs,files in os.walk(root,followlinks=False):
        for name in sorted(dirs+files):
            p=pathlib.Path(base)/name; rel=p.relative_to(root).as_posix(); s=p.lstat()
            if stat.S_ISLNK(s.st_mode):
                b=os.fsencode(os.readlink(p)); row=('symlink',len(b),hashlib.sha256(b).hexdigest(),'-','-','-')
            elif stat.S_ISDIR(s.st_mode): row=('directory',0,'-','-','-','-')
            elif stat.S_ISREG(s.st_mode):
                cpu,sig=header(p); version='-'
                if p.name=='Info.plist':
                    try:
                        with p.open('rb') as f: obj=plistlib.load(f)
                        version='Info.plist:'+str(obj.get('CFBundleShortVersionString','missing'))
                    except Exception: version='Info.plist:unreadable'
                row=('file',s.st_size,digest(p),cpu,sig,version)
            else: row=('other',0,'-','-','-','-')
            rows.append(dict(zip(FIELDS,(rel,*map(str,row)))))
    return sorted(rows,key=lambda r:r['path'])
def main():
    ap=argparse.ArgumentParser(); ap.add_argument('root',type=pathlib.Path); ap.add_argument('--compare',type=pathlib.Path); ap.add_argument('--scope'); ns=ap.parse_args()
    if not ns.root.is_dir() or ns.root.is_symlink(): ap.error('regular root directory required')
    actual=snapshot(ns.root)
    if ns.compare:
        with ns.compare.open(newline='') as f:
            expected=[{k:r[k] for k in FIELDS} for r in csv.DictReader(f,delimiter='\t') if not ns.scope or r.get('scope')==ns.scope]
        if not expected or len({r['path'] for r in expected})!=len(expected): ap.error('expected table scope is empty or ambiguous')
        a={r['path']:r for r in actual}; e={r['path']:r for r in expected}
        changed=[(p,'extra' if p not in e else 'missing' if p not in a else 'changed') for p in sorted(a.keys()|e.keys()) if a.get(p)!=e.get(p)]
        for p,kind in changed:print(kind,p,sep='\t')
        print(f'expected={len(e)} actual={len(a)} differences={len(changed)}')
        return bool(changed)
    w=csv.DictWriter(sys.stdout,fieldnames=FIELDS,delimiter='\t',lineterminator='\n');w.writeheader();w.writerows(actual)
    return 0
if __name__=='__main__':sys.exit(main())
