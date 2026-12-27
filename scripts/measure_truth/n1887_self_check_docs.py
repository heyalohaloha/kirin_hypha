"""Fails if either published language's expected numbers differ from generated WAV oracle."""
from pathlib import Path
import csv,io,sys,subprocess,tempfile,hashlib
R=Path(sys.argv[1]).resolve()
with tempfile.TemporaryDirectory(prefix='n1887-self-check-') as temp:
    a=Path(temp)/'a';b=Path(temp)/'b'
    generator=R/'scripts/make_check_signals.mjs'
    assert generator.is_file(), 'self-check generator absent'
    for out in [a,b]:subprocess.run(['node',str(generator),str(out)],check=True,capture_output=True)
    assert (a/'manifest.json').read_bytes()==(b/'manifest.json').read_bytes()
    for p in sorted(a.glob('*.wav')):
        assert hashlib.sha256(p.read_bytes()).digest()==hashlib.sha256((b/p.name).read_bytes()).digest(),p.name
    oracle=Path(__file__).with_name('n1887_self_check.py')
    rows=list(csv.DictReader(io.StringIO(subprocess.check_output([sys.executable,str(oracle),str(a)],text=True)),delimiter='\t'))
    assert len(rows)==8
    fields=['I_LUFS','M_LUFS_end','S_LUFS_end','sample_dBFS','TP32x_dBTP','crest_all_samples_dB','corr','H2_dBc']
    for suffix in ['','.ja']:
        doc=(R/f'docs/manual/check_the_numbers{suffix}.md').read_text()
        table={l.split('|')[1].strip():[v.strip() for v in l.split('|')[2:-1]] for l in doc.splitlines() if l.startswith('| 0') and '.wav |' in l}
        assert set(table)=={r['file'] for r in rows}
        for r in rows:
            for actual,field in zip(table[r['file']],fields,strict=True):
                expected=r[field]
                assert (actual=='—' if expected=='—' else abs(float(actual)-float(expected))<=.0050001),(suffix,r['file'],field,actual,expected)
        print('PASS',suffix or 'EN',len(rows),'files × 8 values, deterministic SHA; missing facts distinct')
