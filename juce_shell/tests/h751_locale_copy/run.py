#!/usr/bin/env python3
"""Compile the actual history COPY formatter against an isolated, already built pinned JUCE core."""
from pathlib import Path
import subprocess, tempfile, sys
root, modules, obj = (Path(p).resolve() for p in sys.argv[1:])
src = (root/'juce_shell/src/HyphaHistoryInspection.h').read_text()
fn = src[src.index('inline juce::String peakText'):src.index('// This ABI')]
with tempfile.TemporaryDirectory(prefix='h751-copy-') as d:
    wd = Path(d)
    for name in ('HyphaDisplayNumber.h','HyphaDisplayDecimal.h'):
        (wd/name).write_bytes((root/'juce_shell/src'/name).read_bytes())
    (wd/'peak-functions.h').write_text('#include "HyphaDisplayNumber.h"\nnamespace hypha::history_inspection {\n'+fn+'\n}')
    framework_args = [arg for f in ('Foundation','IOKit','Security','CoreServices','AppKit','ApplicationServices','Carbon')
                      for arg in ('-framework',f)]
    binary = wd/'peak'
    subprocess.run(['clang++','-std=c++17','-DJUCE_GLOBAL_MODULE_SETTINGS_INCLUDED=1','-DJUCE_USE_CURL=0',
                    '-I',str(modules),'-I',str(wd),str(Path(__file__).with_name('peak.mm')),
                    str(obj),*framework_args,'-o',str(binary)],check=True)
    sys.exit(subprocess.run([str(binary)]).returncode)
