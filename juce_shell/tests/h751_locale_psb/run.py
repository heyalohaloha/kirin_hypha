#!/usr/bin/env python3
"""Compile the actual PSB axis label expression against an isolated, already built pinned JUCE core."""
from pathlib import Path
import subprocess, tempfile, sys
root, modules, obj = (Path(p).resolve() for p in sys.argv[1:])
src = (root/'juce_shell/src/HyphaPsbPainter.cpp').read_text()
lines = [l.strip() for l in src.splitlines() if 'const auto limitText = ' in l]
if len(lines) != 1:
    raise RuntimeError('expected one PSB axis label expression')
fn = lines[0]
with tempfile.TemporaryDirectory(prefix='h751-psb-') as d:
    wd = Path(d)
    (wd/'psb-code.h').write_text('namespace hypha::psb_painter { inline juce::String label(float ceiling) {\n'+fn+'\nreturn limitText;\n}}')
    for name in ('HyphaDisplayNumber.h','HyphaDisplayDecimal.h'):
        (wd/name).write_bytes((root/'juce_shell/src'/name).read_bytes())
    framework_args = [arg for f in ('Foundation','IOKit','Security','CoreServices','AppKit','ApplicationServices','Carbon')
                      for arg in ('-framework',f)]
    binary = wd/'axis'
    subprocess.run(['clang++','-std=c++17','-DJUCE_GLOBAL_MODULE_SETTINGS_INCLUDED=1','-DJUCE_USE_CURL=0',
                    '-I',str(modules),'-I',str(wd),str(Path(__file__).with_name('axis.mm')),
                    str(obj),*framework_args,'-o',str(binary)],check=True)
    sys.exit(subprocess.run([str(binary)]).returncode)
