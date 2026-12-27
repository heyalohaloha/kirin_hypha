import subprocess,re,csv,sys
from pathlib import Path
r=sys.argv[1];h='d58eaa108a1400e0a9f1f5073e8e0bce3837aa4b'
out=Path(sys.argv[2])
pattern=r'\b(fs::write|File::create|OpenOptions::new|write_bytes_atomic(?:_durable|_metadata|_if)?|create_dir_all|write_all|createOutputStream|replaceWithText|replaceWithData|replaceFileIn|overwriteTargetFileWithTemporary|moveFileTo|FileOutputStream|storage::writeText|storage::writeData)\s*\('
# Only fixed tracked source. Exclude filenames that are fixtures/tests or licensing/authentication.
names=subprocess.check_output(['git','-C',r,'ls-tree','-r','--name-only',h],text=True).splitlines()
names=[n for n in names if n.startswith(('crates/kirin_measure/src/','crates/kirin_hypha_ffi/src/','juce_shell/src/','juce_shell/tools/app_compare_mac/')) and n.endswith(('.rs','.h','.cpp','.mm','.inc'))]
protected=[]; candidates=[]
for n in names:
 if re.search(r'(^|/)(?:tests?|fixtures?)(/|_)|_tests?\.|_fixture\.|_bench\.',n):continue
 if re.search(r'(license|credential|keychain|secret|auth_token)',n,re.I):protected.append(n);continue
 candidates.append(n)
# File-level inventory of actual call signatures; tests within same source remain marked.
rows=[]
for n in candidates:
 t=subprocess.check_output(['git','-C',r,'show',h+':'+n],text=True,errors='replace')
 rec_test=False
 for line,raw in enumerate(t.splitlines(),1):
  if re.match(r'^\s*#\[cfg\(test\)\]\s*$',raw):rec_test=True
  if not re.search(pattern,raw) or raw.lstrip().startswith(('//','///','//!')):continue
  if re.match(r'^\s*(pub\s+)?(?:\(crate\))?\s*fn\s+write_bytes_atomic',raw):continue
  if rec_test:kind='mixed source/test marker; verify production caller'
  elif 'atomic_file' in n or n.endswith('/AtomicFile.h'):kind='atomic primitive'
  elif 'MeasureBackup' in n or 'MeasureLocalFile' in n:kind='explicit measure/backup'
  elif 'DirectJournal' in n or 'DirectWorker' in n:kind='volume recovery source'
  elif re.search('record|plugin_data|capture_generation',n,re.I):kind='persistent record/capture'
  elif re.search('watch|pair|lease|status|io_thread|reservation',n,re.I):kind='transient sidecar/ownership'
  elif re.search('Preference|Calibration|Appearance',n,re.I):kind='settings'
  else:kind='other source sink; ownership/interrupt separate review'
  rows.append((n,line,kind,raw.strip()[:190]))
with out.open('w',newline='') as f:
 w=csv.writer(f,delimiter='\t',lineterminator='\n')
 w.writerow(['section','id','family','file:line','path or scope','interrupt / evidence','condition / action'])
 for i,(n,line,kind,raw) in enumerate(rows,1):
  w.writerow(['raw-source',i,kind,f'{n}:{line}','fixed source only; actual path not accessed',raw,'candidate call occurrence; not native acceptance'])
 for i,n in enumerate(protected,1):
  w.writerow(['protected',i,'protected source access excluded',n,'license/credentials','not inspected or changed','out of scope'])
print('source files screened',len(candidates),'raw calls',len(rows),'protected names excluded',len(protected))
