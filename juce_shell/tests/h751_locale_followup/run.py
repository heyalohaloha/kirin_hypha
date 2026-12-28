#!/usr/bin/env python3
"""Manual single-toolchain locale checks; run on a disposable source checkout."""
from pathlib import Path
import subprocess, tempfile, sys

root, modules = map(lambda p: Path(p).resolve(), sys.argv[1:])
here = Path(__file__).resolve().parent
common = ['-std=c++17', '-DJUCE_GLOBAL_MODULE_SETTINGS_INCLUDED=1',
          '-DJUCE_USE_CURL=0', '-I', str(modules)]
frameworks = [x for fw in ('Foundation','IOKit','Security','CoreServices','AppKit',
                          'ApplicationServices','Carbon') for x in ('-framework',fw)]
with tempfile.TemporaryDirectory(prefix='h751-fixture-') as temp:
    # ReferenceMeasuredTarget.h includes "../HyphaStateDecimal.h": keep that layout.
    wd = Path(temp)/'reference'
    wd.mkdir()
    src = root/'juce_shell/src'
    (wd.parent/'HyphaStateDecimal.h').write_bytes((src/'HyphaStateDecimal.h').read_bytes())
    for rel in ('HyphaDisplayNumber.h','HyphaDisplayDecimal.h','reference_audition/ReferenceMeasuredTarget.h',
                'reference_audition/ReferenceKirinSpectrum.h'):
        path = src/rel
        (wd/path.name).write_bytes(path.read_bytes())
    compare = (src/'HyphaReferenceAComparison.cpp').read_text()
    definitions = (src/'HyphaReferenceAComparison.h').read_text()
    types = definitions[definitions.index('enum class AWords'):definitions.index('// `unit`')]
    words = '\n'.join(l for l in compare.splitlines() if l.startswith('constexpr const char*'))
    functions = compare[compare.index('AComparison compareA ('):compare.index('float aComparisonWidth')]
    (wd/'a-functions.h').write_text('namespace hypha::reference_ui {\n'+types+words+'\n'+functions+'\n}')
    core = wd/'core.o'
    subprocess.run(['clang++',*common,'-c',str(modules/'juce_core/juce_core.mm'),'-o',str(core)],check=True)
    status = []
    for name in ('display','target','compare'):
        binary=wd/name
        subprocess.run(['clang++',*common,'-I',str(wd),str(here/(name+'.mm')),str(core),*frameworks,'-o',str(binary)],check=True)
        status.append(subprocess.run([str(binary)]).returncode)
    print('status display/target/compare =', status)
    sys.exit(any(status))
