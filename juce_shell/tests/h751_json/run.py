#!/usr/bin/env python3
"""Probe source checkout or archived capture; syntax-only extraction avoids device/DAW actions."""
from pathlib import Path
import subprocess, sys, tempfile
root, modules, obj = (Path(p).resolve() for p in sys.argv[1:])
here = Path(__file__).resolve().parent
src = root/'juce_shell/src'
app = src/'app_compare'
header = src/'HyphaJsonText.h'
original = not header.exists()
frameworks = [x for fw in ('Foundation','IOKit','Security','CoreServices','AppKit',
                          'ApplicationServices','Carbon') for x in ('-framework',fw)]
with tempfile.TemporaryDirectory(prefix='h751-json-fixture-') as temp:
    wd=Path(temp)
    if not original:
        (wd/'HyphaJsonText.h').write_bytes(header.read_bytes())
    (wd/'PostAppWinDirectPolicy.h').write_bytes((app/'PostAppWinDirectPolicy.h').read_bytes())
    sessions=(app/'PostAppWinDirectSessions.cpp.inc').read_text()
    definitions=sessions[sessions.index('using namespace win_direct;'):sessions.index('struct Target')]
    raw=(app/'PostAppWinDirectJournal.cpp.inc').read_text()
    functions=raw[raw.index('using Records'):raw.index('struct Journal')]
    (wd/'journal-selected.h').write_text('namespace hypha::app_compare::direct {\n'
        'using BOOL=int; constexpr int FALSE=0;\n'+definitions+functions+'\n}')
    statuses={}
    for label in ('compatibility','journal'):
        exe=wd/label
        subprocess.run(['clang++','-std=c++17','-DJUCE_GLOBAL_MODULE_SETTINGS_INCLUDED=1','-DJUCE_USE_CURL=0',
                        *(['-DOLD'] if original else []),'-I',str(wd),'-I',str(modules),
                        str(here/(label+'.mm')),str(obj),*frameworks,'-o',str(exe)],check=True)
        statuses[label]=subprocess.run([str(exe)]).returncode
    print(f'baseline={original}; exit codes {statuses}')
    sys.exit(any(statuses.values()))
