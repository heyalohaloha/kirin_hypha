#!/usr/bin/env python3
"""Runs the actual saved-state subroutines, not a plug-in/device. Pass exact v1.1.59 headers for fixture creation."""
from pathlib import Path
import subprocess, sys,tempfile
root, modules, obj, legacy = (Path(x).resolve() for x in sys.argv[1:])
here=Path(__file__).resolve().parent
native=[a for f in ('Foundation','IOKit','Security','CoreServices','AppKit','ApplicationServices','Carbon') for a in ('-framework',f)]
src=root/'juce_shell/src/reference_audition'
with tempfile.TemporaryDirectory(prefix='h751-state-locale-') as d:
    wd=Path(d)
    def build(name, filename, include):
        target=wd/name
        subprocess.run(['clang++','-std=c++17','-DJUCE_GLOBAL_MODULE_SETTINGS_INCLUDED=1','-DJUCE_USE_CURL=0',
            '-I',str(include),'-I',str(modules),str(here/filename),str(obj),*native,'-o',str(target)],check=True)
        return target
    visual=build('visual','visual.mm',src)
    reader=build('current-target','target.mm',src)
    writer=build('legacy-target','target.mm',legacy)
    fixture='synthetic-generated-from-v1.1.59.xml'
    subprocess.run([str(writer),'write',fixture],cwd=wd,check=True)
    status=[subprocess.run([str(visual)],cwd=wd).returncode,subprocess.run([str(reader),'read',fixture],cwd=wd).returncode]
    print('visual and legacy target exit:',status)
    sys.exit(any(status))
