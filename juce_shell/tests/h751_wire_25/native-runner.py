# Run only against a verified test binary built from the matching Rust checkout
# with native.tests.patch. The host holding the test-build scope supplies it.
from pathlib import Path
import json,os,sys,tempfile,subprocess,itertools
from matrix import LOCALES,time_wire
binary=Path(sys.argv[1]).resolve(strict=True)
names=[line.split(': test',1)[0] for line in subprocess.check_output(
    [binary,'--list'],text=True).splitlines() if 'h751_native_locale_child: test' in line]
assert len(names)==2 and any('meter_delta_history::' in n for n in names) and any('compute_delta_selection_tests::' in n for n in names), names
print('sender\treceiver\tnative pre codec + POST delta\tnative TIME serde and bounded receiver')
with tempfile.TemporaryDirectory(prefix='h751-native-unicode-') as root:
 for n,(a,b) in enumerate(itertools.product(LOCALES,repeat=2),1):
  d=Path(root)/f'TEST ONLY {n:02} 日本語 🧪 path';d.mkdir()
  (d/'time-contract-fixture.json').write_text(json.dumps(time_wire,ensure_ascii=False,allow_nan=False),encoding='utf-8')
  for name in names:
   for phase,loc in [('send',a),('receive',b),('verify',a)]:
    env={**os.environ,'LC_ALL':loc,'LANG':loc,'H751_TEST_DIR':str(d),'H751_TEST_STEP':phase}
    out=subprocess.run([binary,name,'--exact','--ignored','--test-threads=1'],
                       env=env,text=True,capture_output=True)
    if out.returncode or '1 passed' not in out.stdout:raise RuntimeError((a,b,phase,name,out.stdout,out.stderr))
  print(a,b,'PASS','PASS',sep='\t',flush=True)
