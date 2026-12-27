#!/usr/bin/env python3
from pathlib import Path
import subprocess,sys,tempfile
root,modules,obj=(Path(a).resolve() for a in sys.argv[1:])
test=Path(__file__).with_name('probe.mm')
src=root/'juce_shell/src'
old=not (src/'HyphaEvidenceTimestamp.h').is_file()
frameworks=[a for f in ('Foundation','IOKit','Security','CoreServices','AppKit','ApplicationServices','Carbon') for a in ('-framework',f)]
with tempfile.TemporaryDirectory(prefix='h751-dst-') as d:
    exe=Path(d)/'probe'
    subprocess.run(['clang++','-std=c++17','-DJUCE_GLOBAL_MODULE_SETTINGS_INCLUDED=1','-DJUCE_USE_CURL=0',
        *(['-DOLD'] if old else []),'-I',str(src),'-I',str(modules),str(test),str(obj),
        *frameworks,'-o',str(exe)],check=True)
    sys.exit(subprocess.run([str(exe)]).returncode)
